#pragma once

#include <cctype>
#include <cstdint>
#include <string_view>

// Whether `next` is the volume right after `current` in the same series, judged
// by filename: equal up to a number, and that number one higher. "Saga 009 Ch 40"
// is followed by "Saga 010 Ch 44", not by "Saga 011" (010 is missing) or by
// another series that merely sorts next in the folder.
namespace nextvolume {

inline bool digit(std::string_view text, size_t at) {
  return at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]));
}

// Reads the digit run at `at`, leaving `at` after it. False past nine digits.
inline bool number(std::string_view text, size_t& at, uint32_t& value) {
  const size_t start = at;
  value = 0;
  for (; digit(text, at); ++at) {
    if (at - start >= 9) return false;
    value = value * 10 + static_cast<uint32_t>(text[at] - '0');
  }
  return true;
}

inline bool follows(std::string_view current, std::string_view next) {
  size_t a = 0, b = 0;
  while (a < current.size() && b < next.size()) {
    if (digit(current, a) && digit(next, b)) {
      uint32_t from = 0, to = 0;
      if (!number(current, a, from) || !number(next, b, to)) return false;
      if (from != to) return to == from + 1;
    } else if (std::tolower(static_cast<unsigned char>(current[a])) ==
               std::tolower(static_cast<unsigned char>(next[b]))) {
      ++a;
      ++b;
    } else {
      return false;
    }
  }
  return false;
}

}  // namespace nextvolume
