#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>

// Vietnamese lunar calendar (GMT+7), after Ho Ngoc Duc's algorithm.
// Days are Julian day numbers.
namespace lunar {

struct Date {
  int day = 1, month = 1, year = 2000;
  bool leap = false;  // the repeated month ("thang nhuan")
};

inline int julianDay(int year, int month, int day) {
  const int a = (14 - month) / 12, y = year + 4800 - a, m = month + 12 * a - 3;
  return day + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
}

// Local day on which the k-th new moon after 1900-01-01 falls.
inline int newMoon(int k) {
  constexpr double rad = 3.14159265358979323846 / 180;
  const double t = k / 1236.85, t2 = t * t, t3 = t2 * t;
  double jd = 2415020.75933 + 29.53058868 * k + 0.0001178 * t2 - 0.000000155 * t3;
  jd += 0.00033 * std::sin((166.56 + 132.87 * t - 0.009173 * t2) * rad);
  const double m = (359.2242 + 29.10535608 * k - 0.0000333 * t2 - 0.00000347 * t3) * rad;
  const double p = (306.0253 + 385.81691806 * k + 0.0107306 * t2 + 0.00001236 * t3) * rad;
  const double f = (21.2964 + 390.67050646 * k - 0.0016528 * t2 - 0.00000239 * t3) * rad;
  double c = (0.1734 - 0.000393 * t) * std::sin(m) + 0.0021 * std::sin(2 * m);
  c += -0.4068 * std::sin(p) + 0.0161 * std::sin(2 * p) - 0.0004 * std::sin(3 * p);
  c += 0.0104 * std::sin(2 * f) - 0.0051 * std::sin(m + p) - 0.0074 * std::sin(m - p);
  c += 0.0004 * std::sin(2 * f + m) - 0.0004 * std::sin(2 * f - m) - 0.0006 * std::sin(2 * f + p);
  c += 0.0010 * std::sin(2 * f - p) + 0.0005 * std::sin(2 * p + m);
  const double delta = -0.000278 + 0.000265 * t + 0.000262 * t2;
  return int(std::floor(jd + c - delta + 0.5 + 7.0 / 24));
}

// Sun's ecliptic longitude at local midnight, in 30 degree sectors (0-11).
inline int sunSector(int jdn) {
  constexpr double pi = 3.14159265358979323846, rad = pi / 180;
  const double t = (jdn - 2451545.5 - 7.0 / 24) / 36525, t2 = t * t;
  const double m = (357.52910 + 35999.05030 * t - 0.0001559 * t2 - 0.00000048 * t * t2) * rad;
  double l = 280.46645 + 36000.76983 * t + 0.0003032 * t2;
  l += (1.914600 - 0.004817 * t - 0.000014 * t2) * std::sin(m);
  l += (0.019993 - 0.000101 * t) * std::sin(2 * m) + 0.000290 * std::sin(3 * m);
  l *= rad;
  l -= pi * 2 * std::floor(l / (pi * 2));
  return int(l / pi * 6);
}

// First day of the lunar month holding the winter solstice (month 11).
inline int month11(int year) {
  const int k = int((julianDay(year, 12, 31) - 2415021) / 29.530588853);
  const int start = newMoon(k);
  return sunSector(start) >= 9 ? newMoon(k - 1) : start;
}

inline int leapOffset(int a11) {
  const int k = int((a11 - 2415021.076998695) / 29.530588853 + 0.5);
  int last = 0, i = 1, arc = sunSector(newMoon(k + i));
  do {
    last = arc;
    ++i;
    arc = sunSector(newMoon(k + i));
  } while (arc != last && i < 14);
  return i - 1;
}

inline Date fromSolar(int year, int month, int day) {
  const int jdn = julianDay(year, month, day);
  // The mean month can be a day off around a new moon (2054-05-07), so step back as far as needed.
  int k = int((jdn - 2415021.076998695) / 29.530588853) + 1;
  int start = newMoon(k);
  while (start > jdn) start = newMoon(--k);
  int a11 = month11(year), b11 = a11;
  Date out;
  if (a11 >= start) {
    out.year = year;
    a11 = month11(year - 1);
  } else {
    out.year = year + 1;
    b11 = month11(year + 1);
  }
  out.day = jdn - start + 1;
  const int diff = (start - a11) / 29;
  out.month = diff + 11;
  if (b11 - a11 > 365) {
    const int leap = leapOffset(a11);
    if (diff >= leap) {
      out.month = diff + 10;
      out.leap = diff == leap;
    }
  }
  if (out.month > 12) out.month -= 12;
  if (out.month >= 11 && diff < 4) --out.year;
  return out;
}

// "Bính Ngọ"
inline void yearName(int year, char* out, size_t size) {
  static constexpr const char* can[] = {"Canh", "Tân", "Nhâm", "Quý", "Giáp", "Ất", "Bính", "Đinh", "Mậu", "Kỷ"};
  static constexpr const char* chi[] = {"Thân", "Dậu", "Tuất", "Hợi", "Tý",  "Sửu",
                                        "Dần",  "Mão", "Thìn", "Tỵ",  "Ngọ", "Mùi"};
  std::snprintf(out, size, "%s %s", can[year % 10], chi[year % 12]);
}

struct Named {
  unsigned char day, month;
  const char* name;
};

// `lastOfYear`: the day before the lunar new year, the 29th or the 30th.
inline const char* holiday(const Date& d, bool lastOfYear, int solarMonth, int solarDay) {
  static constexpr Named byMoon[] = {{1, 1, "Tết Nguyên Đán"},
                                     {2, 1, "Mùng 2 Tết"},
                                     {3, 1, "Mùng 3 Tết"},
                                     {15, 1, "Rằm tháng Giêng"},
                                     {3, 3, "Tết Hàn Thực"},
                                     {10, 3, "Giỗ Tổ Hùng Vương"},
                                     {15, 4, "Lễ Phật Đản"},
                                     {5, 5, "Tết Đoan Ngọ"},
                                     {7, 7, "Thất Tịch"},
                                     {15, 7, "Lễ Vu Lan"},
                                     {15, 8, "Tết Trung Thu"},
                                     {23, 12, "Ông Công Ông Táo"}};
  static constexpr Named bySun[] = {{1, 1, "Tết Dương lịch"},       {14, 2, "Lễ Tình nhân"},
                                    {8, 3, "Quốc tế Phụ nữ"},       {30, 4, "Giải phóng miền Nam"},
                                    {1, 5, "Quốc tế Lao động"},     {1, 6, "Quốc tế Thiếu nhi"},
                                    {2, 9, "Quốc khánh"},           {20, 10, "Phụ nữ Việt Nam"},
                                    {20, 11, "Nhà giáo Việt Nam"},  {25, 12, "Giáng sinh"}};
  if (lastOfYear) return "Giao thừa";
  if (!d.leap)
    for (const auto& n : byMoon)
      if (n.day == d.day && n.month == d.month) return n.name;
  for (const auto& n : bySun)
    if (n.day == solarDay && n.month == solarMonth) return n.name;
  return nullptr;
}

// A day the user wrote in the card's /lich-am.txt.
struct Personal {
  unsigned char day = 0, month = 0;
  bool solar = false;
  char name[48] = "";
};

// "15/3 Giỗ ông" counts by the moon, "DL 20/5 Sinh nhật mẹ" by the sun.
inline bool parsePersonal(const char* line, size_t len, Personal& out) {
  char text[96];
  if (len >= sizeof(text)) len = sizeof(text) - 1;
  std::memcpy(text, line, len);
  text[len] = 0;
  const char* p = text;
  if (!std::strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
  while (*p == ' ' || *p == '\t') ++p;
  out = {};
  if ((p[0] == 'D' || p[0] == 'd') && (p[1] == 'L' || p[1] == 'l')) {
    out.solar = true;
    p += 2;
  }
  int day = 0, month = 0, used = 0;
  if (std::sscanf(p, " %2d/%2d %n", &day, &month, &used) != 2 || !used) return false;
  if (day < 1 || day > (out.solar ? 31 : 30) || month < 1 || month > 12) return false;
  p += used;
  size_t n = std::strlen(p);
  while (n && (unsigned char)p[n - 1] <= ' ') --n;
  if (!n) return false;
  if (n >= sizeof(out.name)) {
    n = sizeof(out.name) - 1;
    while (n && ((unsigned char)p[n] & 0xC0) == 0x80) --n;  // keep whole UTF-8 characters
  }
  std::memcpy(out.name, p, n);
  out.name[n] = 0;
  out.day = day;
  out.month = month;
  return true;
}

// A day-30 anniversary falls on the 29th when the month is short.
inline bool matches(const Personal& p, const Date& d, bool lastOfMonth, int solarMonth, int solarDay) {
  if (p.solar) return p.day == solarDay && p.month == solarMonth;
  return !d.leap && p.month == d.month && (p.day == d.day || (p.day == 30 && d.day == 29 && lastOfMonth));
}

}  // namespace lunar
