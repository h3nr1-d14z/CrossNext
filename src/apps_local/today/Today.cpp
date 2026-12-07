#include "Today.h"

#include <ArduinoJson.h>
#include <CrossPointSettings.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Stream.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "../../network/HttpDownloader.h"
#include "../../util/PersonalDays.h"
#include "../notes/NotesCore.h"
#include "../notes/NotesLibrary.h"
#include "../reading/ReadingStatsCore.h"
#include "../ui/Dashboard.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxScreen.h"
#include "../ui/ToyboxTheme.h"
#include "Weather.h"
#include "fonts/TodayDigits.h"
#include "fonts/today_10.h"
#include "fonts/today_12.h"
#include "fonts/today_18.h"

namespace fui = freeink::ui;

namespace today {
namespace {
constexpr const char* kCache = "/.crosspoint/today.json";
// Hanoi. Plain http: nothing here is secret, and it skips a TLS handshake.
constexpr const char* kUrl =
    "http://api.open-meteo.com/v1/forecast?latitude=21.03&longitude=105.85"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
    "&timezone=Asia%2FBangkok&past_days=1&forecast_days=5";
constexpr int64_t kStaleSeconds = 3 * 3600;
constexpr int64_t kRetrySeconds = 10 * 60;
constexpr int kMorningHour = 6;
constexpr int kMaxForecast = 6;
constexpr size_t kMaxResponse = 4096;

struct Forecast {
  int day = 0;  // readingstats day index
  int code = 0, low = 0, high = 0, rain = -1;
};

struct Cache {
  int64_t fetched = 0, attempted = 0;
  int painted = 0;  // day index last drawn
  Issue issue = Issue::None;
  Forecast days[kMaxForecast];
  int count = 0;
};

bool localNow(tm& out, time_t& now) {
  now = std::time(nullptr);
  return now > 1577836800 && localtime_r(&now, &out);
}

int dayOf(const tm& t) { return readingstats::dayIndex({t.tm_year + 1900, t.tm_mon + 1, t.tm_mday}); }

Cache loadCache() {
  Cache c;
  std::string text;
  if (!Storage.exists(kCache) || !Storage.readFileToString("TODAY", kCache, kMaxResponse, text)) return c;
  JsonDocument doc;
  if (deserializeJson(doc, text)) return c;
  c.fetched = doc["fetched"] | int64_t(0);
  c.attempted = doc["attempted"] | int64_t(0);
  c.painted = doc["painted"] | 0;
  c.issue = static_cast<Issue>(doc["issue"] | 0);
  for (JsonArrayConst d : doc["days"].as<JsonArrayConst>()) {
    if (c.count == kMaxForecast) break;
    c.days[c.count++] = {d[0] | 0, d[1] | 0, d[2] | 0, d[3] | 0, d[4] | -1};
  }
  return c;
}

void saveCache(const Cache& c) {
  JsonDocument doc;
  doc["fetched"] = c.fetched;
  doc["attempted"] = c.attempted;
  doc["painted"] = c.painted;
  doc["issue"] = int(c.issue);
  auto days = doc["days"].to<JsonArray>();
  for (int n = 0; n < c.count; ++n) {
    auto d = days.add<JsonArray>();
    for (const int v : {c.days[n].day, c.days[n].code, c.days[n].low, c.days[n].high, c.days[n].rain}) d.add(v);
  }
  std::string text;
  serializeJson(doc, text);
  if (!Storage.writeFile(kCache, text.c_str())) LOG_ERR("TODAY", "could not write %s", kCache);
}

// A clock set back (or a bad file) must not read as "fetched in the future".
bool olderThan(int64_t then, int64_t now, int64_t seconds) { return then > now || now - then >= seconds; }

bool due(const Cache& c, int64_t now) {
  return olderThan(c.fetched, now, kStaleSeconds) && olderThan(c.attempted, now, kRetrySeconds);
}

class Body final : public Stream {
 public:
  std::string text;
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t len) override {
    if (text.size() + len > kMaxResponse) return 0;
    text.append(reinterpret_cast<const char*>(data), len);
    return len;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

int rounded(float v) { return int(v < 0 ? v - 0.5f : v + 0.5f); }

bool parseForecast(const std::string& text, Cache& c) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) return false;
  const auto daily = doc["daily"];
  const auto times = daily["time"].as<JsonArrayConst>();
  Forecast days[kMaxForecast];
  int count = 0;
  for (size_t n = 0; n < times.size() && count < kMaxForecast; ++n) {
    int y = 0, m = 0, d = 0;
    if (std::sscanf(times[n] | "", "%d-%d-%d", &y, &m, &d) != 3 || daily["temperature_2m_max"][n].isNull()) continue;
    days[count++] = {readingstats::dayIndex({y, m, d}), daily["weather_code"][n] | 0,
                     rounded(daily["temperature_2m_min"][n] | 0.0f), rounded(daily["temperature_2m_max"][n] | 0.0f),
                     daily["precipitation_probability_max"][n] | -1};
  }
  if (!count) return false;
  std::copy(days, days + count, c.days);
  c.count = count;
  return true;
}

// What is still to do, the loose tasks first and then each list.
std::vector<std::string> openTasks() {
  std::vector<std::string> out;
  notes::Library library;
  library.filterTasks(true);
  library.scan();
  const auto collect = [&](const std::string& name) {
    std::string doc;
    if (!library.load(name, doc)) return;
    const auto lines = notes::parse(doc);
    for (const size_t i : notes::drawnLines(doc, lines))
      if (lines[i].isTask && !lines[i].checked) out.push_back(notes::textOf(doc, lines[i]));
  };
  collect(notes::kFreeTasksName);
  for (const auto& entry : library.entries()) collect(entry.name);
  return out;
}

constexpr const char* kWeekdays[] = {"Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy", "Chủ Nhật"};
constexpr int kMargin = 20;
enum Font : uint8_t { Small = 0, Text = 1, Large = 2 };

// Be Vietnam Pro: the app fonts lack some Vietnamese letters and swap face
// in the middle of a word.
void bindTodayFonts(fui::GfxRendererTarget& target, GfxRenderer& renderer) {
  static const EpdFont small(&today_10), text(&today_12), large(&today_18);
  constexpr int ids[] = {0x70DA010, 0x70DA012, 0x70DA018};
  const EpdFont* fonts[] = {&small, &text, &large};
  for (int n = 0; n < 3; ++n) {
    if (!renderer.getFontMap().count(ids[n])) renderer.insertFont(ids[n], EpdFontFamily(fonts[n]));
    target.setFont(n, ids[n]);
  }
}

void label(toybox::Screen& s, fui::Rect r, const char* value, Font font, fui::TextAlign align = fui::TextAlign::Left,
           fui::Color color = fui::Color::Black) {
  fui::TextStyle style;
  style.font = font;
  style.align = align;
  style.color = color;
  style.maxLines = 1;
  s.target().text(r, value, style);
}

void cloud(toybox::Screen& s, int x, int y, int w, int weight) {
  const auto shape = [&](int grow, fui::Color color) {
    toybox::disc(s, x + w * 30 / 100, y + w * 32 / 100, w * 18 / 100 + grow, color);
    toybox::disc(s, x + w * 56 / 100, y + w * 25 / 100, w * 25 / 100 + grow, color);
    s.target().fill(fui::makeRect(x + w * 8 / 100 - grow, y + w * 32 / 100 - grow, w * 84 / 100 + 2 * grow,
                                  w * 26 / 100 + 2 * grow),
                    fui::Paint::solid(color), w * 13 / 100 + grow);
  };
  shape(0, fui::Color::Black);
  shape(-weight, fui::Color::White);
}

void skyIcon(toybox::Screen& s, int x, int y, int size, weather::Sky sky) {
  using weather::Sky;
  auto& t = s.target();
  const int weight = size >= 60 ? 4 : 2;
  const auto at = [&](int px, int py) { return fui::Point{int16_t(x + size * px / 100), int16_t(y + size * py / 100)}; };
  if (sky == Sky::Clear || sky == Sky::Partly) {
    const bool full = sky == Sky::Clear;
    const auto c = full ? at(50, 50) : at(66, 32);
    const int r = size * (full ? 22 : 17) / 100, from = r + size * 8 / 100, to = r + size * 17 / 100;
    static constexpr int dx[] = {100, 71, 0, -71, -100, -71, 0, 71}, dy[] = {0, 71, 100, 71, 0, -71, -100, -71};
    for (int n = 0; n < 8; ++n)
      t.line({int16_t(c.x + dx[n] * from / 100), int16_t(c.y + dy[n] * from / 100)},
             {int16_t(c.x + dx[n] * to / 100), int16_t(c.y + dy[n] * to / 100)}, weight, dashboard::ink);
    toybox::ring(s, c.x, c.y, r, weight, fui::Color::Black, fui::Color::White);
    if (!full) cloud(s, x, y + size * 34 / 100, size * 88 / 100, weight);
    return;
  }
  cloud(s, x, y + size * (sky == Sky::Cloudy ? 20 : 2) / 100, size, weight);
  if (sky == Sky::Fog)
    for (int n = 0; n < 2; ++n) {
      const auto from = at(14 + 10 * n, 70 + 14 * n);
      t.fill(fui::makeRect(from.x, from.y, size * 66 / 100, weight), dashboard::ink);
    }
  if (sky == Sky::Rain)
    for (int n = 0; n < 3; ++n) t.line(at(30 + 22 * n, 70), at(22 + 22 * n, 92), weight, dashboard::ink);
  if (sky == Sky::Storm) {
    t.triangle(at(59, 62), at(37, 84), at(55, 84), dashboard::ink);
    t.triangle(at(46, 79), at(63, 79), at(41, 102), dashboard::ink);
  }
}

// Today's name, or the nearest named day in the coming week.
bool occasion(int day, char* out, size_t size) {
  const auto days = personaldays::load();
  for (int ahead = 0; ahead <= 7; ++ahead) {
    const auto date = readingstats::dateFromDay(day + ahead), after = readingstats::dateFromDay(day + ahead + 1);
    const char* name = personaldays::nameOf(days.data(), int(days.size()),
                                            lunar::fromSolar(date.year, date.month, date.day),
                                            lunar::fromSolar(after.year, after.month, after.day), date.month, date.day);
    if (!name) continue;
    if (!ahead)
      std::snprintf(out, size, "%s", name);
    else if (ahead == 1)
      std::snprintf(out, size, "Ngày mai: %s", name);
    else
      std::snprintf(out, size, "Còn %d ngày: %s", ahead, name);
    return true;
  }
  return false;
}

const Forecast* forecastFor(const Cache& c, int day) {
  for (int n = 0; n < c.count; ++n)
    if (c.days[n].day == day) return &c.days[n];
  return nullptr;
}

const char* issueText(Issue issue) {
  switch (issue) {
    case Issue::NoNetwork:
      return "Chưa lưu Wi-Fi nào để lấy thời tiết";
    case Issue::NotJoined:
      return "Không kết nối được Wi-Fi";
    case Issue::NotLoaded:
      return "Có Wi-Fi nhưng không tải được thời tiết";
    case Issue::LowBattery:
      return "Pin yếu, chưa lấy thời tiết";
    case Issue::Stopped:
      return "Đã dừng lấy thời tiết";
    default:
      return "Đang lấy thời tiết…";
  }
}

// 100px tall: today on the left, the next two days on the right.
void drawWeather(toybox::Screen& s, int y, int width, const Cache& c, int day) {
  const auto* now = forecastFor(c, day);
  if (!now) {
    label(s, fui::makeRect(kMargin, y + 34, width, 32), issueText(c.issue), Small, fui::TextAlign::Center);
    return;
  }
  char text[48];
  skyIcon(s, kMargin - 2, y + 16, 68, weather::skyOf(now->code));
  const int x = kMargin + 74;
  std::snprintf(text, sizeof(text), "%d–%d°", now->low, now->high);
  label(s, fui::makeRect(x, y - 2, 150, 48), text, Large);
  label(s, fui::makeRect(x, y + 46, 140, 28), weather::nameOf(now->code), Small);
  if (now->rain >= 0) {
    std::snprintf(text, sizeof(text), "Mưa %d%%", now->rain);
    label(s, fui::makeRect(x, y + 73, 140, 28), text, Small);
  }
  constexpr int column = 96;
  int left = kMargin + width - 2 * column;
  for (int n = 0; n < c.count && left < kMargin + width; ++n) {
    if (c.days[n].day <= day) continue;
    const int weekday = readingstats::weekday(c.days[n].day);
    if (weekday == 6)
      std::snprintf(text, sizeof(text), "CN");
    else
      std::snprintf(text, sizeof(text), "T%d", weekday + 2);
    label(s, fui::makeRect(left, y, column, 28), text, Small, fui::TextAlign::Center);
    skyIcon(s, left + (column - 36) / 2, y + 31, 36, weather::skyOf(c.days[n].code));
    std::snprintf(text, sizeof(text), "%d–%d°", c.days[n].low, c.days[n].high);
    label(s, fui::makeRect(left, y + 73, column, 28), text, Small, fui::TextAlign::Center);
    left += column;
  }
}

constexpr int kTaskRow = 40, kTaskRows = 4;
void drawTasks(toybox::Screen& s, int y, int width, const std::vector<std::string>& tasks) {
  const int total = int(tasks.size()), shown = total <= kTaskRows ? total : kTaskRows - 1;
  for (int n = 0; n < shown; ++n) {
    s.target().stroke(fui::makeRect(kMargin, y + n * kTaskRow + 9, 22, 22), dashboard::ink, 2, 5);
    label(s, fui::makeRect(kMargin + 36, y + n * kTaskRow, width - 36, kTaskRow), tasks[n].c_str(), Text);
  }
  if (shown == total) return;
  char text[40];
  std::snprintf(text, sizeof(text), "và %d việc nữa", total - shown);
  label(s, fui::makeRect(kMargin + 36, y + shown * kTaskRow, width - 36, kTaskRow), text, Small);
}
}  // namespace

