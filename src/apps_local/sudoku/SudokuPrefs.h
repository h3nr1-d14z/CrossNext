#pragma once
// The player's Sudoku settings and their file. Freestanding, so the host tests
// can read every version of the file there has been.

#include <cstddef>
#include <cstdint>

namespace sudoku {

struct Prefs {
  bool showMatches = true;   // the chosen number lit up, its notes too
  bool numberFirst = true;   // a number, then every cell it goes in
  bool explainHints = true;  // Hint names the technique and shows why
  bool markMistakes = false; // a number that disagrees with the answer is struck out at once
  bool shadeUnits = true;    // the selected cell's row, column and box are shaded
  bool showTimer = true;     // the clock in the header
};

constexpr int kPrefsVersion = 4;
constexpr size_t kPrefsBytes = 7;

inline void encodePrefs(const Prefs& p, uint8_t out[kPrefsBytes]) {
  const uint8_t bytes[kPrefsBytes] = {uint8_t(kPrefsVersion), p.showMatches, p.numberFirst, p.explainHints,
                                      p.markMistakes, p.shadeUnits, p.showTimer};
  for (size_t n = 0; n < kPrefsBytes; ++n) out[n] = bytes[n];
}

// Versions 1 to 3 held the first one or two choices; the rest keep defaults.
// Version 2 saved both choices on any change, so its "cell first" was rarely
// chosen: number first is read only from version 3 on.
inline Prefs decodePrefs(const uint8_t* bytes, const size_t read) {
  Prefs p;
  if (read < 2 || bytes[0] < 1 || bytes[0] > kPrefsVersion) return p;
  p.showMatches = bytes[1] != 0;
  if (bytes[0] >= 3 && read >= 3) p.numberFirst = bytes[2] != 0;
  if (bytes[0] >= 4 && read >= kPrefsBytes) {
    p.explainHints = bytes[3] != 0;
    p.markMistakes = bytes[4] != 0;
    p.shadeUnits = bytes[5] != 0;
    p.showTimer = bytes[6] != 0;
  }
  return p;
}

}  // namespace sudoku
