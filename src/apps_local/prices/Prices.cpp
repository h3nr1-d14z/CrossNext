#include "Prices.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Stream.h>

#include "../../network/HttpDownloader.h"

namespace prices {
namespace {
constexpr const char* kPath = "/.crosspoint/prices.json";
constexpr size_t kMaxFile = 4096, kMaxReply = 8192;
constexpr int64_t kStaleSeconds = 3600 - 120;  // an hourly wake must not just miss it

struct State {
  int64_t tried = 0;
  std::vector<Item> items;
};

State loadState() {
  State s;
  std::string text;
  JsonDocument doc;
  if (!Storage.exists(kPath) || !Storage.readFileToString("PRICE", kPath, kMaxFile, text) ||
      deserializeJson(doc, text) || !doc["items"].is<JsonArrayConst>()) {
    s.items = {{"c:BTC"}, {"g:SJL1L10"}};
    return s;
  }
  s.tried = doc["tried"] | int64_t(0);
  for (JsonVariantConst entry : doc["items"].as<JsonArrayConst>()) {
    Item item{entry["id"] | "", entry["at"] | int64_t(0)};
    for (JsonVariantConst v : entry["days"].as<JsonArrayConst>()) item.days.push_back(v | 0.0);
    if (item.id.size() > 2 && s.items.size() < kMaxPicked) s.items.push_back(std::move(item));
  }
  return s;
}

bool saveState(const State& s) {
  JsonDocument doc;
  doc["tried"] = s.tried;
  auto items = doc["items"].to<JsonArray>();
  for (const auto& item : s.items) {
    auto entry = items.add<JsonObject>();
    entry["id"] = item.id;
    entry["at"] = item.at;
    auto days = entry["days"].to<JsonArray>();
    for (const double v : item.days) days.add(v);
  }
  std::string text;
  serializeJson(doc, text);
  const bool ok = Storage.writeFile(kPath, text.c_str());
  if (!ok) LOG_ERR("PRICE", "could not write %s", kPath);
  return ok;
}

class Reply final : public Stream {
 public:
  std::string text;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    if (text.size() + len > kMaxReply) return 0;
    text.append(reinterpret_cast<const char*>(data), len);
    return len;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};
}  // namespace

std::vector<Item> load() { return loadState().items; }

bool pick(const std::vector<Item>& items) { return saveState({0, items}); }

bool due(int64_t now) {
  const State s = loadState();
  return !s.items.empty() && (s.tried > now || now - s.tried >= kStaleSeconds);
}

bool run(int64_t now, const std::function<bool()>& shouldAbort) {
  State s = loadState();
  bool changed = false;
  for (auto& item : s.items) {
    if (shouldAbort()) break;
    Reply reply;
    std::vector<double> days;
    if (HttpDownloader::fetchMetadata(urlOf(item.id, now), reply, {}, shouldAbort)) days = parse(item.id, reply.text);
    if (days.empty()) {
      LOG_ERR("PRICE", "no price for %s (%u bytes)", item.id.c_str(), unsigned(reply.text.size()));
      continue;
    }
    item.days = std::move(days);
    item.at = now;
    changed = true;
  }
  s.tried = now;
  saveState(s);
  return changed;
}
}  // namespace prices
