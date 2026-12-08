#include "ToolsScreens.h"

#include <I18n.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../reading/ReadingStatsCore.h"
#include "../ui/Dashboard.h"
#include "../ui/PixelMenu.h"
#include "../ui/ToolsDigits.h"
#include "../ui/ToyboxIcons.h"
#include "util/PersonalDays.h"

namespace toolsui {
namespace fui = freeink::ui;
namespace {
constexpr auto ink = fui::Paint::solid(fui::Color::Black);
void text(toybox::Screen& s, fui::Rect r, const char* label, int font = 1) {
  pixelui::text(s.target(), r, label, font, fui::Color::Black, fui::TextAlign::Center);
}
void button(toybox::Screen& s, Work& w, fui::Rect r, const char* label, fui::ActionId action, bool selected = false) {
  pixelui::copyCaps(w.label, sizeof(w.label), label);
  w.button = {};
  w.button.label = w.label;
  fui::TextStyle probe;
  probe.font = 0;
  w.button.text.font = s.target().measureText(0, w.label, probe).width > r.width - 16 ? 3 : 0;
  w.button.text.align = fui::TextAlign::Center;
  w.button.styles = pixelui::buttonStyles();
  w.button.action = action;
  w.button.minTouchSize = 0;
  w.button.state = selected ? fui::StateSelected : fui::StateNormal;
  s.button(w.button, r);
}
constexpr StrId months[] = {StrId::STR_READING_MONTH_01, StrId::STR_READING_MONTH_02, StrId::STR_READING_MONTH_03,
                            StrId::STR_READING_MONTH_04, StrId::STR_READING_MONTH_05, StrId::STR_READING_MONTH_06,
                            StrId::STR_READING_MONTH_07, StrId::STR_READING_MONTH_08, StrId::STR_READING_MONTH_09,
                            StrId::STR_READING_MONTH_10, StrId::STR_READING_MONTH_11, StrId::STR_READING_MONTH_12};
constexpr StrId weekdays[] = {StrId::STR_STATS_MONDAY,   StrId::STR_STATS_TUESDAY, StrId::STR_STATS_WEDNESDAY,
                              StrId::STR_STATS_THURSDAY, StrId::STR_STATS_FRIDAY,  StrId::STR_STATS_SATURDAY,
                              StrId::STR_STATS_SUNDAY};
void caps(toybox::Screen& s, Work& w, fui::Rect r, const char* label, int font = 1) {
  pixelui::copyCaps(w.label, sizeof(w.label), label);
  text(s, r, w.label, font);
}
void control(toybox::Screen& s, Work& w, fui::Rect r, const char* value, fui::ActionId action, int argument = 0,
             bool primary = false, const freeink::Icon* icon = nullptr) {
  pixelui::copyCaps(w.label, sizeof(w.label), value);
  dashboard::button(s, r, w.label, action, argument, primary, icon);
}
const char* dayName(const Model& m, const lunar::Date& d, const lunar::Date& next, int month, int day) {
  return personaldays::nameOf(m.personal, m.personalCount, d, next, month, day);
}
lunar::Date lunarOf(int dayIndex) {
  const auto date = readingstats::dateFromDay(dayIndex);
  return lunar::fromSolar(date.year, date.month, date.day);
}
struct CalendarGrid {
  fui::Rect rect;
  int offset, days, rows;
};
CalendarGrid calendarGrid(fui::Rect body, const Model& m) {
  const bool wide = body.width > body.height;
  const int navH = wide ? 42 : 48, gap = wide ? 10 : 8, rotateH = wide ? 40 : 48;
  const int footer = 2 * rotateH + 2 * gap;
  const int first = readingstats::dayIndex({m.year, m.month, 1});
  const int offset = (readingstats::weekday(first) + (m.sunday ? 1 : 0)) % 7;
  const int days = readingstats::daysInMonth(m.year, m.month);
  const int rows = 1 + (offset + days + 6) / 7;
  // Upright, the rest is for what is on that day.
  const int height = wide ? body.height - navH - gap - footer : rows * 47;
  return {fui::makeRect(body.x, body.y + navH + gap, body.width, height), offset, days, rows};
}
// What is on that day, a page at a time: a tap shows the next.
void agenda(toybox::Screen& s, const Model& m, fui::Rect r) {
  constexpr int row = 36;
  if (!m.message.empty()) {
    r.height -= 28;
    dashboard::prose(s, fui::makeRect(r.x, r.bottom(), r.width, 28), m.message.c_str());
  }
  const int count = int(m.agenda.size()), fit = std::max(1, r.height / row);
  if (!count) {
    if (m.google) dashboard::prose(s, fui::makeRect(r.x, r.y, r.width, row), tr(STR_GOOGLE_NOTHING));
    return;
  }
  const int size = count > fit ? std::max(2, fit - 1) : fit;
  // A heading never ends a page.
  std::vector<int> starts{0};
  for (int end = size; end < count; end = starts.back() + size) {
    if (m.agenda[end - 1].heading) --end;
    starts.push_back(end);
  }
  const int pages = int(starts.size()), page = (m.agendaPage % pages + pages) % pages;
  int y = r.y;
  for (int n = starts[page]; n < (page + 1 < pages ? starts[page + 1] : count); ++n, y += row) {
    const auto& item = m.agenda[n];
    if (item.heading) {
      pixelui::text(s.target(), fui::makeRect(r.x + 4, y + 4, r.width - 8, row - 8), item.text.c_str(), 0,
                    fui::Color::Black, fui::TextAlign::Left);
      s.target().fill(fui::makeRect(r.x, y + row - 4, r.width, 2), ink);
      continue;
    }
    const int indent = item.task ? 34 : 0;
    if (indent) s.target().stroke(fui::makeRect(r.x + 4, y + 8, 20, 20), ink, 2, 4);
    dashboard::prose(s, fui::makeRect(r.x + 4 + indent, y, r.width - 8 - indent, row), item.text.c_str(),
                     fui::TextAlign::Left);
  }
  if (pages == 1) return;
  char more[40];
  std::snprintf(more, sizeof(more), tr(STR_GOOGLE_MORE), page + 1, pages);
  dashboard::prose(s, fui::makeRect(r.x, r.y + size * row, r.width, row), more);
  dashboard::hit(s, r, MoreAgenda);
}
void rotateButton(toybox::Screen& s, const Model& m, fui::Rect r) {
  dashboard::frame(s, r);
  dashboard::icon(s, r.inset(fui::Insets{9, 9, 9, 9}), m.rotateRight ? extra_rotate_cw_32 : extra_rotate_ccw_32);
  dashboard::hit(s, r, Rotate);
}
void week(toybox::Screen& s, const Model& m, Work& w, fui::Rect body) {
  constexpr int h = 48, gap = 8;
  agenda(s, m, fui::makeRect(body.x, body.y, body.width, body.height - h - gap));
  const int y = body.bottom() - h, half = (body.width - h - 2 * gap) / 2;
  button(s, w, fui::makeRect(body.x, y, half, h), tr(STR_CALENDAR_MONTH), Month);
  button(s, w, fui::makeRect(body.x + half + gap, y, half, h), tr(STR_GOOGLE_SYNC), Sync);
  rotateButton(s, m, fui::makeRect(body.right() - h, y, h, h));
}
void calendar(toybox::Screen& s, const Model& m, Work& w, fui::Rect body) {
  const bool wide = body.width > body.height;
  const int navH = wide ? 42 : 48, gap = wide ? 10 : 8, rotateH = wide ? 40 : 48;
  std::snprintf(w.label, sizeof(w.label), "%s %d", I18N.get(months[m.month - 1]), m.year);
  caps(s, w, fui::makeRect(body.x + navH + 8, body.y, body.width - 2 * navH - 16, navH), w.label);
  button(s, w, fui::makeRect(body.x, body.y, navH, navH), "<", Previous);
  button(s, w, fui::makeRect(body.right() - navH, body.y, navH, navH), ">", Next);
  const int first = readingstats::dayIndex({m.year, m.month, 1});
  const auto layout = calendarGrid(body, m);
  const int offset = layout.offset, days = layout.days, rows = layout.rows;
  const auto grid = layout.rect;
  static constexpr StrId names[] = {StrId::STR_READING_MON, StrId::STR_READING_TUE, StrId::STR_READING_WED,
                                    StrId::STR_READING_THU, StrId::STR_READING_FRI, StrId::STR_READING_SAT,
                                    StrId::STR_READING_SUN};
  for (int col = 0; col < 7; ++col) {
    const int x = grid.x + col * grid.width / 7, right = grid.x + (col + 1) * grid.width / 7;
    caps(s, w, fui::makeRect(x, grid.y, right - x, grid.height / rows), I18N.get(names[(col + (m.sunday ? 6 : 0)) % 7]),
         0);
  }
  auto moon = lunarOf(first);
  for (int d = 1; d <= days; ++d) {
    const int n = offset + d - 1, col = n % 7, row = 1 + n / 7;
    const int x = grid.x + col * grid.width / 7, y = grid.y + row * grid.height / rows;
    const auto cell =
        fui::makeRect(x, y, grid.x + (col + 1) * grid.width / 7 - x, grid.y + (row + 1) * grid.height / rows - y);
    const bool selected = first + d - 1 == m.selected;
    if (selected) s.target().fill(cell, ink);
    const auto color = selected ? fui::Color::White : fui::Color::Black;
    // Only a 29th or 30th can be followed by a new month; the rest just count up.
    auto next = moon;
    if (moon.day < 29)
      ++next.day;
    else
      next = lunarOf(first + d);
    const bool roomy = cell.height >= 46;
    std::snprintf(w.label, sizeof(w.label), "%d", d);
    pixelui::text(s.target(), roomy ? fui::makeRect(cell.x, cell.y + 2, cell.width, cell.height * 58 / 100) : cell,
                  w.label, 1, color, fui::TextAlign::Center);
    if (roomy) {
      std::snprintf(w.label, sizeof(w.label), moon.day == 1 ? "%d/%d" : "%d", moon.day, moon.month);
      const int top = cell.height * 58 / 100;
      pixelui::text(s.target(), fui::makeRect(cell.x, cell.y + top, cell.width, cell.height - top - 2), w.label, 3,
                    color, fui::TextAlign::Center);
    }
    if (dayName(m, moon, next, m.month, d))
      s.target().fill(fui::makeRect(cell.right() - 13, cell.y + 6, 7, 7), fui::Paint::solid(color));
    if (m.busy & (1u << (d - 1)))
      s.target().fill(fui::makeRect(cell.x + 5, cell.y + 5, 8, 8), fui::Paint::solid(color), 4);
    moon = next;
  }
  for (int col = 1; col < 7; ++col)
    s.target().line({int16_t(grid.x + col * grid.width / 7), grid.y},
                    {int16_t(grid.x + col * grid.width / 7), grid.bottom()}, 2, ink);
  for (int row = 1; row < rows; ++row)
    s.target().line({grid.x, int16_t(grid.y + row * grid.height / rows)},
                    {grid.right(), int16_t(grid.y + row * grid.height / rows)}, 2, ink);
  lightui::outline(s.target(), grid, ink, pixelui::kBorder);
  s.frame().hit(grid, SelectDay, 0, fui::InputTouch | fui::InputPointerOnly);
  const int dayTop = grid.y + grid.height / rows;
  s.frame().navigationGrid(fui::makeRect(grid.x, dayTop, grid.width, grid.bottom() - dayTop), 7, rows - 1);
  const auto selected = readingstats::dateFromDay(m.selected);
  char date[128];
  std::snprintf(date, sizeof(date), tr(STR_TOOLS_SELECTED_DATE), I18N.get(weekdays[readingstats::weekday(m.selected)]),
                selected.day, I18N.get(months[selected.month - 1]));
  const auto selectedMoon = lunarOf(m.selected);
  char moonText[128], yearName[24];
  lunar::yearName(selectedMoon.year, yearName, sizeof(yearName));
  const char* name = dayName(m, selectedMoon, lunarOf(m.selected + 1), selected.month, selected.day);
  std::snprintf(moonText, sizeof(moonText), "%d/%d%s %s%s%s", selectedMoon.day, selectedMoon.month,
                selectedMoon.leap ? " nhuận" : "", yearName, name ? " · " : "", name ? name : "");
  const auto dateLines = [&](fui::Rect r) {
    text(s, fui::makeRect(r.x, r.y, r.width, r.height / 2), date, 3);
    text(s, fui::makeRect(r.x, r.y + r.height / 2, r.width, r.height / 2), moonText, r.height >= 56 ? 0 : 3);
  };
  const int y = grid.bottom() + gap;
  if (m.picking) {
    const int third = (body.width - 2 * gap) / 3, at = body.bottom() - rotateH;
    dashboard::prose(s, fui::makeRect(body.x, y, body.width, wide ? rotateH : 64), m.title.c_str(),
                     fui::TextAlign::Center, wide ? 1 : 2);
    button(s, w, fui::makeRect(body.x, at, third, rotateH), tr(STR_TODAY), Today);
    button(s, w, fui::makeRect(body.x + third + gap, at, third, rotateH), tr(STR_DAY_TOMORROW), Tomorrow);
    button(s, w, fui::makeRect(body.right() - third, at, third, rotateH), tr(STR_DAY_NONE), NoDay);
    return;
  }
  if (wide) {
    const int side = body.width * 22 / 100;
    button(s, w, fui::makeRect(body.x, y, side, rotateH), tr(STR_TODAY), Today);
    dateLines(fui::makeRect(body.x + side + gap, y, body.width - 2 * side - 2 * gap, rotateH));
    button(s, w, fui::makeRect(body.right() - side, y, side, rotateH),
           m.sunday ? tr(STR_WEEK_SUNDAY) : tr(STR_WEEK_MONDAY), WeekStart);
    control(s, w, fui::makeRect(body.x, body.bottom() - rotateH, body.width, rotateH), tr(STR_QUICK_ROTATE), Rotate, 0,
            false, m.rotateRight ? &extra_rotate_cw_32 : &extra_rotate_ccw_32);
    return;
  }
  const int buttons = body.bottom() - rotateH;
  dateLines(fui::makeRect(body.x, y - 2, body.width, 56));
  agenda(s, m, fui::makeRect(body.x, y + 58, body.width, buttons - gap - y - 58));
  // With Google, the first day of the week is set in the sideways calendar only.
  struct Item {
    const char* label;
    fui::ActionId action;
  };
  const Item google[] = {
      {tr(STR_TODAY), Today}, {tr(STR_ADD), AddTask}, {tr(STR_CALENDAR_7_DAYS), Week}, {tr(STR_GOOGLE_SYNC), Sync}};
  const Item plain[] = {{tr(STR_TODAY), Today}, {m.sunday ? tr(STR_WEEK_SUNDAY) : tr(STR_WEEK_MONDAY), WeekStart}};
  const int count = m.google ? 4 : 2, width = (body.width - rotateH - gap * count) / count;
  for (int n = 0; n < count; ++n) {
    const Item& item = m.google ? google[n] : plain[n];
    button(s, w, fui::makeRect(body.x + n * (width + gap), buttons, width, rotateH), item.label, item.action);
  }
  rotateButton(s, m, fui::makeRect(body.right() - rotateH, buttons, rotateH, rotateH));
}
void face(toybox::Screen& s, fui::Rect box, const Model& m) {
  const int size = std::min(int(box.width), int(box.height)), cx = box.x + box.width / 2, cy = box.y + box.height / 2,
            r = size / 2;
  toybox::ring(s, cx, cy, r, 3, fui::Color::Black, fui::Color::White);
  for (int n = 0; n < 60; ++n) {
    const float a = n * 3.14159265f / 30;
    const int outer = r - 8, inner = outer - (n % 5 ? std::max(5, size / 40) : size / 18);
    s.target().line({int16_t(cx + std::sin(a) * inner), int16_t(cy - std::cos(a) * inner)},
                    {int16_t(cx + std::sin(a) * outer), int16_t(cy - std::cos(a) * outer)}, n % 5 ? 1 : 3, ink);
  }
  const int n = size / 7, inset = size / 10;
  toolsdigits::draw(s, fui::makeRect(cx - n / 2, cy - r + inset, n, n), "12");
  toolsdigits::draw(s, fui::makeRect(cx + r - inset - n, cy - n / 2, n, n), "3");
  toolsdigits::draw(s, fui::makeRect(cx - n / 2, cy + r - inset - n, n, n), "6");
  toolsdigits::draw(s, fui::makeRect(cx - r + inset, cy - n / 2, n, n), "9");
  const float angles[] = {float((m.hour % 12) * 60 + m.minute) * 3.14159265f / 360, float(m.minute) * 3.14159265f / 30};
  for (int n = 0; n < 2; ++n)
    s.target().line({int16_t(cx), int16_t(cy)},
                    {int16_t(cx + std::sin(angles[n]) * size * (n ? .40f : .25f)),
                     int16_t(cy - std::cos(angles[n]) * size * (n ? .40f : .25f))},
                    n ? 4 : 7, ink);
  toybox::disc(s, cx, cy, std::max(5, size / 40), fui::Color::Black);
}
void clock(toybox::Screen& s, const Model& m, Work& w, fui::Rect body) {
  const bool wide = body.width > body.height;
  const int footer = wide ? 58 : 62;
  const auto content = fui::makeRect(body.x, body.y, body.width, body.height - footer - 18);
  const int weekday = readingstats::weekday(readingstats::dayIndex({m.year, m.month, std::max(1, m.day)}));
  char time[16], date[64];
  std::snprintf(time, sizeof(time), "%02d:%02d", m.twelveHour ? ((m.hour + 11) % 12 + 1) : m.hour, m.minute);
  dashboard::date(date, sizeof(date), m.year, m.month, m.day);
  fui::Rect info = content;
  if (m.analog) {
    if (wide) {
      const int side = std::min(int(content.height), int(content.width) * 48 / 100);
      face(s, fui::makeRect(content.x, content.y, side, content.height), m);
      info = fui::makeRect(content.x + side + 16, content.y, content.width - side - 16, content.height);
      const int valueH = std::min(104, info.height / 2), top = info.y + (info.height - valueH - 76) / 2;
      toolsdigits::draw(s, fui::makeRect(info.x + 12, top, info.width - 24, valueH), time);
      caps(s, w, fui::makeRect(info.x, top + valueH + 8, info.width, 40), I18N.get(weekdays[weekday]), 1);
      text(s, fui::makeRect(info.x, top + valueH + 44, info.width, 32), m.validTime ? date : tr(STR_READING_CLOCK), 0);
    } else {
      const int offset = std::min(18, std::max(0, int(content.height) - int(content.width) - 110));
      const int side = std::min(int(content.width), int(content.height) - 100 - offset);
      face(s, fui::makeRect(content.x, content.y + offset, content.width, side), m);
      toolsdigits::draw(s, fui::makeRect(content.x, content.y + side + offset + 12, content.width, 50), time);
      std::snprintf(w.label, sizeof(w.label), "%s · %s", I18N.get(weekdays[weekday]),
                    m.validTime ? date : tr(STR_READING_CLOCK));
      caps(s, w, fui::makeRect(content.x, content.y + side + offset + 66, content.width, 34), w.label, 0);
    }
  } else {
    const auto dateBand = fui::makeRect(content.x, content.bottom() - (wide ? 126 : 150), content.width, 76);
    const auto weekdayBand = fui::makeRect(content.x, content.y + (wide ? 0 : 48), content.width, 76);
    const auto clockLabel = [&](fui::Rect box, const char* label) {
      fui::TextStyle style;
      style.font = 4;
      const auto ink = s.target().inkBounds(4, label, style);
      const bool fits = s.target().measureText(4, label, style).width <= box.width - 16 && ink.height <= box.height;
      text(s, box, label, fits ? 4 : 1);
    };
    clockLabel(weekdayBand, I18N.get(weekdays[weekday]));
    toolsdigits::draw(s,
                      fui::makeRect(content.x + 8, weekdayBand.bottom() + 8, content.width - 16,
                                    dateBand.y - weekdayBand.bottom() - 16),
                      time);
    clockLabel(dateBand, m.validTime ? date : tr(STR_READING_CLOCK));
  }
  if (!m.analog) {
    const auto chip = fui::makeRect(content.x + (content.width - 136) / 2, content.bottom() - 42, 136, 34);
    button(s, w, chip, m.twelveHour ? (m.hour < 12 ? tr(STR_TOOLS_12_AM) : tr(STR_TOOLS_12_PM)) : tr(STR_TOOLS_24H),
           HourFormat);
  }
  const int half = (body.width - 12) / 2, y = body.bottom() - footer;
  control(s, w, fui::makeRect(body.x, y, half, footer), m.analog ? tr(STR_CLOCK_DIGITAL) : tr(STR_CLOCK_ANALOG),
          Appearance, 0, false, m.analog ? &extra_cards_32 : &extra_clock_32);
  control(s, w, fui::makeRect(body.x + half + 12, y, half, footer), tr(STR_QUICK_ROTATE), Rotate, 0, false,
          m.rotateRight ? &extra_rotate_cw_32 : &extra_rotate_ccw_32);
}
void counter(toybox::Screen& s, const Model& m, Work& w, fui::Rect body) {
  const bool wide = body.width > body.height;
  const auto number = wide ? fui::makeRect(body.x, body.y, body.width / 2 - 8, body.height)
                           : fui::makeRect(body.x, body.y + 38, body.width, body.height * 40 / 100);
  text(s, fui::makeRect(number.x, number.y, number.width, 42), tr(STR_COUNTER_CURRENT), 0);
  const auto display = fui::makeRect(number.x, number.y + 48, number.width, number.height - 48);
  dashboard::frame(s, display, pixelui::kBorder);
  std::snprintf(w.label, sizeof(w.label), "%lld", static_cast<long long>(m.count));
  toolsdigits::counter(s, display.inset(fui::Insets{24, 20, 24, 20}), w.label, wide ? 112 : 120);
  const auto controls =
      wide ? fui::makeRect(number.right() + 16, body.y, body.right() - number.right() - 16, body.height)
           : fui::makeRect(body.x, number.bottom() + 16, body.width, body.bottom() - number.bottom() - 16);
  const int gap = 12, h = (controls.height - 2 * gap) / 3, half = (controls.width - gap) / 2;
  control(s, w, fui::makeRect(controls.x, controls.y, controls.width, h), tr(STR_TOOLS_ADD), Add, 0, true);
  const int plusY = controls.y + h / 2;
  s.target().fill(fui::makeRect(controls.x + 28, plusY - 3, 40, 6), dashboard::paper);
  s.target().fill(fui::makeRect(controls.x + 45, plusY - 20, 6, 40), dashboard::paper);
  pixelui::text(s.target(), fui::makeRect(controls.right() - 60, controls.y, 48, h), "+1", 1, fui::Color::White,
                fui::TextAlign::Right);
  control(s, w, fui::makeRect(controls.x, controls.y + h + gap, half, h), tr(STR_TOOLS_SUBTRACT), Subtract);
  control(s, w, fui::makeRect(controls.x + half + gap, controls.y + h + gap, half, h), tr(STR_UNDO), Undo, 0, false,
          &extra_dashboard_undo_32);
  control(s, w, fui::makeRect(controls.x, controls.y + 2 * (h + gap), controls.width, h), tr(STR_COUNTER_RESET), Reset,
          0, false, &extra_rotate_cw_32);
}

}  // namespace
int calendarDayAt(const fui::DeviceContext& device, const Model& m, int x, int y) {
  auto body = pixelui::geometry(device).body;
  if (m.failed) {
    body.y += 50;
    body.height -= 50;
  }
  const auto layout = calendarGrid(body, m);
  const auto grid = layout.rect;
  if (x < grid.x || x >= grid.right() || y < grid.y || y >= grid.bottom()) return 0;
  const int col = ((x - grid.x + 1) * 7 - 1) / grid.width, row = ((y - grid.y + 1) * layout.rows - 1) / grid.height;
  if (!row) return 0;
  const int day = (row - 1) * 7 + col - layout.offset + 1;
  return day >= 1 && day <= layout.days ? day : 0;
}
void build(toybox::Screen& s, const Model& m, Work& w) {
  pixelui::begin(s);
  pixelui::Header header;
  header.back = true;
  header.title = m.picking                  ? tr(STR_DAY_DUE)
                 : m.week                   ? tr(STR_CALENDAR_WEEK)
                 : m.kind == Kind::Calendar ? tr(STR_CALENDAR_APP)
                 : m.kind == Kind::Clock  ? tr(STR_CLOCK)
                                          : tr(STR_COUNTER_APP);
  pixelui::header(s, header);
  backui::publish(true, pixelui::geometry(s.device()).back);
  auto body = s.body();
  if (m.failed) {
    text(s, fui::makeRect(body.x, body.y, body.width, 46), tr(STR_TOOLS_SAVE_FAILED), 3);
    body.y += 50;
    body.height -= 50;
  }
  switch (m.kind) {
    case Kind::Calendar:
      if (m.week)
        week(s, m, w, body);
      else
        calendar(s, m, w, body);
      break;
    case Kind::Clock:
      clock(s, m, w, body);
      break;
    case Kind::Counter:
      if (m.confirm) {
        text(s, fui::makeRect(body.x, body.y, body.width, 110), tr(STR_COUNTER_CONFIRM), 0);
        button(s, w, fui::makeRect(body.x, body.y + 140, body.width, 64), tr(STR_RESET), ConfirmReset);
        button(s, w, fui::makeRect(body.x, body.y + 216, body.width, 64), tr(STR_CANCEL), CancelReset);
        break;
      }
      counter(s, m, w, body);
      break;
  }
}
}  // namespace toolsui