bool enabled() { return SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::TODAY; }

bool draw(GfxRenderer& renderer) {
  tm local{};
  time_t now = 0;
  if (!localNow(local, now)) return false;
  const int day = dayOf(local);
  Cache cache = loadCache();

  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  renderer.clearScreen();
  auto target = toybox::makeTarget(renderer);
  bindTodayFonts(target, renderer);
  auto interactions = makeUniqueNoThrow<toybox::Interactions>();
  if (!interactions) {
    LOG_ERR("TODAY", "OOM: sleep screen");
    return false;
  }
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target, target.deviceContext(), noInput, *interactions);
  toybox::Screen screen(frame);
  const int full = renderer.getScreenWidth(), width = full - 2 * kMargin, height = renderer.getScreenHeight();

  // A tear-off wall calendar: month on the band, the day as large as it goes.
  char text[128], year[24];
  constexpr int band = 64;
  target.fill(fui::makeRect(0, 0, full, band), dashboard::ink);
  std::snprintf(text, sizeof(text), "Tháng %d", local.tm_mon + 1);
  label(screen, fui::makeRect(kMargin, 8, width, 48), text, Large, fui::TextAlign::Left, fui::Color::White);
  std::snprintf(text, sizeof(text), "%d", local.tm_year + 1900);
  label(screen, fui::makeRect(kMargin, 8, width, 48), text, Large, fui::TextAlign::Right, fui::Color::White);

  char name[96];
  const auto tasks = openTasks();
  const bool named = occasion(day, name, sizeof(name));
  const int footer = 132 + (tasks.empty() ? 0 : 14 + kTaskRow * std::min<int>(kTaskRows, tasks.size()));
  // What the day needs, centred in what the weather and the tasks leave.
  const int block = 218 + 22 + 50 + 36 + (named ? 54 : 0);
  int y = band + std::max(16, (height - band - footer - block) / 2);
  std::snprintf(text, sizeof(text), "%d", local.tm_mday);
  numerals::draw(target, fui::makeRect(0, y, full, 218), text, fui::Color::Black, digits::face, 1024);
  y += 218 + 22;
  label(screen, fui::makeRect(0, y, full, 50), kWeekdays[readingstats::weekday(day)], Large, fui::TextAlign::Center);
  y += 50;
  const auto moon = lunar::fromSolar(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  lunar::yearName(moon.year, year, sizeof(year));
  std::snprintf(text, sizeof(text), "Âm lịch %d/%d%s · %s", moon.day, moon.month, moon.leap ? " nhuận" : "", year);
  label(screen, fui::makeRect(0, y, full, 36), text, Text, fui::TextAlign::Center);
  y += 36;
  if (named) {
    fui::TextStyle style;
    style.font = Small;
    const int w = std::min<int>(width, target.measureText(Small, name, style).width + 36);
    const auto pill = fui::makeRect((full - w) / 2, y + 14, w, 40);
    target.fill(pill, dashboard::ink, 20);
    label(screen, pill.inset({0, 14, 0, 14}), name, Small, fui::TextAlign::Center, fui::Color::White);
  }

  y = height - footer;
  target.fill(fui::makeRect(kMargin, y, width, 2), dashboard::ink);
  drawWeather(screen, y + 14, width, cache, day);
  if (!tasks.empty()) {
    y += 126;
    target.fill(fui::makeRect(kMargin, y, width, 2), dashboard::ink);
    drawTasks(screen, y + 8, width, tasks);
  }

  if (cache.painted != day) {
    cache.painted = day;
    saveCache(cache);
  }
  return true;
}

