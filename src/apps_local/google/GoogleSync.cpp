#include "GoogleSync.h"

#include <ArduinoJson.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <Logging.h>
#include <WiFi.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "../network/RadioFailureReport.h"
#include "../network/SavedWifi.h"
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
// One line an event: day, start, end and title, with tabs between. Apart from the
// rest, so that months of them are not in memory during a TLS handshake.
constexpr const char* kEvents = "/.crosspoint/google-events.txt";
constexpr const char* kList = "/notes/.crossplay-free-tasks.md";
constexpr const char* kHost = "https://script.google.com/";
constexpr size_t kMaxState = 64 * 1024, kMaxAnswer = 64 * 1024;
// Library::load() stops at 16 KB. A list cut short would read as tasks done.
constexpr size_t kMaxList = 12 * 1024, kFullList = 16 * 1024;
enum Failure { NoAnswer = 1, NotJson = 2, ScriptError = 3, BadAddress = 4, TooLong = 5 };

struct State {
  int64_t synced = 0, tried = 0;
  std::string problem;
  int script = 1;  // revision of Code.gs
  std::vector<googletasks::Task> tasks;  // as of the last sync
};

State load() {
  State s;
  std::string text;
  JsonDocument doc;
  if (!Storage.exists(kState) || !Storage.readFileToString("GSYNC", kState, kMaxState, text) ||
      deserializeJson(doc, text))
    return s;
  // 1.3 kept the events elsewhere: fetch them again.
  if (Storage.exists(kEvents)) s.synced = doc["synced"] | int64_t(0);
  s.script = doc["script"] | 1;
  s.tried = doc["tried"] | int64_t(0);
  s.problem = doc["problem"] | "";
  for (JsonArrayConst t : doc["tasks"].as<JsonArrayConst>()) s.tasks.push_back({t[0] | "", t[1] | "", t[2] | 0});
  return s;
}

void save(const State& s) {
  JsonDocument doc;
  doc["synced"] = s.synced;
  doc["tried"] = s.tried;
  doc["problem"] = s.problem;
  doc["script"] = s.script;
  auto tasks = doc["tasks"].to<JsonArray>();
  for (const auto& t : s.tasks) {
    auto row = tasks.add<JsonArray>();
    row.add(t.id);
    row.add(t.text);
    row.add(t.due);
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
  next.script = doc["rev"] | 1;
  std::string events = "v1\n";
  for (JsonArrayConst e : doc["events"].as<JsonArrayConst>()) {
    char when[40];
    std::snprintf(when, sizeof(when), "%d\t%d\t%d\t", dayOf(e[0] | ""), e[1] | 0, e[2] | 0);
    events += when + googletasks::oneLine(e[3] | "") + "\n";
  }
  size_t size = 0;
  for (JsonArrayConst t : doc["tasks"].as<JsonArrayConst>()) {
    googletasks::Task task{t[0] | "", googletasks::oneLine(t[1] | ""), dayOf(t[2] | "")};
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
  if (!Storage.writeFile(kEvents, events.c_str())) return TooLong;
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

std::vector<Event> events(int fromDay, int toDay) {
  std::vector<Event> out;
  std::string text;
  if (!configured() || !Storage.exists(kEvents) || !Storage.readFileToString("GSYNC", kEvents, kMaxState, text))
    return out;
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    int day = 0, start = 0, stop = 0, title = 0;
    if (std::sscanf(text.c_str() + at, "%d\t%d\t%d%n", &day, &start, &stop, &title) == 3 && day >= fromDay &&
        day <= toDay && at + title < end)
      out.push_back({day, start, stop, text.substr(at + title + 1, end - at - title - 1)});
    at = end + 1;
  }
  return out;
}

std::vector<googletasks::Task> tasks() { return configured() ? load().tasks : std::vector<googletasks::Task>(); }

std::string dueLabel(int due, int today, bool sleepScreen) {
  if (!due) return {};
  if (due == today) return sleepScreen ? "hôm nay" : "Today";
  if (due == today + 1) return sleepScreen ? "mai" : "Tomorrow";
  static constexpr const char* kDays[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  const auto date = readingstats::dateFromDay(due);
  const bool late = due < today;
  char text[32];
  std::snprintf(text, sizeof(text), "%s%d/%d",
                sleepScreen ? (late ? "trễ " : "") : (late ? "Overdue " : ""), date.day, date.month);
  return sleepScreen || late ? text : std::string(kDays[readingstats::weekday(due)]) + " " + text;
}

bool syncNow(std::string& message) {
  if (address().empty()) {
    message = "No link in google-sync.txt";
    return false;
  }
  const auto stopped = [] {
    gpio.update();
    return gpio.isPressed(HalGPIO::BTN_POWER);
  };
  const bool radioWasOff = WiFi.getMode() == WIFI_MODE_NULL;
  const auto joined = savedwifi::join(stopped);
  bool ok = false;
  if (joined == savedwifi::Result::Joined) {
    const int64_t now = std::time(nullptr);
    run(now, stopped);
    const State s = load();
    ok = s.synced == now;
    tm local{};
    const time_t at = now;
    localtime_r(&at, &local);
    char text[64];
    std::snprintf(text, sizeof(text), s.script < 2 ? "Synced. Update the Google script for more" : "Synced at %02d:%02d",
                  local.tm_hour, local.tm_min);
    message = ok ? text : s.tried == now && !s.problem.empty() ? s.problem : "Sync stopped";
  } else {
    message = joined == savedwifi::Result::Stopped ? "Sync stopped" : "Could not join Wi-Fi";
  }
  if (radioWasOff) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  return ok;
}

std::string status(int64_t now, const char* offline) {
  if (!configured()) return "Google: thiếu google-sync.txt";
  if (address().empty()) return "Google: cần link có đuôi /exec";
  const State s = load();
  if (now - s.synced <= 86400)
    return s.tasks.empty() && events(0, INT32_MAX).empty() ? "Google: chưa có lịch, việc nào" : "";
  if (offline) return std::string("Google: ") + offline;
  return s.problem.empty() ? "Google: đang chờ đồng bộ" : s.problem;
}
}  // namespace googlesync
