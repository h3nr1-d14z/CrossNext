#pragma once
// One human deduction at a time, with everything needed to show and explain
// it: the pattern that proves it, and what it places or rules out. The hint
// and the strategy guide both read these; the grader keeps using solve().
//
// Pure and freestanding like SudokuCore, so host-tests/sudoku covers it.

#include <cstdint>
#include <string>

#include "SudokuCore.h"

namespace sudoku {

// A finer name inside one Technique, where players learn them apart.
enum class Variant : uint8_t {
  Plain = 0,
  Pointing,     // LockedCandidates: a box confines the digit to one line
  Claiming,     // LockedCandidates: a line confines the digit to one box
  ColorTrap,    // SimpleColoring: a cell sees both colours
  ColorWrap,    // SimpleColoring: one colour sees itself, so it is false
};

struct Step {
  Technique technique = Technique::None;
  Variant variant = Variant::Plain;

  // The result: a placement, or eliminations, never both.
  int8_t placeCell = -1;
  uint8_t placeDigit = 0;
  struct Removal {
    uint8_t cell;
    Mask digits;
  };
  static constexpr int kMaxRemovals = 32;
  uint8_t removalCount = 0;
  Removal removals[kMaxRemovals] = {};

  // The proof, for the board to light up: each cell with the candidates that
  // matter in it, and a group (0 or 1) for chains and colouring, where the
  // two groups are the "on" and "off" sides.
  struct Mark {
    uint8_t cell;
    Mask digits;
    uint8_t group;
  };
  static constexpr int kMaxMarks = 24;
  uint8_t markCount = 0;
  Mark marks[kMaxMarks] = {};

  // Units the reasoning lives in (row 0-8, column 9-17, box 18-26), -1 unused.
  static constexpr int kMaxUnits = 4;
  int8_t units[kMaxUnits] = {-1, -1, -1, -1};

  // The digits the reasoning is about, e.g. the X-Wing's digit or a pair.
  Mask digits = 0;

  bool places() const { return placeCell >= 0; }
};

// The cheapest step from `grid`, up to and including `ceiling`, without
// changing the grid. False when none applies (or the grid is broken).
bool findStep(const Grid& grid, Technique ceiling, Step& out);

// A step of exactly this technique, or false. The ladder's rungs above
// Swordfish run through this; findStep is it, cheapest first.
bool findStepOf(const Grid& grid, Technique technique, Step& out);

// Makes the step's placement or eliminations. False when that contradicts.
bool applyStep(Grid& grid, const Step& step);

// The hardest technique there is, for "no ceiling".
Technique hardestTechnique();

// Vietnamese, for a person learning: what the pattern is, where it is on the
// board (cells as "H3C5": hàng 3, cột 5; boxes as "khối 5"), and what follows.
// Two or three short sentences.
std::string explainStep(const Step& step);

// Vietnamese name of a technique with its usual English name, for titles:
// "Cánh X (X-Wing)". Not bound by kMaxNoticeChars.
const char* techniqueTitle(Technique technique);

}  // namespace sudoku
