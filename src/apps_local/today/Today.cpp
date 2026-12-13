#include "Today.h"

#include <ArduinoJson.h>
#include <CrossPointSettings.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalPowerManager.h>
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
#include "../discord/DiscordWatch.h"
#include "../google/GoogleSync.h"
#include "../notes/NotesCore.h"
#include "../notes/NotesLibrary.h"
#include "../prices/Prices.h"
#include "../reading/ReadingStatsCore.h"
#include "../ui/Dashboard.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxScreen.h"
#include "../ui/ToyboxTheme.h"
#include "Weather.h"
#include "fonts/ClockDigits.h"
#include "fonts/DayDigits.h"
#include "fonts/today_10.h"
#include "fonts/today_12.h"
#include "fonts/today_14.h"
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
// US AQI by the hour, today and tomorrow, so the page can show the hour it is
// painted in. A model: over a month it followed two of the city's stations well.
constexpr const char* kAirUrl =
    "http://air-quality-api.open-meteo.com/v1/air-quality?latitude=21.03&longitude=105.85"
    "&hourly=us_aqi&timeformat=unixtime&timezone=Asia%2FBangkok&forecast_days=2";
constexpr int kAirHours = 48;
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
  int64_t airFrom = 0;  // the first hour of air
  std::vector<int> air;  // -1 for none
};

bool localNow(tm& out, time_t& now) {
  now = std::time(nullptr);
  return now > 1577836800 && localtime_r(&now, &out);
}

// The running clock, kept through deep sleep so a minute wake reads no settings.
struct ClockState {
  uint32_t magic;
  uint32_t shown;      // UTC minute on the panel
  uint32_t fullAt;     // UTC second of the next whole repaint
  int32_t utcOffset;   // seconds
  int32_t top;         // of the digits
};
RTC_NOINIT_ATTR ClockState clockState;
constexpr uint32_t kClockMagic = 0x70DAC10C;
constexpr const char* kPage = "/.crosspoint/today.page";  // without the digits
// Hours above minutes.
constexpr int kClockHeight = 255, kClockGap = 20, kDigitWidth = 142, kClockLeft = 16;
// A minute wake aims this much ahead, the time it takes to boot and paint.
constexpr int kWakeLead = 2;
// Close enough to the next minute to show it.
constexpr int kRoundUp = 5;

bool clockLive() { return clockState.magic == kClockMagic; }

// The footer page on the panel, kept through deep sleep for the next "next page".
RTC_NOINIT_ATTR uint32_t pageMagic;
RTC_NOINIT_ATTR uint32_t pageShown;
constexpr uint32_t kPageMagic = 0x70DA9A6E;
int bootPage = 0;  // the footer page every draw() of this boot shows

bool clockWanted() { return powerManager.getBatteryPercentage() >= 20; }

// Fixed cells: a narrow 1 must not shift the other digit.
void drawPair(fui::DrawTarget& target, int top, int value) {
  for (int n = 0; n < 2; ++n) {
    const char one[] = {char('0' + (n ? value % 10 : value / 10)), 0};
    numerals::draw(target, fui::makeRect(kClockLeft + n * kDigitWidth, top, kDigitWidth, kClockHeight), one,
                   fui::Color::Black, clockdigits::face, 1024);
  }
}

void drawClock(GfxRenderer& renderer, uint32_t minute) {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  auto target = toybox::makeTarget(renderer);
  const int ofDay = int((int64_t(minute) + clockState.utcOffset / 60) % 1440);
  drawPair(target, clockState.top, ofDay / 60);
  drawPair(target, clockState.top + kClockHeight + kClockGap, ofDay % 60);
}

bool loadPage(GfxRenderer& renderer) {
  HalFile file;
  if (!Storage.openFileForRead("TODAY", kPage, file)) return false;
  const size_t size = renderer.getBufferSize();
  const bool ok = file.size() == size && file.read(renderer.getFrameBuffer(), size) == int(size);
  file.close();
  return ok;
}

