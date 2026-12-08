#pragma once
#include <string>
#include <vector>

#include "../../util/LunarDate.h"
#include "../ui/ToyboxScreen.h"

namespace toolsui {
enum class Kind : uint8_t { Calendar, Clock, Counter };
enum : freeink::ui::ActionId {
  Previous = 1,
  Next,
  Today,
  WeekStart,
  Appearance,
  Rotate,
  Add,
  Subtract,
  Undo,
  Reset,
  ConfirmReset,
  CancelReset,
  SetClock,
  SelectDay,
  HourFormat,
  Sync,
  MoreAgenda,
  AddTask,
  Week,
  Month,
  Tomorrow,
  NoDay
};
struct AgendaItem {
  std::string text;
  bool task = false;
  bool heading = false;
};
struct Model {
  Kind kind = Kind::Calendar;
  int year = 2026, month = 1, day = 1, today = 0, hour = 0, minute = 0;
  int selected = 0;
  int64_t count = 0;
  bool twelveHour = false;
  bool rotateRight = false;
  bool sunday = false, analog = false, validTime = false, confirm = false, failed = false;
  const lunar::Personal* personal = nullptr;  // from the card, see ToolsActivity::loadPersonalDays
  int personalCount = 0;
  bool google = false;
  uint32_t busy = 0;               // days of the shown month with something on, bit 0 for the 1st
  std::vector<AgendaItem> agenda;  // of the selected day
  bool week = false;               // the next seven days instead, also in `agenda`
  int agendaPage = 0;
  std::string message;  // how the last sync went
  bool picking = false;  // a due day, for the task `title`
  std::string title;
};
struct Work {
  freeink::ui::ButtonProps button;
  char label[128]{};
};
int calendarDayAt(const freeink::ui::DeviceContext&, const Model&, int x, int y);
void build(toybox::Screen&, const Model&, Work&);
}  // namespace toolsui
