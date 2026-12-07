#include "../../src/util/LunarDate.h"

#include <cstdlib>
#include <string>

static int checks = 0, failed = 0;
static void check(bool ok, const std::string& what) {
  ++checks;
  if (!ok) {
    ++failed;
    std::fprintf(stderr, "FAIL: %s\n", what.c_str());
  }
}
static void is(int y, int m, int d, int ld, int lm, int ly, bool leap = false) {
  const auto r = lunar::fromSolar(y, m, d);
  check(r.day == ld && r.month == lm && r.year == ly && r.leap == leap,
        std::to_string(y) + "-" + std::to_string(m) + "-" + std::to_string(d) + " gave " + std::to_string(r.day) + "/" +
            std::to_string(r.month) + "/" + std::to_string(r.year) + (r.leap ? " leap" : ""));
}
int main() {
  // Published Vietnamese new year days; 2007 and 2030 are a day before China's.
  const int tet[][3] = {{2000, 2, 5},  {2007, 2, 17}, {2019, 2, 5},  {2020, 1, 25}, {2021, 2, 12}, {2022, 2, 1},
                        {2023, 1, 22}, {2024, 2, 10}, {2025, 1, 29}, {2026, 2, 17}, {2027, 2, 6},  {2028, 1, 26},
                        {2029, 2, 13}, {2030, 2, 2},  {2031, 1, 23}, {2032, 2, 11}, {2033, 1, 31}, {2034, 2, 19}};
  for (const auto& t : tet) is(t[0], t[1], t[2], 1, 1, t[0]);
  is(2025, 7, 25, 1, 6, 2025, true);
  is(2023, 3, 22, 1, 2, 2023, true);
  is(2020, 5, 23, 1, 4, 2020, true);
  is(2026, 9, 25, 15, 8, 2026);  // mid-autumn
  is(2026, 4, 26, 10, 3, 2026);  // Hung Kings
  // Every day follows the one before it, over the calendar app's whole range.
  static const int dim[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  lunar::Date prev = lunar::fromSolar(2019, 12, 31);
  bool ok = true;
  for (int y = 2020; y < 2200 && ok; ++y)
    for (int m = 1; m <= 12; ++m)
      for (int d = 1; d <= dim[m - 1] + (m == 2 && (y % 4 == 0 && (y % 100 || y % 400 == 0))); ++d) {
        const auto r = lunar::fromSolar(y, m, d);
        const bool next = r.day == prev.day + 1 && r.month == prev.month && r.year == prev.year && r.leap == prev.leap;
        const bool turn = r.day == 1 && prev.day >= 29 &&
                          ((r.leap && !prev.leap && r.month == prev.month && r.year == prev.year) ||
                           (!r.leap && r.month == prev.month % 12 + 1 && r.year == prev.year + (prev.month == 12)));
        if (!(next || turn) || r.day > 30) {
          ok = false;
          is(y, m, d, prev.day + 1, prev.month, prev.year, prev.leap);
        }
        prev = r;
      }
  check(ok, "continuous 2020-2199");
  char name[32];
  lunar::yearName(2026, name, sizeof(name));
  check(std::string(name) == "Bính Ngọ", name);
  lunar::yearName(2025, name, sizeof(name));
  check(std::string(name) == "Ất Tỵ", name);
  lunar::Personal p;
  const auto parse = [&](const std::string& s) { return lunar::parsePersonal(s.data(), s.size(), p); };
  check(parse("15/3 Giỗ ông nội\r") && p.day == 15 && p.month == 3 && !p.solar && std::string(p.name) == "Giỗ ông nội",
        "lunar line");
  check(parse("DL 20/5 Sinh nhật mẹ") && p.solar && p.day == 20, "solar line");
  check(!parse("# 15/3 x") && !parse("") && !parse("31/3 x") && !parse("5/13 x") && !parse("5/3"), "rejected lines");
  check(parse("30/5 Giỗ bà") && lunar::matches(p, {29, 5, 2026, false}, true, 1, 1) &&
            !lunar::matches(p, {29, 5, 2026, false}, false, 1, 1) && !lunar::matches(p, {30, 5, 2026, true}, true, 1, 1),
        "day 30 rule");
  std::printf("lunar: %d checks, %d failed\n", checks, failed);
  return failed != 0;
}
