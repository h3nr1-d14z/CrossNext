#include "DiscordWatch.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include "DiscordCore.h"
#include "DiscordRelay.h"

namespace discordwatch {
namespace {
constexpr const char* kFile = "/.crosspoint/discord-brief.json";
constexpr const char* kSeenFile = "/.crosspoint/discord-seen.txt";  // written by the app
constexpr size_t kMaxAnswer = 4096;

struct State {
  int64_t tried = 0;
  discord::Brief brief;
};

State load() {
  State s;
  std::string text;
  if (!Storage.exists(kFile) || !Storage.readFileToString("DISCORD", kFile, kMaxAnswer, text)) return s;
  JsonDocument doc;
  if (deserializeJson(doc, text)) return s;
  s.tried = doc["tried"] | int64_t(0);
  s.brief.count = doc["count"] | 0;
  for (JsonArrayConst t : doc["tags"].as<JsonArrayConst>()) {
    discord::Brief::Tag tag{t[0] | "", t[1] | ""};
    if (discord::idOk(tag.id) && s.brief.tags.size() < discord::kBriefTags) s.brief.tags.push_back(std::move(tag));
  }
  return s;
}

void save(const State& s) {
  JsonDocument doc;
  doc["tried"] = s.tried;
  doc["count"] = s.brief.count;
  auto tags = doc["tags"].to<JsonArray>();
  for (const auto& t : s.brief.tags) {
    auto one = tags.add<JsonArray>();
    one.add(t.id);
    one.add(t.author);
  }
  std::string text;
  serializeJson(doc, text);
  if (!Storage.writeFile(kFile, text.c_str())) LOG_ERR("DISCORD", "could not write %s", kFile);
}

std::string seen() {
  std::string id;
  if (!Storage.exists(kSeenFile) || !Storage.readFileToString("DISCORD", kSeenFile, 64, id)) return {};
  id = id.substr(0, id.find_first_of("\r\n"));
  return discord::idOk(id) ? id : std::string();
}

bool config(discord::Config& out) {
  std::string text;
  return Storage.exists(discord::kConfig) && Storage.readFileToString("DISCORD", discord::kConfig, 4096, text) &&
         discord::parseConfig(text, out);
}
}  // namespace

bool due(const int64_t now, const int minutes) {
  // A broken file must not bring the radio up on every sleep.
  discord::Config cfg;
  if (!config(cfg)) return false;
  const int64_t tried = load().tried;
  return tried > now || now - tried >= int64_t(minutes) * 60;
}

bool run(const int64_t now, const std::function<bool()>& shouldAbort) {
  discord::Config cfg;
  if (!config(cfg)) return false;
  State s = load();
  const std::string seenId = seen();
  const std::string before = discord::briefLine(s.brief, seenId);
  s.tried = now;
  std::string path = "/v1/mentions/brief", answer;
  if (!seenId.empty()) path += "?after=" + seenId;
  const int code = discord::relayRequest(cfg, "GET", path, "", answer, kMaxAnswer, shouldAbort);
  discord::Brief brief;
  if (code == 200 && discord::parseBrief(answer, brief)) {
    s.brief = std::move(brief);
    LOG_INF("DISCORD", "brief: %d", s.brief.count);
  } else {
    // A code only: the answer may hold names.
    LOG_ERR("DISCORD", "brief failed: %d", code);
  }
  save(s);
  return discord::briefLine(s.brief, seenId) != before;
}

std::string line() { return discord::briefLine(load().brief, seen()); }
}  // namespace discordwatch