bool refreshDue() {
  tm local{};
  time_t now = 0;
  return enabled() && localNow(local, now) && due(loadCache(), now);
}

void note(Issue issue, bool attempted) {
  Cache cache = loadCache();
  if (!attempted && cache.issue == issue) return;
  cache.issue = issue;
  if (attempted) cache.attempted = std::time(nullptr);
  saveCache(cache);
}

bool weatherMissing() {
  tm local{};
  time_t now = 0;
  return localNow(local, now) && !forecastFor(loadCache(), dayOf(local));
}

bool refresh(const std::function<bool()>& shouldAbort) {
  Body body;
  if (!HttpDownloader::fetchMetadata(kUrl, body, {}, shouldAbort)) return false;
  Cache cache = loadCache();
  if (!parseForecast(body.text, cache)) {
    LOG_ERR("TODAY", "bad forecast (%u bytes)", unsigned(body.text.size()));
    return false;
  }
  cache.fetched = std::time(nullptr);
  cache.issue = Issue::None;
  saveCache(cache);
  return true;
}

uint32_t secondsToWake() {
  tm local{};
  time_t now = 0;
  if (!enabled() || !localNow(local, now)) return 0;
  // A few seconds past the hour: the sleep timer drifts, and an early wake only
  // goes back to sleep for the rest.
  const bool morningNext = local.tm_hour < kMorningHour;
  tm next = local;
  next.tm_hour = morningNext ? kMorningHour : 0;
  next.tm_mday += morningNext ? 0 : 1;
  next.tm_min = 0;
  next.tm_sec = 20;
  next.tm_isdst = -1;
  const auto seconds = std::difftime(std::mktime(&next), now);
  return uint32_t(std::clamp(seconds, 20.0, 86400.0));
}

bool wakeDue() {
  tm local{};
  time_t now = 0;
  if (!enabled() || !localNow(local, now)) return false;
  const Cache cache = loadCache();
  return cache.painted != dayOf(local) || (local.tm_hour >= kMorningHour && due(cache, now));
}
}  // namespace today