bool savePage(GfxRenderer& renderer) {
  HalFile file;
  if (!Storage.openFileForWrite("TODAY", kPage, file)) return false;
  const bool ok = file.write(renderer.getFrameBuffer(), renderer.getBufferSize()) == renderer.getBufferSize();
  file.close();
  return ok;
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
  c.airFrom = doc["airFrom"] | int64_t(0);
  for (JsonVariantConst v : doc["air"].as<JsonArrayConst>()) c.air.push_back(v | -1);
  if (doc["air"].isNull()) c.fetched = 0;  // saved before 1.11.0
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
  doc["airFrom"] = c.airFrom;
  auto air = doc["air"].to<JsonArray>();
  for (const int v : c.air) air.add(v);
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

bool parseAir(const std::string& text, Cache& c) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) return false;
  const auto hourly = doc["hourly"];
  const int64_t from = hourly["time"][0] | int64_t(0);
  std::vector<int> air;
  for (JsonVariantConst v : hourly["us_aqi"].as<JsonArrayConst>())
    if (air.size() < kAirHours) air.push_back(v.isNull() ? -1 : rounded(v | 0.0f));
  if (!from || air.empty()) return false;
  c.airFrom = from;
  c.air = std::move(air);
  return true;
}

int airAt(const Cache& c, int64_t now) {
  const int64_t hour = (now - c.airFrom) / 3600;
  return now >= c.airFrom && hour < int64_t(c.air.size()) ? c.air[hour] : -1;
}

// What is still to do, the loose tasks first and then each list.
struct OpenTask {
  std::string text;
  int due = 0;
};
std::vector<OpenTask> openTasks() {
  std::vector<OpenTask> out;
  for (auto& task : googlesync::openTasks()) out.push_back({std::move(task.text), task.due});
  const bool google = googlesync::configured();
  notes::Library library;
  library.filterTasks(true);
  library.scan();
  const auto collect = [&](const std::string& name) {
    std::string doc;
    if (!library.load(name, doc)) return;
    const auto lines = notes::parse(doc);
    for (const size_t i : notes::drawnLines(doc, lines))
      if (lines[i].isTask && !lines[i].checked) out.push_back({notes::textOf(doc, lines[i])});
  };
  if (!google) collect(notes::kFreeTasksName);
  for (const auto& entry : library.entries()) collect(entry.name);
  return out;
}

constexpr const char* kWeekdays[] = {"Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy", "Chủ Nhật"};
constexpr int kMargin = 24;
enum Font : uint8_t { Small = 0, Text = 1, Large = 2, Strong = 3 };

