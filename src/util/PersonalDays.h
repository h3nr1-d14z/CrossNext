#pragma once
#include <HalStorage.h>

#include <string>
#include <vector>

#include "LunarDate.h"

// The user's own days from /lich-am.txt on the card.
namespace personaldays {
constexpr const char* kPath = "/lich-am.txt";

inline std::vector<lunar::Personal> load() {
  constexpr size_t maxDays = 64;
  std::vector<lunar::Personal> days;
  std::string text;
  if (!Storage.exists(kPath) || !Storage.readFileToString("DAYS", kPath, 8192, text)) return days;
  lunar::Personal day;
  for (size_t at = 0; at < text.size() && days.size() < maxDays;) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    if (lunar::parsePersonal(text.data() + at, end - at, day)) days.push_back(day);
    at = end + 1;
  }
  return days;
}

// What a day is called: the user's own days first, then holidays.
inline const char* nameOf(const lunar::Personal* days, int count, const lunar::Date& d, const lunar::Date& next,
                          int month, int day) {
  for (int n = 0; n < count; ++n)
    if (lunar::matches(days[n], d, next.day == 1, month, day)) return days[n].name;
  return lunar::holiday(d, next.day == 1 && next.month == 1, month, day);
}
}  // namespace personaldays
