#include "GoogleSync.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>

#include <cstdio>

#include "../network/RadioFailureReport.h"
#include "../notes/NotesLibrary.h"
#include "../reading/ReadingStatsCore.h"
#include "GoogleRoots.h"
#include "GoogleTasks.h"
#if !defined(SIMULATOR)
#include <SecureHttpClient.h>
#endif

namespace googlesync {
namespace {
// TextEdit and a hidden extension are easy ways to end up with the others.
constexpr const char* kConfigs[] = {"/google-sync.txt", "/google-sync.txt.txt", "/google-sync.rtf",
                                    "/google-sync.txt.rtf", "/google-sync"};
constexpr const char* kState = "/.crosspoint/google.json";
constexpr const char* kList = "/notes/.crossplay-free-tasks.md";
constexpr const char* kHost = "https://script.google.com/";
constexpr size_t kMaxState = 64 * 1024, kMaxAnswer = 48 * 1024;
// Library::load() stops at 16 KB. A list cut short would read as tasks done.
constexpr size_t kMaxList = 12 * 1024, kFullList = 16 * 1024;
enum Failure { NoAnswer = 1, NotJson = 2, ScriptError = 3, BadAddress = 4, TooLong = 5 };

struct State {
  int64_t synced = 0, tried = 0;
  std::string problem;
  std::vector<Event> events;
  std::vector<googletasks::Task> tasks;  // as of the last sync
};

State load() {
  State s;
  std::string text;
  JsonDocument doc;
  if (!Storage.exists(kState) || !Storage.readFileToString("GSYNC", kState, kMaxState, text) ||
      deserializeJson(doc, text))
    return s;
  s.synced = doc["synced"] | int64_t(0);
  s.tried = doc["tried"] | int64_t(0);
  s.problem = doc["problem"] | "";
  for (JsonArrayConst e : doc["events"].as<JsonArrayConst>()) s.events.push_back({e[0] | 0, e[1] | 0, e[2] | 0, e[3] | ""});
  for (JsonArrayConst t : doc["tasks"].as<JsonArrayConst>()) s.tasks.push_back({t[0] | "", t[1] | ""});
  return s;
}

void save(const State& s) {
  JsonDocument doc;
  doc["synced"] = s.synced;
  doc["tried"] = s.tried;
  doc["problem"] = s.problem;
  auto events = doc["events"].to<JsonArray>();
  for (const auto& e : s.events) {
    auto row = events.add<JsonArray>();
    row.add(e.day);
    row.add(e.start);
    row.add(e.end);
    row.add(e.title);
  }
  auto tasks = doc["tasks"].to<JsonArray>();
  for (const auto& t : s.tasks) {
    auto row = tasks.add<JsonArray>();
    row.add(t.id);
    row.add(t.text);
  }
  std::string text;
  serializeJson(doc, text);
  if (!Storage.writeFile(kState, text.c_str())) LOG_ERR("GSYNC", "could not write %s", kState);
}

// False when the list cannot be trusted whole. A missing list is not a finished
// one: nothing is sent, and it is written again.
bool localChanges(const State& s, googletasks::Changes& out) {
  notes::Library library;
  std::string doc;
  if (!library.load(notes::kFreeTasksName, doc)) return !Storage.exists(kList);
  if (doc.size() >= kFullList) return false;
  out = googletasks::changesSince(s.tasks, doc);
  return true;
}

// The web app's link, wherever it is in the file.
std::string address() {
  for (const char* path : kConfigs) {
    std::string text;
    if (!Storage.exists(path) || !Storage.readFileToString("GSYNC", path, 8192, text)) continue;
    for (size_t at = text.find(kHost); at != std::string::npos; at = text.find(kHost, at + 1)) {
      const size_t stop = text.find_first_of(" \t\r\n\"\\{}", at);
      const std::string link = text.substr(at, stop == std::string::npos ? stop : stop - at);
      const size_t end = link.find("/exec");
      if (end != std::string::npos) return link.substr(0, end + 5);
    }
  }
  return {};
}

// The HTTP status, or 0 without one. `detail` is SecureClient::lastFailure.
int post(const std::string& url, const std::string& body, std::string& answer, int& detail,
         const std::function<bool()>& shouldAbort) {
#if defined(SIMULATOR)
  (void)url;
  (void)shouldAbort;
  detail = 1;
  Storage.writeFile("/google-request.json", body.c_str());
  return Storage.readFileToString("GSYNC", "/google-answer.json", kMaxAnswer, answer) ? 200 : 0;
#else
  // Certificates are checked here, unlike elsewhere: the address opens the
  // user's calendar. The answer comes from a second host, by redirect.
  freeink::SecureHttpClient http;
  http.setCACert(kRoots);
  http.setFollowRedirects(3);
  http.setTimeout(25000);
  http.setReuse(false);
  http.setUserAgent("CrossNext");
  if (!http.begin(url)) return 0;
  http.addHeader("Content-Type", "application/json");
  const int status = http.sendRequest(
      "POST", reinterpret_cast<const uint8_t*>(body.data()), body.size(),
      [&answer](const uint8_t* data, size_t len) {
        if (answer.size() + len > kMaxAnswer) return false;
        answer.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      shouldAbort);
  detail = freeink::SecureClient::lastFailure;
  return status > 0 && (status != 200 || http.responseComplete()) ? status : 0;
#endif
}

int dayOf(const char* date) {
  int y = 0, m = 0, d = 0;
  return std::sscanf(date, "%d-%d-%d", &y, &m, &d) == 3 ? readingstats::dayIndex({y, m, d}) : 0;
}

// 0 when the state and the list on the card are up to date.
int sync(State& s, int64_t now, int& detail, std::string& message, const std::function<bool()>& shouldAbort) {
  const std::string url = address();
  if (url.empty()) return BadAddress;
  googletasks::Changes changes;
  if (!localChanges(s, changes)) return TooLong;
  JsonDocument request;
  request["v"] = 1;
  auto done = request["done"].to<JsonArray>();
  for (const auto& id : changes.done) done.add(id);
  auto added = request["added"].to<JsonArray>();
  for (const auto& text : changes.added) added.add(text);
  std::string body, answer;
  serializeJson(request, body);
  const int status = post(url, body, answer, detail, shouldAbort);
  if (status) detail = status;
  if (status != 200) return NoAnswer;

  JsonDocument doc;
  if (deserializeJson(doc, answer)) return NotJson;
  if (doc["error"].is<const char*>()) {
    message = doc["error"] | "";
    return ScriptError;
  }
  if (doc["v"] != 1 || !doc["events"].is<JsonArrayConst>() || !doc["tasks"].is<JsonArrayConst>()) return NotJson;
  State next;
  for (JsonArrayConst e : doc["events"].as<JsonArrayConst>())
    next.events.push_back({dayOf(e[0] | ""), e[1] | 0, e[2] | 0, googletasks::oneLine(e[3] | "")});
  size_t size = 0;
  for (JsonArrayConst t : doc["tasks"].as<JsonArrayConst>()) {
    googletasks::Task task{t[0] | "", googletasks::oneLine(t[1] | "")};
    size += task.text.size() + 7;
    if (size > kMaxList) break;
    if (!task.id.empty() && !task.text.empty()) next.tasks.push_back(std::move(task));
  }
  // The list first. With only the new state written, a task just fetched would
  // be missing from the list and be reported as done.
  notes::Library library;
  std::string current, text = googletasks::documentOf(next.tasks);
  if (text.empty()) text = "- [ ] \n";  // as To Do writes an empty list
  if (!library.load(notes::kFreeTasksName, current) || current != text) {
    if (!Storage.ensureDirectoryExists("/notes") || !library.save(notes::kFreeTasksName, text, message)) return TooLong;
  }
  next.synced = now;
  s = std::move(next);
  return 0;
}
}  // namespace

bool configured() {
  for (const char* path : kConfigs)
    if (Storage.exists(path)) return true;
  return false;
}

bool waiting(int64_t now) { return configured() && now - load().synced > 86400; }

bool due(int64_t now, bool unattended) {
  // Without a link there is nothing to connect for, or to hold off once it is fixed.
  if (address().empty()) return false;
  const State s = load();
  const auto older = [now](int64_t then, int64_t minutes) { return then > now || now - then >= minutes * 60; };
  if (!older(s.tried, 1)) return false;
  // Unattended wakes are three hours apart, give or take the sleep timer.
  if (older(s.synced, unattended ? 150 : 30)) return true;
  googletasks::Changes changes;
  return localChanges(s, changes) && !changes.empty();
}

bool run(int64_t now, const std::function<bool()>& shouldAbort) {
  State s = load();
  int detail = 0;
  std::string message;
  const int failure = sync(s, now, detail, message, shouldAbort);
  s.tried = now;
  if (failure) {
    if (shouldAbort && shouldAbort()) return false;
    radiofailure::write("google-sync", failure, detail);
    char text[200];
    if (failure == ScriptError)
      std::snprintf(text, sizeof(text), "Google: %.150s", message.c_str());
    else
      std::snprintf(text, sizeof(text), "Google: lỗi đồng bộ %d/%d", failure, detail);
    s.problem = googletasks::oneLine(text);
  }
  save(s);
  return !failure || waiting(now);
}

std::vector<Event> events() { return configured() ? load().events : std::vector<Event>(); }

std::string status(int64_t now, const char* offline) {
  if (!configured()) return "Google: thiếu google-sync.txt";
  if (address().empty()) return "Google: cần link có đuôi /exec";
  const State s = load();
  if (now - s.synced <= 86400)
    return s.events.empty() && s.tasks.empty() ? "Google: chưa có lịch, việc nào" : "";
  if (offline) return std::string("Google: ") + offline;
  return s.problem.empty() ? "Google: đang chờ đồng bộ" : s.problem;
}
}  // namespace googlesync
