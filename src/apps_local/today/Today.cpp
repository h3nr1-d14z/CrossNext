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

#include "../../RecentBooksStore.h"
#include "../../network/HttpDownloader.h"
#include "../../util/BookProgress.h"
#include "../../util/PersonalDays.h"
#include "fontIds.h"
#include "../notes/NotesCore.h"
#include "../notes/NotesLibrary.h"
#include "../reading/ReadingStatsCore.h"
#include "../ui/Dashboard.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxScreen.h"
#include "../ui/ToyboxTheme.h"
#include "Weather.h"

namespace fui = freeink::ui;

namespace today {
namespace {
constexpr const char* kCache = "/.crosspoint/today.json";
constexpr const char* kUrl =
    "https://api.open-meteo.com/v1/forecast?latitude=21.03&longitude=105.85"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
    "&timezone=Asia%2FBangkok&forecast_days=5";
constexpr const char* kPlace = "Hà Nội";
constexpr int64_t kStaleSeconds = 3 * 3600;
constexpr int64_t kRetrySeconds = 30 * 60;
constexpr int kMorningHour = 6;
constexpr int kMaxForecast = 5;
constexpr size_t kMaxResponse = 4096;

struct Forecast {
  int day = 0;  // readingstats day index
  int code = 0, low = 0, high = 0, rain = -1;
};

struct Cache {
  int64_t fetched = 0, attempted = 0;
  int painted = 0;  // day index last drawn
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

void label(toybox::Screen& s, fui::Rect r, const char* value, int font, bool bold = false,
           fui::TextAlign align = fui::TextAlign::Left, fui::Color color = fui::Color::Black) {
  fui::TextStyle style;
  style.font = font;
  style.bold = bold;
  style.align = align;
  style.color = color;
  style.maxLines = 1;
  s.target().text(r, value, style);
}

void cloud(toybox::Screen& s, int x, int y, int w) {
  const auto shape = [&](int grow, fui::Color color) {
    toybox::disc(s, x + w * 30 / 100, y + w * 32 / 100, w * 18 / 100 + grow, color);
    toybox::disc(s, x + w * 56 / 100, y + w * 25 / 100, w * 25 / 100 + grow, color);
    s.target().fill(fui::makeRect(x + w * 8 / 100 - grow, y + w * 32 / 100 - grow, w * 84 / 100 + 2 * grow,
                                  w * 26 / 100 + 2 * grow),
                    fui::Paint::solid(color), w * 13 / 100 + grow);
  };
  shape(0, fui::Color::Black);
  shape(-4, fui::Color::White);
}

void skyIcon(toybox::Screen& s, int x, int y, int size, weather::Sky sky) {
  using weather::Sky;
  auto& t = s.target();
  if (sky == Sky::Clear || sky == Sky::Partly) {
    const bool full = sky == Sky::Clear;
    const int cx = x + size * (full ? 50 : 66) / 100, cy = y + size * (full ? 50 : 32) / 100;
    const int r = size * (full ? 22 : 17) / 100;
    static constexpr int dx[] = {100, 71, 0, -71, -100, -71, 0, 71}, dy[] = {0, 71, 100, 71, 0, -71, -100, -71};
    for (int n = 0; n < 8; ++n)
      t.line({int16_t(cx + dx[n] * (r + 7) / 100), int16_t(cy + dy[n] * (r + 7) / 100)},
             {int16_t(cx + dx[n] * (r + 15) / 100), int16_t(cy + dy[n] * (r + 15) / 100)}, 4, dashboard::ink);
    toybox::ring(s, cx, cy, r, 4, fui::Color::Black, fui::Color::White);
    if (full) return;
    cloud(s, x, y + size * 34 / 100, size * 88 / 100);
    return;
  }
  cloud(s, x, y + size * (sky == Sky::Cloudy ? 20 : 2) / 100, size);
  const int under = y + size * 68 / 100;
  if (sky == Sky::Fog)
    for (int n = 0; n < 2; ++n)
      t.fill(fui::makeRect(x + size * (14 + 10 * n) / 100, under + n * 13, size * 66 / 100, 4), dashboard::ink);
  if (sky == Sky::Rain)
    for (int n = 0; n < 3; ++n) {
      const int px = x + size * (30 + 22 * n) / 100;
      t.line({int16_t(px), int16_t(under)}, {int16_t(px - 8), int16_t(under + size * 24 / 100)}, 4, dashboard::ink);
    }
  if (sky == Sky::Storm) {
    const int px = x + size / 2;
    t.triangle({int16_t(px + 8), int16_t(under - 6)}, {int16_t(px - 12), int16_t(under + 14)},
               {int16_t(px + 4), int16_t(under + 14)}, dashboard::ink);
    t.triangle({int16_t(px - 4), int16_t(under + 10)}, {int16_t(px + 12), int16_t(under + 10)},
               {int16_t(px - 8), int16_t(under + 32)}, dashboard::ink);
  }
}

void drawDate(toybox::Screen& s, int y, int width, const tm& local, int day) {
  char text[128], year[24];
  std::snprintf(text, sizeof(text), "%d", local.tm_mday);
  dashboard::digits(s, fui::makeRect(kMargin, y, 150, 124), text);
  const int x = kMargin + 174, w = kMargin + width - x;
  label(s, fui::makeRect(x, y - 4, w, 48), kWeekdays[readingstats::weekday(day)], 2, true);
  std::snprintf(text, sizeof(text), "Tháng %d, %d", local.tm_mon + 1, local.tm_year + 1900);
  label(s, fui::makeRect(x, y + 46, w, 36), text, 1);
  const auto moon = lunar::fromSolar(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  lunar::yearName(moon.year, year, sizeof(year));
  std::snprintf(text, sizeof(text), "Âm %d/%d%s %s", moon.day, moon.month, moon.leap ? " nhuận" : "", year);
  label(s, fui::makeRect(x, y + 86, w, 36), text, 1);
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

void drawWeather(toybox::Screen& s, int y, int width, const Cache& c, int day) {
  const Forecast* now = nullptr;
  for (int n = 0; n < c.count; ++n)
    if (c.days[n].day == day) now = &c.days[n];
  if (!now) {
    label(s, fui::makeRect(kMargin, y + 36, width, 40), "Chưa có thời tiết, cần Wi-Fi", 1, false,
          fui::TextAlign::Center);
    return;
  }
  char text[96];
  skyIcon(s, kMargin + 8, y + 10, 92, weather::skyOf(now->code));
  const int x = kMargin + 124, right = kMargin + width;
  std::snprintf(text, sizeof(text), "%d–%d°", now->low, now->high);
  label(s, fui::makeRect(x, y, 170, 46), text, 2, true);
  label(s, fui::makeRect(x, y + 46, 170, 34), weather::nameOf(now->code), 1);
  if (now->rain >= 0)
    std::snprintf(text, sizeof(text), "%s · mưa %d%%", kPlace, now->rain);
  else
    std::snprintf(text, sizeof(text), "%s", kPlace);
  label(s, fui::makeRect(x, y + 84, 180, 28), text, 0);
  int row = 0;
  for (int n = 0; n < c.count && row < 3; ++n) {
    if (c.days[n].day <= day) continue;
    const int weekday = readingstats::weekday(c.days[n].day);
    char name[8];
    if (weekday == 6)
      std::snprintf(name, sizeof(name), "CN");
    else
      std::snprintf(name, sizeof(name), "T%d", weekday + 2);
    const int top = y + 4 + row++ * 37;
    label(s, fui::makeRect(right - 122, top, 34, 30), name, 0);
    std::snprintf(text, sizeof(text), "%d–%d°", c.days[n].low, c.days[n].high);
    label(s, fui::makeRect(right - 88, top, 88, 30), text, 0, false, fui::TextAlign::Right);
  }
}

bool drawBook(toybox::Screen& s, int y, int width) {
  const auto& books = RECENT_BOOKS.getBooks();
  if (books.empty()) return false;
  const auto& book = books.front();
  const int percent = loadBookProgress(book.path);
  std::string title = book.title;
  if (title.empty()) title = book.path.substr(book.path.rfind('/') + 1);
  label(s, fui::makeRect(kMargin, y, width, 36), title.c_str(), 1, true);
  if (percent < 0) return true;
  char text[8];
  std::snprintf(text, sizeof(text), "%d%%", percent);
  dashboard::bar(s, fui::makeRect(kMargin, y + 48, width - 76, 16), percent, 100);
  label(s, fui::makeRect(kMargin + width - 70, y + 40, 70, 32), text, 1, false, fui::TextAlign::Right);
  return true;
}

void drawTasks(toybox::Screen& s, int y, int bottom, int width) {
  const auto tasks = openTasks();
  if (tasks.empty()) {
    label(s, fui::makeRect(kMargin, y, width, 36), "Không có việc cần làm", 1);
    return;
  }
  constexpr int rowHeight = 42;
  const int rows = (bottom - y) / rowHeight, total = int(tasks.size());
  const int shown = total <= rows ? total : rows - 1;
  for (int n = 0; n < shown; ++n) {
    dashboard::frame(s, fui::makeRect(kMargin, y + n * rowHeight + 7, 24, 24), 2);
    label(s, fui::makeRect(kMargin + 38, y + n * rowHeight, width - 38, 38), tasks[n].c_str(), 1);
  }
  if (shown == total) return;
  char text[40];
  std::snprintf(text, sizeof(text), "và %d việc nữa", total - shown);
  label(s, fui::makeRect(kMargin + 38, y + shown * rowHeight, width - 38, 38), text, 0);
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
  pixelui::bindFonts(target, renderer);
  // The app fonts lack some Vietnamese letters and would swap face mid-screen.
  target.setFont(0, UI_10_FONT_ID);
  target.setFont(1, UI_12_FONT_ID);
  target.setFont(2, UI_12_FONT_ID);
  auto interactions = makeUniqueNoThrow<toybox::Interactions>();
  if (!interactions) {
    LOG_ERR("TODAY", "OOM: sleep screen");
    return false;
  }
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target, target.deviceContext(), noInput, *interactions);
  toybox::Screen screen(frame);
  const int width = renderer.getScreenWidth() - 2 * kMargin, bottom = renderer.getScreenHeight() - 16;
  const auto rule = [&](int y) { target.fill(fui::makeRect(kMargin, y, width, 2), dashboard::ink); };

  int y = 28;
  drawDate(screen, y, width, local, day);
  y += 138;
  char text[96];
  if (occasion(day, text, sizeof(text))) {
    target.fill(fui::makeRect(kMargin, y, width, 42), dashboard::ink);
    label(screen, fui::makeRect(kMargin + 12, y + 2, width - 24, 38), text, 1, false, fui::TextAlign::Center,
          fui::Color::White);
    y += 54;
  }
  rule(y);
  drawWeather(screen, y + 16, width, cache, day);
  y += 146;
  rule(y);
  if (drawBook(screen, y + 14, width)) {
    y += 100;
    rule(y);
  }
  drawTasks(screen, y + 14, bottom, width);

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

void noteAttempt() {
  Cache cache = loadCache();
  cache.attempted = std::time(nullptr);
  saveCache(cache);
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