// Be Vietnam Pro: the app fonts lack some Vietnamese letters and swap face
// in the middle of a word.
void bindTodayFonts(fui::GfxRendererTarget& target, GfxRenderer& renderer) {
  static const EpdFont small(&today_10), text(&today_12), large(&today_18), strong(&today_14);
  constexpr int ids[] = {0x70DA010, 0x70DA012, 0x70DA018, 0x70DA014};
  const EpdFont* fonts[] = {&small, &text, &large, &strong};
  for (int n = 0; n < 4; ++n) {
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
bool occasion(int day, char* out, size_t size, bool& isToday) {
  const auto days = personaldays::load();
  for (int ahead = 0; ahead <= 7; ++ahead) {
    const auto date = readingstats::dateFromDay(day + ahead), after = readingstats::dateFromDay(day + ahead + 1);
    const char* name = personaldays::nameOf(days.data(), int(days.size()),
                                            lunar::fromSolar(date.year, date.month, date.day),
                                            lunar::fromSolar(after.year, after.month, after.day), date.month, date.day);
    if (!name) continue;
    isToday = !ahead;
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

const char* offlineText(Issue issue) {
  switch (issue) {
    case Issue::NoNetwork:
      return "chưa lưu Wi-Fi nào";
    case Issue::NotJoined:
      return "không vào được Wi-Fi";
    case Issue::LowBattery:
      return "pin yếu, chưa đồng bộ";
    case Issue::Stopped:
      return "đã dừng đồng bộ";
    default:
      return nullptr;
  }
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

// Right-aligned and 28px tall; white on black when it is time to charge.
void drawBattery(toybox::Screen& s, int right, int top, int percent) {
  const bool low = percent < 30;
  const auto color = low ? fui::Color::White : fui::Color::Black;
  const auto paint = fui::Paint::solid(color);
  char text[8];
  std::snprintf(text, sizeof(text), "%d%%", percent);
  if (low) s.target().fill(fui::makeRect(right - 98, top, 98, 28), dashboard::ink, 6);
  const int end = right - (low ? 8 : 0), x = end - (percent < 100 ? 84 : 90);
  s.target().stroke(fui::makeRect(x, top + 7, 26, 14), paint, 2, 3);
  s.target().fill(fui::makeRect(x + 26, top + 11, 3, 6), paint);
  s.target().fill(fui::makeRect(x + 4, top + 11, std::max(2, 18 * percent / 100), 6), paint);
  label(s, fui::makeRect(end - 54, top, 54, 28), text, Small, fui::TextAlign::Right, color);
}

// Right-aligned, up from the bottom: the air, rain, temperatures and the sky.
void drawWeatherToday(toybox::Screen& s, int left, int bottom, int width, const Forecast& now, int air) {
  char text[32];
  const bool mask = weather::needsMask(air);
  int top = bottom - 188;
  if (air >= 0) {
    top -= 29;
    std::snprintf(text, sizeof(text), "AQI %d %s", air, weather::airName(air));
    if (mask) {
      top -= 31;
      const auto box = fui::makeRect(left, bottom - 28, width, 30);
      s.target().fill(box, dashboard::ink, 6);
      label(s, box, "Khẩu trang!", Small, fui::TextAlign::Center, fui::Color::White);
    }
    label(s, fui::makeRect(left, bottom - (mask ? 58 : 27), width, 28), text, Small, fui::TextAlign::Right);
  }
  const int icon = mask ? 56 : 84;  // a smaller sky makes room for the advice
  skyIcon(s, left + width - icon, top + 84 - icon, icon, weather::skyOf(now.code));
  std::snprintf(text, sizeof(text), "%d°", now.high);
  label(s, fui::makeRect(left, top + 84, width, 48), text, Large, fui::TextAlign::Right);
  std::snprintf(text, sizeof(text), "thấp %d°", now.low);
  label(s, fui::makeRect(left, top + 132, width, 28), text, Small, fui::TextAlign::Right);
  if (now.rain < 0) return;
  std::snprintf(text, sizeof(text), "mưa %d%%", now.rain);
  label(s, fui::makeRect(left, top + 161, width, 28), text, Small, fui::TextAlign::Right);
}

// The coming days, 98px tall. False when there are none.
bool drawForecast(toybox::Screen& s, int top, int width, const Cache& c, int day) {
  int count = 0;
  for (int n = 0; n < c.count; ++n) count += c.days[n].day > day;
  count = std::min(count, 4);
  if (!count) return false;
  const int column = width / count;
  char text[32];
  for (int n = 0, drawn = 0; n < c.count && drawn < count; ++n) {
    const auto& next = c.days[n];
    if (next.day <= day) continue;
    const int left = kMargin + column * drawn++, weekday = readingstats::weekday(next.day);
    if (weekday == 6)
      std::snprintf(text, sizeof(text), "CN");
    else
      std::snprintf(text, sizeof(text), "T%d", weekday + 2);
    label(s, fui::makeRect(left, top, column, 26), text, Small, fui::TextAlign::Center);
    skyIcon(s, left + (column - 40) / 2, top + 29, 40, weather::skyOf(next.code));
    std::snprintf(text, sizeof(text), "%d–%d°", next.low, next.high);
    label(s, fui::makeRect(left, top + 72, column, 26), text, Small, fui::TextAlign::Center);
  }
  return true;
}

// What is still on today, or from the evening tomorrow when today is done.
std::vector<std::string> agenda(int day, int minute) {
  std::vector<std::string> out;
  const auto events = googlesync::events(day, day + 1);
  for (const bool tomorrow : {false, true}) {
    if (tomorrow && (!out.empty() || minute < 18 * 60)) break;
    // Appointments before whatever lasts all day.
    for (size_t n = 0; n < 2 * events.size(); ++n) {
      const auto& e = events[n % events.size()];
      const bool allDay = e.start == 0 && e.end >= 1440;
      if (allDay != (n >= events.size())) continue;
      if (e.day != day + tomorrow || (!tomorrow && e.end <= minute)) continue;
      char when[32] = "";
      if (allDay)
        std::snprintf(when, sizeof(when), "%s", tomorrow ? "Mai: " : "");
      else
        std::snprintf(when, sizeof(when), "%s%02d:%02d  ", tomorrow ? "Mai " : "", e.start / 60, e.start % 60);
      out.push_back(when + e.title);
    }
  }
  return out;
}

constexpr int kPriceBand = 80;

// When a price was fetched: "15:00", or the date once the day has passed.
std::string fetchedAt(int64_t at, int day) {
  const time_t then = at;
  tm local{};
  localtime_r(&then, &local);
  char text[16];
  if (dayOf(local) == day)
    std::snprintf(text, sizeof(text), "%02d:%02d", local.tm_hour, local.tm_min);
  else
    std::snprintf(text, sizeof(text), "%d/%d", local.tm_mday, local.tm_mon + 1);
  return text;
}

// The last week as a line, ending in a dot at the price now.
void drawTrend(toybox::Screen& s, fui::Rect r, const std::vector<double>& days) {
  if (days.size() < 2) return;
  const auto [low, high] = std::minmax_element(days.begin(), days.end());
  const double span = *high - *low;
  const auto at = [&](size_t n) {
    const double up = span > 0 ? (days[n] - *low) / span : 0.5;
    return fui::Point{int16_t(r.x + r.width * int(n) / int(days.size() - 1)), int16_t(r.y + r.height - up * r.height)};
  };
  for (size_t n = 1; n < days.size(); ++n) s.target().line(at(n - 1), at(n), 2, dashboard::ink);
  const auto end = at(days.size() - 1);
  toybox::disc(s, end.x, end.y, 4, fui::Color::Black);
}

// Up to two with the last week beside the price; three or four as narrow columns.
void drawPrices(toybox::Screen& s, int top, int width, const std::vector<prices::Item>& items, int day, int64_t now) {
  const auto right = fui::TextAlign::Right;
  const int count = int(items.size()), gap = count == 4 ? 8 : 20;
  const int cell = (width - gap * (count - 1)) / count;
  for (int n = 0; n < count; ++n) {
    const auto& item = items[n];
    const int x = kMargin + n * (cell + gap);
    const std::string name = prices::nameOf(item.id, true);
    const std::string price = item.days.empty() ? "chưa có" : prices::priceText(item.id, item.days.back());
    // A price that missed its three-hourly update says when it is from.
    const std::string note =
        item.at && now - item.at > 4 * 3600 ? fetchedAt(item.at, day) : prices::changeText(item.days);
    const Font font = item.days.empty() || count == 4 ? Small : count == 3 ? Text : Strong;
    if (count > 2) {
      label(s, fui::makeRect(x, top + 1, cell, 24), name.c_str(), Small);
      label(s, fui::makeRect(x, top + 24, cell, 30), price.c_str(), font);
      label(s, fui::makeRect(x, top + 52, cell, 24), note.c_str(), Small);
      continue;
    }
    label(s, fui::makeRect(x, top + 8, cell - 76, 26), name.c_str(), Small);
    label(s, fui::makeRect(x + cell - 76, top + 8, 76, 26), note.c_str(), Small, right);
    label(s, fui::makeRect(x, top + 34, 144, 38), price.c_str(), font);
    drawTrend(s, fui::makeRect(x + 150, top + 43, cell - 155, 22), item.days);
  }
}

// Below the rule: what is coming up and what is left to do, or the coming days
// when that leaves room.
// The events and tasks past the first page, three to a page. Returns the page
// drawn, 0 when there is no such page and the first was drawn instead.
int drawFooter(toybox::Screen& s, int top, int bottom, int width, const char* occasionText, bool occasionToday,
               const Cache& c, int day, int minute, const std::string& problem, int page) {
  constexpr int row = 40, rows = 3;
  const auto tasks = openTasks();
  const auto events = agenda(day, minute);
  std::vector<std::string> notices;
  if (!problem.empty()) notices.push_back(problem);
  // One row, and only while someone's tag waits unread in the app.
  if (std::string tagged = discordwatch::line(); !tagged.empty()) notices.push_back(std::move(tagged));
  // Tasks keep one row, and a countdown gives way to today's calendar.
  const int limit = tasks.empty() ? rows : rows - 1;
  const bool countdown = occasionText && !occasionToday;
  if (occasionText && int(notices.size() + (countdown ? events.size() : 0)) < limit)
    notices.push_back(occasionText);
  const int eventRows = std::min(int(events.size()), limit - int(notices.size()));
  const int hidden = int(events.size()) - eventRows;
  notices.insert(notices.end(), events.begin(), events.begin() + eventRows);
  const int lines = int(notices.size());
  const int total = int(tasks.size()), room = rows - lines;
  const int shown = total <= room ? total : room - 1;
  const int used = lines + std::min(total, room);
  if (page > 0) {
    // What the first page left out: its hidden events, then its hidden tasks.
    const int rest = hidden + (total - std::max(shown, 0));
    const int pages = (rest + rows - 1) / rows;
    if (page <= pages) {
      const int first = (page - 1) * rows, count = std::min(rows, rest - first);
      int at = top + (bottom - top - count * row) / 2;
      for (int n = 0; n < count; ++n, at += row) {
        const int index = first + n;
        // The page number at the end of the last row, as "+3" is on the first page.
        const int more = n == count - 1 ? 56 : 0;
        if (more) {
          char number[12];
          std::snprintf(number, sizeof(number), "%d/%d", page + 1, pages + 1);
          label(s, fui::makeRect(kMargin + width - more, at, more, row), number, Small, fui::TextAlign::Right);
        }
        if (index < hidden) {
          label(s, fui::makeRect(kMargin, at, width - more, row), events[eventRows + index].c_str(), Text);
          continue;
        }
        const auto& task = tasks[std::max(shown, 0) + index - hidden];
        s.target().stroke(fui::makeRect(kMargin, at + 10, 22, 22), dashboard::ink, 2, 5);
        const std::string due = googlesync::dueLabel(task.due, day, true);
        const int dueWidth = due.empty() || more ? 0 : 104;
        label(s, fui::makeRect(kMargin + 34, at, width - 34 - dueWidth - more, row), task.text.c_str(), Text);
        if (dueWidth)
          label(s, fui::makeRect(kMargin + width - dueWidth, at, dueWidth, row), due.c_str(), Small,
                fui::TextAlign::Right);
      }
      return page;
    }
  }
  int y = top + (bottom - top - used * row) / 2;
  if (used <= 1) {
    const int height = 98 + used * row;
    const int start = top + (bottom - top - height) / 2;
    if (drawForecast(s, start, width, c, day)) y = start + 98;
  }
  for (int n = 0; n < lines; ++n, y += row) {
    const int more = n == lines - 1 && hidden > 0 ? 56 : 0;
    label(s, fui::makeRect(kMargin, y, width - more, row), notices[n].c_str(), Text);
    if (!more) continue;
    char count[12];
    std::snprintf(count, sizeof(count), "+%d", hidden);
    label(s, fui::makeRect(kMargin + width - more, y, more, row), count, Text, fui::TextAlign::Right);
  }
  for (int n = 0; n < shown; ++n, y += row) {
    s.target().stroke(fui::makeRect(kMargin, y + 10, 22, 22), dashboard::ink, 2, 5);
    const std::string due = googlesync::dueLabel(tasks[n].due, day, true);
    const int dueWidth = due.empty() ? 0 : 104;
    label(s, fui::makeRect(kMargin + 34, y, width - 34 - dueWidth, row), tasks[n].text.c_str(), Text);
    if (dueWidth)
      label(s, fui::makeRect(kMargin + width - dueWidth, y, dueWidth, row), due.c_str(), Small, fui::TextAlign::Right);
  }
  if (shown == total) return 0;
  char text[40];
  const int indent = shown ? 34 : 0;
  std::snprintf(text, sizeof(text), shown ? "và %d việc nữa" : "%d việc cần làm", total - shown);
  label(s, fui::makeRect(kMargin + indent, y, width - indent, row), text, Text);
  return 0;
}
}  // namespace

void requestNextPage() { bootPage = (pageMagic == kPageMagic ? int(pageShown) : 0) + 1; }

bool enabled() { return SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::TODAY; }

static bool drawPage(GfxRenderer& renderer, bool withClock) {
  clockState.magic = 0;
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

  char text[64], name[96];
  const bool clock = withClock && clockWanted();
  const int battery = std::min<int>(powerManager.getBatteryPercentage(), 100);
  const char* weekday = kWeekdays[readingstats::weekday(day)];
  const auto moon = lunar::fromSolar(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  const auto* weatherNow = forecastFor(cache, day);

  // The clock on the left, everything about the day in a column on the right.
  constexpr int clockTop = 22, clockBottom = clockTop + 2 * kClockHeight + kClockGap;
  constexpr int clockWidth = 2 * kDigitWidth, left = kClockLeft + clockWidth + 4;
  const int column = full - kMargin - left;
  const auto right = fui::TextAlign::Right;
  // The battery heads the column, above the date.
  int y = clockTop - 6;
  drawBattery(screen, full - kMargin, y, battery);
  y += 32;
  if (clock) {
    label(screen, fui::makeRect(left, y, column, 38), weekday, Strong, right);
    std::snprintf(text, sizeof(text), "%d", local.tm_mday);
    numerals::draw(target, fui::makeRect(left, y + 46, column, 108), text, fui::Color::Black, daydigits::face, 1024,
                   true);
    std::snprintf(text, sizeof(text), "tháng %d", local.tm_mon + 1);
    label(screen, fui::makeRect(left, y + 160, column, 32), text, Text, right);
    y += 196;
  } else {
    // No clock on a low battery: the day takes its place.
    const auto centre = fui::TextAlign::Center;
    constexpr int dayTop = (clockTop + clockBottom - kClockHeight - 24 - 84) / 2;
    std::snprintf(text, sizeof(text), "%d", local.tm_mday);
    numerals::draw(target, fui::makeRect(kClockLeft, dayTop, clockWidth, kClockHeight), text, fui::Color::Black,
                   clockdigits::face, 1024);
    constexpr int below = dayTop + kClockHeight + 24;
    label(screen, fui::makeRect(kClockLeft, below, clockWidth, 50), weekday, Large, centre);
    std::snprintf(text, sizeof(text), "tháng %d, %d", local.tm_mon + 1, local.tm_year + 1900);
    label(screen, fui::makeRect(kClockLeft, below + 50, clockWidth, 34), text, Text, centre);
  }
  label(screen, fui::makeRect(left, y, column, 28), moon.leap ? "Âm nhuận" : "Âm lịch", Small, right);
  std::snprintf(text, sizeof(text), "%d/%d", moon.day, moon.month);
  label(screen, fui::makeRect(left, y + 28, column, 38), text, Strong, right);
  if (weatherNow) {
    drawWeatherToday(screen, left, clockBottom, column, *weatherNow, airAt(cache, now));
  } else {
    fui::TextStyle style;
    style.font = Small;
    style.align = right;
    style.maxLines = 5;
    target.text(fui::makeRect(left + 8, clockBottom - 150, column - 8, 150), issueText(cache.issue), style);
  }

  bool occasionToday = false;
  const char* notice = occasion(day, name, sizeof(name), occasionToday) ? name : nullptr;
  const auto followed = prices::load();
  int rule = clockBottom + (followed.empty() ? 44 : 18);
  target.fill(fui::makeRect(kMargin, rule, width, 2), dashboard::ink);
  if (!followed.empty()) {
    drawPrices(screen, rule + 2, width, followed, day, now);
    rule += 2 + kPriceBand;
    target.fill(fui::makeRect(kMargin, rule, width, 2), dashboard::ink);
  }
  pageShown = uint32_t(drawFooter(screen, rule + 4, height - 8, width, notice, occasionToday, cache, day,
                                  local.tm_hour * 60 + local.tm_min, googlesync::status(now, offlineText(cache.issue)),
                                  bootPage));
  pageMagic = kPageMagic;

  if (clock) {
    // Without the saved page the digits could never change: show the day instead.
    if (!savePage(renderer)) {
      LOG_ERR("TODAY", "could not write %s", kPage);
      return drawPage(renderer, false);
    }
    tm utc{};
    gmtime_r(&now, &utc);
    const int seconds = (local.tm_hour - utc.tm_hour) * 3600 + (local.tm_min - utc.tm_min) * 60;
    const int days = local.tm_year != utc.tm_year ? local.tm_year - utc.tm_year : local.tm_yday - utc.tm_yday;
    clockState = {kClockMagic, uint32_t(now / 60), uint32_t(now + 3600 - local.tm_min * 60 - local.tm_sec),
                  days * 86400 + seconds, clockTop};
    drawClock(renderer, clockState.shown);
  }
  if (cache.painted != day) {
    cache.painted = day;
    saveCache(cache);
  }
  return true;
}

bool draw(GfxRenderer& renderer) { return drawPage(renderer, true); }

// The minute to show now. The one at fullAt belongs to the whole repaint.
static uint32_t minuteNow() {
  return std::min<uint32_t>(uint32_t(std::time(nullptr) + kRoundUp) / 60, clockState.fullAt / 60 - 1);
}

Tick tick() {
  if (!clockLive()) return Tick::FullPage;
  const int64_t now = std::time(nullptr);
  // Also when the clock was set back.
  if (now >= clockState.fullAt || now + 120 < int64_t(clockState.shown) * 60) {
    clockState.magic = 0;
    return Tick::FullPage;
  }
  return minuteNow() > clockState.shown ? Tick::Paint : Tick::TooEarly;
}

bool drawShownMinute(GfxRenderer& renderer) {
  if (!loadPage(renderer)) {
    clockState.magic = 0;
    return false;
  }
  drawClock(renderer, clockState.shown);
  return true;
}

bool drawNextMinute(GfxRenderer& renderer) {
  if (!loadPage(renderer)) {
    clockState.magic = 0;
    return false;
  }
  clockState.shown = minuteNow();
  drawClock(renderer, clockState.shown);
  return true;
}

bool refreshDue(bool unattended) {
  tm local{};
  time_t now = 0;
  if (!enabled() || !localNow(local, now)) return false;
  // Nobody reads it at night; midnight has brought the new day's data.
  if (unattended && local.tm_hour > 0 && local.tm_hour < kMorningHour) return false;
  const Cache cache = loadCache();
  if ((!unattended || local.tm_hour % 6 == 0) && due(cache, now)) return true;
  // Not again right after failing to join the network, but soon enough for
  // someone setting it up.
  if (unattended && local.tm_hour % 3) return false;
  if (prices::due(now) && olderThan(cache.attempted, now, kRetrySeconds)) return true;
  if (olderThan(cache.attempted, now, kRetrySeconds) && discordwatch::due(now, unattended ? 150 : 30)) return true;
  return olderThan(cache.attempted, now, googlesync::waiting(now) ? 60 : kRetrySeconds) &&
         googlesync::due(now, unattended);
}

void note(Issue issue, bool attempted) {
  Cache cache = loadCache();
  if (!attempted && cache.issue == issue) return;
  cache.issue = issue;
  if (attempted) cache.attempted = std::time(nullptr);
  saveCache(cache);
}

bool incomplete() {
  tm local{};
  time_t now = 0;
  return localNow(local, now) && (!forecastFor(loadCache(), dayOf(local)) || googlesync::waiting(now));
}

static bool refreshWeather(const std::function<bool()>& shouldAbort) {
  Body body;
  if (!HttpDownloader::fetchMetadata(kUrl, body, {}, shouldAbort)) return false;
  Cache cache = loadCache();
  if (!parseForecast(body.text, cache)) {
    LOG_ERR("TODAY", "bad forecast (%u bytes)", unsigned(body.text.size()));
    return false;
  }
  // Two days are kept, so one failure here goes unnoticed.
  Body air;
  if (!HttpDownloader::fetchMetadata(kAirUrl, air, {}, shouldAbort) || !parseAir(air.text, cache))
    LOG_ERR("TODAY", "no air quality (%u bytes)", unsigned(air.text.size()));
  cache.fetched = std::time(nullptr);
  cache.issue = Issue::None;
  saveCache(cache);
  return true;
}

bool refresh(const std::function<bool()>& shouldAbort, bool& changed, const bool force) {
  const int64_t now = std::time(nullptr);
  const bool wanted = force || olderThan(loadCache().fetched, now, kStaleSeconds);
  const bool ok = !wanted || refreshWeather(shouldAbort);
  changed |= wanted && ok;
  // These mark their own try, so a second attempt at the weather does not repeat them.
  if (!shouldAbort() && (force || prices::due(now))) changed |= prices::run(now, shouldAbort);
  if (!shouldAbort() && (googlesync::due(now, false) || (force && googlesync::configured())))
    changed |= googlesync::run(now, shouldAbort);
  // While the radio is up anyway, a few minutes is old enough.
  if (!shouldAbort() && discordwatch::due(now, force ? 0 : 5)) changed |= discordwatch::run(now, shouldAbort);
  return ok;
}

uint32_t secondsToWake() {
  if (clockLive()) {
    const int64_t next = (int64_t(clockState.shown) + 1) * 60;
    // The whole repaint reads the date, so it must not come early.
    const int64_t at = next >= clockState.fullAt ? int64_t(clockState.fullAt) + 1 : next - kWakeLead;
    return uint32_t(std::clamp<int64_t>(at - std::time(nullptr), 1, 120));
  }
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
  if (clockWanted() && !clockLive()) return true;
  const Cache cache = loadCache();
  return cache.painted != dayOf(local) || (local.tm_hour >= kMorningHour && due(cache, now));
}
}  // namespace today
