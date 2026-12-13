// Sudoku rules tests. Freestanding core, so this is a laptop binary.
//
//   host-tests/sudoku/run.sh
//
// The load-bearing tests are the ones that check the difficulty PROMISE, and
// they are deliberately written against a different mechanism than the one that
// makes it. SudokuCore claims a generated puzzle is unique because a technique
// solver drove it to completion; this file counts solutions with a plain
// brute-force search that knows nothing about techniques. If the two ever
// disagree, the claim was wrong and not merely untested.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "SudokuCore.h"
#include "SudokuGame.h"
#include "SudokuPrefs.h"
#include "SudokuSteps.h"
#include "SudokuStrategies.h"

namespace {

int checks = 0;
int failures = 0;

// Hard is the scarcest band at about 3% of digs, so a test that wants one
// reliably has to ask for enough tries. Each is well under a millisecond.
constexpr int kAttempts = 400;

void check(const bool ok, const char* what) {
  ++checks;
  if (ok) return;
  ++failures;
  std::printf("  FAIL %s\n", what);
}

void checkEq(const long got, const long want, const char* what) {
  ++checks;
  if (got == want) return;
  ++failures;
  std::printf("  FAIL %s: got %ld want %ld\n", what, got, want);
}

// ---------------------------------------------------------------------------
// An independent solver. No techniques, no candidate propagation beyond the
// obvious: pick the first empty cell, try every digit that fits, recurse. Slow
// and stupid on purpose, because its whole job is to disagree with the clever
// one if the clever one is wrong.
// ---------------------------------------------------------------------------

bool bruteFits(const uint8_t value[sudoku::kCells], const int cell, const int digit) {
  for (int other = 0; other < sudoku::kCells; ++other) {
    if (!sudoku::arePeers(cell, other)) continue;
    if (value[other] == digit) return false;
  }
  return true;
}

// Counts up to `limit` solutions and stops. Two is all anyone needs to know.
int countSolutions(uint8_t value[sudoku::kCells], const int limit) {
  int cell = -1;
  for (int i = 0; i < sudoku::kCells; ++i) {
    if (value[i] == 0) {
      cell = i;
      break;
    }
  }
  if (cell < 0) return 1;
  int found = 0;
  for (int digit = 1; digit <= sudoku::kSize; ++digit) {
    if (!bruteFits(value, cell, digit)) continue;
    value[cell] = static_cast<uint8_t>(digit);
    found += countSolutions(value, limit - found);
    value[cell] = 0;
    if (found >= limit) break;
  }
  return found;
}

int solutionCount(const uint8_t given[sudoku::kCells], const int limit) {
  uint8_t work[sudoku::kCells];
  std::memcpy(work, given, sizeof(work));
  return countSolutions(work, limit);
}

bool isCompleteAndLegal(const uint8_t value[sudoku::kCells]) {
  for (int unit = 0; unit < sudoku::kUnits; ++unit) {
    unsigned seen = 0;
    for (int slot = 0; slot < sudoku::kSize; ++slot) {
      const int digit = value[sudoku::unitCell(unit, slot)];
      if (digit < 1 || digit > sudoku::kSize) return false;
      const unsigned bit = 1u << digit;
      if (seen & bit) return false;
      seen |= bit;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------

void testTheUnitIndexingCoversEveryCellThreeTimes() {
  int seen[sudoku::kCells] = {};
  for (int unit = 0; unit < sudoku::kUnits; ++unit) {
    bool inThisUnit[sudoku::kCells] = {};
    for (int slot = 0; slot < sudoku::kSize; ++slot) {
      const int cell = sudoku::unitCell(unit, slot);
      check(cell >= 0 && cell < sudoku::kCells, "unitCell in range");
      check(!inThisUnit[cell], "a unit names each cell once");
      inThisUnit[cell] = true;
      ++seen[cell];
    }
  }
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    checkEq(seen[cell], 3, "every cell is in a row, a column and a box");
  }

  // Exactly twenty peers, which is what the peer table in the .cpp assumes.
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    int peers = 0;
    for (int other = 0; other < sudoku::kCells; ++other) {
      if (sudoku::arePeers(cell, other)) ++peers;
    }
    checkEq(peers, 20, "every cell has twenty peers");
  }
}

void testTheLevelAndCeilingMapsAgree() {
  // The generator grades up to Expert's ceiling; the rungs above it serve the
  // hint and the guide only, and grade as Expert without being carved for.
  const int graded = static_cast<int>(sudoku::ceilingFor(sudoku::Level::Expert));
  for (int rung = 0; rung <= graded; ++rung) {
    const auto technique = static_cast<sudoku::Technique>(rung);
    const sudoku::Level level = sudoku::levelOf(technique);
    check(static_cast<int>(sudoku::ceilingFor(level)) >= rung, "a level's ceiling covers its own techniques");
  }
  for (int rung = graded + 1; rung < sudoku::kTechniqueCount; ++rung)
    check(sudoku::levelOf(static_cast<sudoku::Technique>(rung)) == sudoku::Level::Expert,
          "a rung past the generator grades as Expert");
  // The bands must partition the ladder in order, or the floor argument in
  // carve() is not sound: a technique above a level's ceiling has to land in a
  // strictly higher level.
  for (int rung = 1; rung < sudoku::kTechniqueCount; ++rung) {
    const auto lower = static_cast<sudoku::Technique>(rung - 1);
    const auto higher = static_cast<sudoku::Technique>(rung);
    check(static_cast<int>(sudoku::levelOf(higher)) >= static_cast<int>(sudoku::levelOf(lower)),
          "levelOf is monotone in the ladder");
  }
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    checkEq(static_cast<long>(sudoku::levelOf(sudoku::ceilingFor(level))), i, "a ceiling grades back to its own level");
  }
}

void testFillCompleteAlwaysProducesALegalGrid() {
  sudoku::Workspace work;
  uint32_t rng = 0x5EED1234u;
  for (int trial = 0; trial < 500; ++trial) {
    uint8_t solution[sudoku::kCells];
    if (!sudoku::fillComplete(solution, work, rng)) {
      check(false, "fillComplete succeeded");
      continue;
    }
    check(isCompleteAndLegal(solution), "fillComplete produced a legal grid");
  }

  // And the grids differ: a generator that returned the same board every time
  // would pass every check above.
  uint8_t first[sudoku::kCells];
  uint8_t second[sudoku::kCells];
  rng = 0xABCDEF01u;
  sudoku::fillComplete(first, work, rng);
  sudoku::fillComplete(second, work, rng);
  check(std::memcmp(first, second, sizeof(first)) != 0, "two fills differ");
}

void testSolvingACompleteGridIsImmediate() {
  sudoku::Workspace work;
  uint32_t rng = 0x1234u;
  uint8_t solution[sudoku::kCells];
  sudoku::fillComplete(solution, work, rng);
  sudoku::Grid grid;
  check(sudoku::load(grid, solution), "a full legal grid loads");
  const sudoku::SolveReport report = sudoku::solve(grid, sudoku::Technique::XWing);
  check(report.solved, "a full grid is solved");
  checkEq(report.steps, 0, "a full grid needs no technique");
  check(report.hardest == sudoku::Technique::None, "a full grid needs no technique named");
}

void testABrokenPositionIsReportedAsBroken() {
  uint8_t given[sudoku::kCells] = {};
  given[0] = 5;
  given[1] = 5;  // two fives in one row and one box
  sudoku::Grid grid;
  check(!sudoku::load(grid, given), "contradictory clues fail to load");
}

// Each of these is a real position whose next forced step is exactly the named
// technique, taken from published examples of it. The assertion that matters is
// the pair: solvable AT the technique's rung, and NOT solvable one rung below.
// A test that only checked the first would pass for a puzzle that never needed
// the technique at all.
void testEachRungIsActuallyNeededBySomething() {
  sudoku::Workspace work;
  uint32_t rng = 0xC0FFEEu;

  // Rather than hand-transcribing positions (which is how a test ends up
  // agreeing with the code's own idea of a technique), generate puzzles at each
  // level and assert the ladder property directly on them.
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    const sudoku::Technique ceiling = sudoku::ceilingFor(level);
    int made = 0;
    for (int trial = 0; trial < 12; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
      ++made;

      sudoku::Grid grid;
      check(sudoku::load(grid, puzzle.given), "generated clues load");
      const sudoku::SolveReport atCeiling = sudoku::solve(grid, ceiling);
      check(atCeiling.solved, "a generated puzzle is solvable at its own ceiling");
      check(!atCeiling.broken, "a generated puzzle is not self-contradictory");

      if (level != sudoku::Level::Easy) {
        const auto below = static_cast<sudoku::Level>(i - 1);
        sudoku::Grid weaker;
        sudoku::load(weaker, puzzle.given);
        const sudoku::SolveReport report = sudoku::solve(weaker, sudoku::ceilingFor(below));
        check(!report.solved, "a puzzle is NOT solvable one band below its label");
      }
    }
    check(made > 0, "at least one puzzle generated at every level");
  }
}

void testGeneratedPuzzlesAreUniqueByAnIndependentCount() {
  sudoku::Workspace work;
  uint32_t rng = 0x0D15EA5Eu;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    for (int trial = 0; trial < 6; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
      checkEq(solutionCount(puzzle.given, 2), 1, "a generated puzzle has exactly one solution");
      check(isCompleteAndLegal(puzzle.solution), "the recorded solution is a legal grid");
      for (int cell = 0; cell < sudoku::kCells; ++cell) {
        if (puzzle.given[cell] == 0) continue;
        checkEq(puzzle.given[cell], puzzle.solution[cell], "every clue agrees with the solution");
      }
    }
  }
}

void testGeneratedPuzzlesAreSymmetricAndSanelyClued() {
  sudoku::Workspace work;
  uint32_t rng = 0x77777777u;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    for (int trial = 0; trial < 8; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
      for (int cell = 0; cell < sudoku::kCells; ++cell) {
        const int partner = sudoku::kCells - 1 - cell;
        check((puzzle.given[cell] != 0) == (puzzle.given[partner] != 0), "the clue pattern is symmetric");
      }
      check(puzzle.clues >= 17, "no puzzle claims fewer clues than a Sudoku can have");
      check(puzzle.clues <= 60, "a puzzle is actually dug");
      int counted = 0;
      for (int cell = 0; cell < sudoku::kCells; ++cell) {
        if (puzzle.given[cell] != 0) ++counted;
      }
      checkEq(counted, puzzle.clues, "the clue count matches the board");
    }
  }
}

void testTheLabelIsNeverWrong() {
  // carve() returns false rather than shipping a mislabelled puzzle. This
  // asserts the belt never has to fire: across every puzzle generated here, the
  // graded level equals the requested one.
  sudoku::Workspace work;
  uint32_t rng = 0xFACEB00Cu;
  int generated = 0;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    for (int trial = 0; trial < 10; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
      ++generated;
      check(puzzle.level == level, "the graded level is the requested level");
      check(static_cast<int>(puzzle.hardest) <= static_cast<int>(sudoku::ceilingFor(level)),
            "the hardest technique is within the band");
      if (level != sudoku::Level::Easy) {
        const auto below = static_cast<sudoku::Level>(i - 1);
        check(static_cast<int>(puzzle.hardest) > static_cast<int>(sudoku::ceilingFor(below)),
              "the hardest technique is above the band below");
      }
    }
  }
  check(generated >= 30, "enough puzzles to mean anything");
}

// The answer, by brute force. False unless there is exactly one.
bool bruteSolve(const uint8_t given[sudoku::kCells], uint8_t out[sudoku::kCells]) {
  if (solutionCount(given, 2) != 1) return false;
  std::memcpy(out, given, sizeof(uint8_t) * sudoku::kCells);
  // Fill cell by cell, keeping whichever digit still leaves a solution.
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (out[cell]) continue;
    for (int digit = 1; digit <= sudoku::kSize; ++digit) {
      if (!bruteFits(out, cell, digit)) continue;
      out[cell] = static_cast<uint8_t>(digit);
      if (solutionCount(out, 1) == 1) break;
      out[cell] = 0;
    }
    if (!out[cell]) return false;
  }
  return true;
}

// Every step findStep takes from `given`, checked against the brute-force
// answer: a placement is the true digit, a removal never takes the true digit
// and only takes what is there, and the words say what the step does. Counts
// each technique into `used`. True when the steps alone finish the grid.
bool stepsAreSound(const uint8_t given[sudoku::kCells], const uint8_t answer[sudoku::kCells], int* used) {
  sudoku::Grid grid;
  if (!sudoku::load(grid, given)) return false;
  sudoku::Step step;
  for (int guard = 0; guard < 2000; ++guard) {
    if (sudoku::isComplete(grid)) return true;
    if (!sudoku::findStep(grid, sudoku::hardestTechnique(), step)) return false;
    if (used) ++used[static_cast<int>(step.technique)];
    const std::string words = sudoku::explainStep(step);
    if (step.places()) {
      checkEq(step.placeDigit, answer[step.placeCell], "a step places the true digit");
      check(step.removalCount == 0, "a placing step removes nothing");
      check(words.find("Điền") != std::string::npos, "a placing step says what to fill");
    } else {
      check(step.removalCount > 0, "an eliminating step removes something");
      check(words.find("Xoá") != std::string::npos, "an eliminating step says what to remove");
      for (int i = 0; i < step.removalCount; ++i) {
        const auto& r = step.removals[i];
        check((r.digits & sudoku::bitFor(answer[r.cell])) == 0, "a step never removes the true digit");
        check(grid.value[r.cell] == 0 && (grid.candidate[r.cell] & r.digits) == r.digits,
              "a step removes only candidates that are there");
      }
    }
    check(step.markCount > 0, "a step marks its proof");
    if (!sudoku::applyStep(grid, step)) {
      check(false, "a step never breaks the grid");
      return false;
    }
  }
  return false;
}

// A symmetric dig that keeps a pair out while the full ladder, less the unique
// rectangle, still solves: harder than the generator's, so the new rungs fire.
bool solvesWithoutUniqueness(const uint8_t given[sudoku::kCells]) {
  sudoku::Grid grid;
  if (!sudoku::load(grid, given)) return false;
  for (int guard = 0; guard < 2000; ++guard) {
    if (sudoku::isComplete(grid)) return true;
    sudoku::Step step;
    bool found = false;
    for (int rung = 1; rung < sudoku::kTechniqueCount && !found; ++rung) {
      if (static_cast<sudoku::Technique>(rung) == sudoku::Technique::UniqueRectangle) continue;
      found = sudoku::findStepOf(grid, static_cast<sudoku::Technique>(rung), step);
    }
    if (!found || !sudoku::applyStep(grid, step)) return false;
  }
  return false;
}

void digHard(uint8_t given[sudoku::kCells], sudoku::Workspace& work, uint32_t& rng) {
  uint8_t solution[sudoku::kCells];
  while (!sudoku::fillComplete(solution, work, rng)) {
  }
  std::memcpy(given, solution, sizeof(solution));
  int leader[41];
  for (int i = 0; i <= 40; ++i) leader[i] = i;
  for (int i = 40; i > 0; --i) {
    const int j = static_cast<int>(sudoku::nextRandom(rng) % static_cast<uint32_t>(i + 1));
    const int t = leader[i];
    leader[i] = leader[j];
    leader[j] = t;
  }
  for (const int a : leader) {
    const int b = sudoku::kCells - 1 - a;
    const uint8_t ka = given[a], kb = given[b];
    given[a] = given[b] = 0;
    if (!solvesWithoutUniqueness(given)) {
      given[a] = ka;
      given[b] = kb;
    }
  }
}

void testEveryStepIsSoundAgainstTheAnswer() {
  sudoku::Workspace work;
  int used[sudoku::kTechniqueCount] = {};
  uint32_t rng = 0x5EED0042u;
  int puzzles = 0;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    for (int trial = 0; trial < 10; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, static_cast<sudoku::Level>(i), work, rng, kAttempts)) continue;
      check(stepsAreSound(puzzle.given, puzzle.solution, used), "steps finish a generated puzzle");
      ++puzzles;
    }
  }
  int hard = 0;
  for (int trial = 0; trial < 300; ++trial) {
    uint8_t given[sudoku::kCells], answer[sudoku::kCells];
    digHard(given, work, rng);
    if (!bruteSolve(given, answer)) continue;  // a rare dig that lost uniqueness
    check(stepsAreSound(given, answer, used), "steps finish a hard dig");
    ++hard;
  }
  check(puzzles >= 36 && hard >= 250, "enough puzzles to mean anything");
  std::printf("  steps over %d generated and %d hard puzzles:", puzzles, hard);
  for (int t = 1; t < sudoku::kTechniqueCount; ++t)
    if (used[t]) std::printf(" %s %d,", sudoku::techniqueName(static_cast<sudoku::Technique>(t)), used[t]);
  std::printf("\n");
}

void testFindStepIsHonestOnFinishedAndBrokenGrids() {
  sudoku::Workspace work;
  uint32_t rng = 0x00C0FFEEu;
  uint8_t solution[sudoku::kCells];
  check(sudoku::fillComplete(solution, work, rng), "a grid to finish");
  sudoku::Grid grid;
  sudoku::load(grid, solution);
  sudoku::Step step;
  check(!sudoku::findStep(grid, sudoku::hardestTechnique(), step), "no step on a finished grid");
  sudoku::clear(grid);
  grid.candidate[40] = 0;
  check(!sudoku::findStep(grid, sudoku::hardestTechnique(), step), "no step on a broken grid");
}

void testEveryStrategyShowsItsTechnique() {
  check(sudoku::strategyCount() >= 23, "the guide covers every technique and variant");
  int last = 0;
  for (int i = 0; i < sudoku::strategyCount(); ++i) {
    const sudoku::Strategy& entry = sudoku::strategyAt(i);
    char what[96];
    std::snprintf(what, sizeof(what), "strategy %d (%s)", i, sudoku::techniqueName(entry.technique));
    check(static_cast<int>(entry.technique) >= last, "the guide runs easiest first");
    last = static_cast<int>(entry.technique);
    check(entry.title && *entry.title && entry.summary && *entry.summary && entry.body && *entry.body, what);
    check(std::strlen(entry.body) <= 1200, "a lesson stays short");  // bytes: Vietnamese is 1-3 a letter
    uint8_t given[sudoku::kCells], answer[sudoku::kCells];
    bool parsed = entry.puzzle && std::strlen(entry.puzzle) == sudoku::kCells;
    for (int c = 0; parsed && c < sudoku::kCells; ++c) {
      const char ch = entry.puzzle[c];
      given[c] = static_cast<uint8_t>(ch >= '1' && ch <= '9' ? ch - '0' : 0);
    }
    check(parsed, what);
    if (!parsed) continue;
    check(bruteSolve(given, answer), "a guide puzzle has exactly one answer");
    check(stepsAreSound(given, answer, nullptr), "a guide puzzle is finished soundly by the ladder");
    sudoku::Grid before;
    sudoku::Step step;
    const bool shown = sudoku::exampleFor(entry, before, step);
    if (!shown) std::printf("  no example for %s\n", what);
    check(shown, "every guide entry has its example");
    if (!shown) continue;
    check(step.technique == entry.technique, "the example uses the entry's technique");
    check(entry.variant == sudoku::Variant::Plain || step.variant == entry.variant, "and its variant");
    check(!sudoku::explainStep(step).empty(), "the example explains itself");
    check(sudoku::strategyIndexFor(entry.technique, entry.variant) == i, "an entry is found by its technique");
  }
  for (int t = 1; t < sudoku::kTechniqueCount; ++t) {
    const auto technique = static_cast<sudoku::Technique>(t);
    check(sudoku::strategyIndexFor(technique, sudoku::Variant::Plain) >= 0, "every technique has a lesson");
    check(std::strlen(sudoku::techniqueTitle(technique)) > 0, "every technique has a title");
  }
}

void testHintsAlwaysNameTheTruth() {
  sudoku::Workspace work;
  uint32_t rng = 0xBEEF0001u;
  int hinted = 0;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    for (int trial = 0; trial < 4; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;

      // Play the puzzle out entirely by hint, which is the strongest form of
      // this test: if any hint is ever wrong or missing, the board never fills.
      uint8_t board[sudoku::kCells];
      std::memcpy(board, puzzle.given, sizeof(board));
      int placed = 0;
      for (int step = 0; step < sudoku::kCells + 1; ++step) {
        const sudoku::Hint hint = sudoku::nextHint(board, sudoku::ceilingFor(level));
        if (!hint.found) break;
        check(hint.cell >= 0 && hint.cell < sudoku::kCells, "a hint names a real cell");
        check(board[hint.cell] == 0, "a hint names an empty cell");
        checkEq(hint.digit, puzzle.solution[hint.cell], "a hint names the true digit");
        check(static_cast<int>(hint.technique) <= static_cast<int>(sudoku::ceilingFor(level)),
              "a hint cites a rule the level allows");
        board[hint.cell] = static_cast<uint8_t>(hint.digit);
        ++placed;
        ++hinted;
      }
      for (int cell = 0; cell < sudoku::kCells; ++cell) {
        checkEq(board[cell], puzzle.solution[cell], "hints alone finish the puzzle");
      }
      check(placed > 0, "a fresh puzzle has at least one hint");
    }
  }
  check(hinted > 200, "the hint path was exercised properly");
}

void testAHintOnAFinishedBoardIsHonestlyEmpty() {
  sudoku::Workspace work;
  uint32_t rng = 0x99u;
  sudoku::Puzzle puzzle;
  check(sudoku::generate(puzzle, sudoku::Level::Easy, work, rng, kAttempts), "generated one to finish");
  const sudoku::Hint hint = sudoku::nextHint(puzzle.solution, sudoku::Technique::XWing);
  check(!hint.found, "a solved board offers no hint");
}

// ---------------------------------------------------------------------------
// The game the player touches.
// ---------------------------------------------------------------------------

sudoku::Puzzle aPuzzle(const sudoku::Level level, uint32_t& rng, sudoku::Workspace& work) {
  sudoku::Puzzle puzzle;
  check(sudoku::generate(puzzle, level, work, rng, kAttempts), "generated a puzzle for the game tests");
  return puzzle;
}

// The promise is that no tap on any cell is ever a no-op, because on a panel
// with no press feedback a dead tap and a missed tap look identical. Asserted
// over every cell of a real puzzle, in both the empty and the occupied case,
// rather than on a couple of examples.
void testNoTapOnAnyCellIsEverDead() {
  sudoku::Workspace work;
  uint32_t rng = 0x11223344u;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Medium, rng, work);

  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    for (int armed = 1; armed <= sudoku::kSize; ++armed) {
      sudoku::Game game;
      sudoku::startGame(game, puzzle);
      game.armed = static_cast<uint8_t>(armed);

      // Empty (or clued) cell.
      const uint8_t beforeArmed = game.armed;
      const uint8_t beforeEntry = game.entry[cell];
      sudoku::tapCell(game, cell);
      if (sudoku::isGiven(game, cell)) {
        checkEq(game.armed, puzzle.given[cell], "tapping a clue picks its digit up");
        checkEq(game.entry[cell], 0, "tapping a clue writes nothing");
      } else {
        check(game.entry[cell] != beforeEntry, "tapping an empty cell writes the armed digit");
        checkEq(game.entry[cell], beforeArmed, "and writes the armed digit specifically");
      }

      // The same cell again, now occupied.
      if (sudoku::isGiven(game, cell)) continue;
      sudoku::tapCell(game, cell);
      checkEq(game.entry[cell], 0, "tapping your own digit again clears it");

      // Occupied by something else.
      game.entry[cell] = static_cast<uint8_t>(armed == 9 ? 1 : armed + 1);
      sudoku::tapCell(game, cell);
      checkEq(game.entry[cell], beforeArmed, "tapping a different digit overwrites it");
    }
  }
}

void testAutoNotesFillThenClearAndKeepThePlayersMarks() {
  sudoku::Workspace work;
  uint32_t rng = 0x13572468u;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Medium, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);
  int mine = -1;
  for (int cell = 0; cell < sudoku::kCells && mine < 0; ++cell)
    if (!sudoku::isGiven(game, cell)) mine = cell;
  game.note[mine] = sudoku::bitFor(puzzle.solution[mine]);
  const int filled = sudoku::autoNotes(game);
  check(filled == sudoku::emptyCount(game) - 1, "every other empty cell gets notes");
  checkEq(game.note[mine], sudoku::bitFor(puzzle.solution[mine]), "the player's own notes are left alone");
  bool exact = true, truthful = true;
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell) || cell == mine) continue;
    exact = exact && game.note[cell] == static_cast<sudoku::Mask>(sudoku::kAllDigits & ~sudoku::takenAround(game, cell));
    truthful = truthful && (game.note[cell] & sudoku::bitFor(puzzle.solution[cell])) != 0;
  }
  check(exact, "the notes are exactly what each cell can still take");
  check(truthful, "the answer is always among them");
  check(sudoku::autoNotes(game) == -sudoku::emptyCount(game), "a second press clears every note");
  checkEq(game.note[mine], 0, "including the player's");
}

void testHoldPencilsAndRubsOut() {
  sudoku::Workspace work;
  uint32_t rng = 0x55667788u;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Easy, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);

  int open = -1;
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (!sudoku::isGiven(game, cell)) {
      open = cell;
      break;
    }
  }
  check(open >= 0, "a puzzle has an empty cell");

  game.armed = 4;
  sudoku::holdCell(game, open);
  check((game.note[open] & sudoku::bitFor(4)) != 0, "a hold pencils the armed digit");
  sudoku::holdCell(game, open);
  checkEq(game.note[open], 0, "holding again rubs it out");

  // A hold on a cell you had filled clears the digit and pencils instead.
  sudoku::tapCell(game, open);
  check(game.entry[open] != 0, "the cell has a digit to displace");
  game.armed = 7;
  sudoku::holdCell(game, open);
  checkEq(game.entry[open], 0, "a hold clears the digit it replaces");
  check((game.note[open] & sudoku::bitFor(7)) != 0, "and leaves the mark");

  // A clue never changes, however it is touched.
  int clue = -1;
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell)) {
      clue = cell;
      break;
    }
  }
  check(clue >= 0, "a puzzle has a clue");
  const uint8_t was = puzzle.given[clue];
  sudoku::tapCell(game, clue);
  sudoku::holdCell(game, clue);
  checkEq(game.puzzle.given[clue], was, "a clue survives being tapped and held");
  checkEq(game.entry[clue], 0, "and nothing is written over it");
  checkEq(game.note[clue], 0, "and nothing is pencilled on it");
}

// Undo has to restore the board EXACTLY, marks included, or it is a second way
// to lose work rather than a way to recover it. Driven with a long random walk
// and compared against snapshots rather than spot-checked.
void testUndoWalksTheBoardBackExactly() {
  sudoku::Workspace work;
  uint32_t rng = 0x0BADF00Du;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Hard, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);

  constexpr int kSteps = sudoku::kUndoDepth;
  uint8_t entrySnapshot[kSteps][sudoku::kCells];
  sudoku::Mask noteSnapshot[kSteps][sudoku::kCells];

  for (int step = 0; step < kSteps; ++step) {
    std::memcpy(entrySnapshot[step], game.entry, sizeof(game.entry));
    std::memcpy(noteSnapshot[step], game.note, sizeof(game.note));
    const int cell = static_cast<int>(sudoku::nextRandom(rng) % sudoku::kCells);
    game.armed = static_cast<uint8_t>(1 + sudoku::nextRandom(rng) % sudoku::kSize);
    if (sudoku::isGiven(game, cell)) {
      // A clue changes nothing, so it pushes no undo either: re-snapshot.
      --step;
      continue;
    }
    if (sudoku::nextRandom(rng) % 2 == 0) {
      sudoku::tapCell(game, cell);
    } else {
      sudoku::holdCell(game, cell);
    }
  }

  for (int step = kSteps - 1; step >= 0; --step) {
    check(sudoku::undoOnce(game), "undo has something to give back");
    checkEq(std::memcmp(game.entry, entrySnapshot[step], sizeof(game.entry)), 0, "undo restores every digit");
    checkEq(std::memcmp(game.note, noteSnapshot[step], sizeof(game.note)), 0, "undo restores every mark");
  }
  check(!sudoku::undoOnce(game), "an exhausted undo says so");
}

void testVisibleNotesHideWhatAPeerHasTaken() {
  sudoku::Workspace work;
  uint32_t rng = 0x2A2A2A2Au;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Medium, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);

  // Pencil every digit into every empty cell, which is the worst case.
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (!sudoku::isGiven(game, cell)) game.note[cell] = sudoku::kAllDigits;
  }
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    const sudoku::Mask shown = sudoku::visibleNotes(game, cell);
    if (sudoku::valueAt(game, cell) != 0) {
      checkEq(shown, 0, "a filled cell shows no marks");
      continue;
    }
    for (int digit = 1; digit <= sudoku::kSize; ++digit) {
      if (!(shown & sudoku::bitFor(digit))) continue;
      for (int other = 0; other < sudoku::kCells; ++other) {
        if (!sudoku::arePeers(cell, other)) continue;
        check(sudoku::valueAt(game, other) != digit, "a shown mark is not already taken by a peer");
      }
    }
  }

  // And the stored marks were never touched, which is what keeps undo one cell
  // wide. A version that struck peers' notes on placement would fail here.
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell)) continue;
    checkEq(game.note[cell], sudoku::kAllDigits, "the pencil marks are exactly as pencilled");
  }
}

void testClashesAreFoundAndSolvingIsRecognised() {
  sudoku::Workspace work;
  uint32_t rng = 0x9E3779B9u;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Easy, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);

  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    check(!sudoku::isClashing(game, cell), "a fresh puzzle has no clash");
  }
  checkEq(sudoku::emptyCount(game), sudoku::kCells - puzzle.clues, "the empty count matches the clue count");
  check(!sudoku::isSolved(game), "a fresh puzzle is not solved");

  // Fill it correctly and it should settle, with the digit counts landing at
  // nine apiece.
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell)) continue;
    game.armed = puzzle.solution[cell];
    sudoku::tapCell(game, cell);
  }
  check(sudoku::isSolved(game), "filling in the answer solves it");
  checkEq(game.solvedFlag, 1, "and the game says so");
  checkEq(sudoku::emptyCount(game), 0, "with nothing left empty");
  for (int digit = 1; digit <= sudoku::kSize; ++digit) {
    checkEq(sudoku::placedCount(game, digit), 9, "every digit is placed nine times");
  }
  checkEq(sudoku::firstWrong(game), sudoku::kNoCell, "and nothing is wrong");

  // Now break it: two of a digit in one row must both read as clashing.
  int a = -1;
  int b = -1;
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell)) continue;
    for (int other = cell + 1; other < sudoku::kCells; ++other) {
      if (sudoku::isGiven(game, other) || !sudoku::arePeers(cell, other)) continue;
      a = cell;
      b = other;
      break;
    }
    if (a >= 0) break;
  }
  check(a >= 0 && b >= 0, "found two of the player's own cells that are peers");
  game.armed = game.entry[a];
  sudoku::tapCell(game, b);
  check(sudoku::isClashing(game, a), "the first of a clashing pair is marked");
  check(sudoku::isClashing(game, b), "and so is the second");
  check(!sudoku::isSolved(game), "a clashing board is not solved");
  check(sudoku::firstWrong(game) != sudoku::kNoCell, "and a wrong digit is findable");
}

void testTheRecordOnlyTimesUnhintedSolves() {
  sudoku::Record record;
  checkEq(sudoku::totalSolved(record), 0, "a fresh record is empty");

  sudoku::recordSolve(record, sudoku::Level::Hard, 600000, 0);
  checkEq(record.solved[static_cast<int>(sudoku::Level::Hard)], 1, "a solve is counted");
  checkEq(static_cast<long>(record.bestMs[static_cast<int>(sudoku::Level::Hard)]), 600000, "and timed");

  sudoku::recordSolve(record, sudoku::Level::Hard, 300000, 2);
  checkEq(record.solved[static_cast<int>(sudoku::Level::Hard)], 2, "a hinted solve is still counted");
  checkEq(static_cast<long>(record.bestMs[static_cast<int>(sudoku::Level::Hard)]), 600000,
          "but a hinted run cannot set a best time");
  checkEq(record.hintsTaken, 2, "hints are tallied");

  sudoku::recordSolve(record, sudoku::Level::Hard, 300000, 0);
  checkEq(static_cast<long>(record.bestMs[static_cast<int>(sudoku::Level::Hard)]), 300000,
          "an unhinted run does set one");
  checkEq(sudoku::totalSolved(record), 3, "the total counts every level");
}

// ---------------------------------------------------------------------------
// The front door under a saved grid.
//
// A data-loss bug shipped here, and its shape is why these are driven rather
// than sampled. DIFFICULTY set a one-way latch that only entering the app or
// starting a game cleared, and the row steps (level + 1) % 4 -- so FOUR taps
// put the menu back on the saved puzzle's own level with the latch still set.
// The grid was still drawn, cell for cell, and the door under it had quietly
// become the one that overwrites it. No confirmation, no timing window: anyone
// curious enough to look at what the levels were lost their puzzle.
//
// Every case below runs from every starting level, because the bug was
// invisible from the one place anybody looks -- the level you started on.
// ---------------------------------------------------------------------------

// The menu row's own step. Kept identical to SudokuActivity's on purpose: a
// test that walked the levels some other way would not be walking the taps.
sudoku::Level nextMenuLevel(const sudoku::Level level) {
  return static_cast<sudoku::Level>((static_cast<int>(level) + 1) % sudoku::kLevelCount);
}

sudoku::Game gameCarvedAt(const sudoku::Level level) {
  sudoku::Game game;
  game.puzzle.level = level;
  return game;
}

void testCyclingTheLevelRowBackReadsAsResumeAgain() {
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto saved = static_cast<sudoku::Level>(i);
    const sudoku::Game game = gameCarvedAt(saved);
    check(sudoku::canResume(game, true, saved), "the menu opens resumable on the saved puzzle's level");

    sudoku::Level menu = saved;
    for (int tap = 1; tap < sudoku::kLevelCount; ++tap) {
      menu = nextMenuLevel(menu);
      check(!sudoku::canResume(game, true, menu), "another level offers a new puzzle");
      check(sudoku::menuOffer(game, true, menu) == sudoku::MenuOffer::OtherLevel,
            "and the caption says it is starting fresh");
    }

    menu = nextMenuLevel(menu);
    checkEq(static_cast<int>(menu), static_cast<int>(saved), "four taps return the row to where it started");
    check(sudoku::canResume(game, true, menu), "and the door is RESUME again, not NEW PUZZLE");
    check(sudoku::menuOffer(game, true, menu) == sudoku::MenuOffer::Resume, "with nothing to start fresh from");
  }
}

void testTheDoorIsHonestWithNoSaveAndWithAFinishedOne() {
  // The empty card, and the reason `hasGame` cannot be dropped from the
  // predicate: an unset Puzzle grades as Easy and so does an unset menu, so the
  // two levels MATCH here. Only `hasGame` stands between a fresh card and
  // RESUME over nothing at all.
  const sudoku::Game none;
  checkEq(static_cast<int>(none.puzzle.level), static_cast<int>(sudoku::Level::Easy),
          "an unset puzzle default-grades as Easy");
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto menu = static_cast<sudoku::Level>(i);
    check(!sudoku::canResume(none, false, menu), "nothing saved is never resumable");
    check(sudoku::menuOffer(none, false, menu) == sudoku::MenuOffer::Fresh,
          "and reads NOT STARTED rather than as a level switch");
  }

  // A finished grid stays on the panel wearing SOLVED; the menu's door is the
  // one that replaces it. Resuming it would open a board with no move in it.
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto saved = static_cast<sudoku::Level>(i);
    sudoku::Game solved = gameCarvedAt(saved);
    solved.solvedFlag = 1;
    check(!sudoku::canResume(solved, true, saved), "a solved puzzle is not resumed");
    check(sudoku::menuOffer(solved, true, saved) == sudoku::MenuOffer::Solved,
          "and reads as solved rather than as a level change");
    check(sudoku::menuOffer(solved, true, nextMenuLevel(saved)) == sudoku::MenuOffer::OtherLevel,
          "picking another level after a solve does");
  }
}

// The offer is what the button and the caption are BOTH written from, so this
// walks every (hasGame, solvedFlag, menu level) combination there is and pins
// that exactly one of them opens the saved grid. A cold reviewer found the gap
// this closes: while the door and the label were two separate predicates asked
// separately, buildMenu could be handed the wrong argument for one of them and
// every test still passed -- the label saying RESUME over a door that carved.
void testExactlyOneOfferOpensTheSavedGrid() {
  for (int saved = 0; saved < sudoku::kLevelCount; ++saved) {
    for (int solvedFlag = 0; solvedFlag <= 1; ++solvedFlag) {
      sudoku::Game game = gameCarvedAt(static_cast<sudoku::Level>(saved));
      game.solvedFlag = static_cast<uint8_t>(solvedFlag);
      for (int menu = 0; menu < sudoku::kLevelCount; ++menu) {
        const auto level = static_cast<sudoku::Level>(menu);

        // With no save the offer is Fresh whatever else is true, which is the
        // only thing standing between an empty card and RESUME over nothing:
        // an unset Puzzle grades as Easy and so does an unset menu, so the
        // LEVELS match there and cannot be what rules it out.
        check(sudoku::menuOffer(game, false, level) == sudoku::MenuOffer::Fresh,
              "no save offers a fresh puzzle at every level");

        const sudoku::MenuOffer offer = sudoku::menuOffer(game, true, level);
        const bool sameLevel = menu == saved;
        const sudoku::MenuOffer want = !sameLevel        ? sudoku::MenuOffer::OtherLevel
                                       : solvedFlag != 0 ? sudoku::MenuOffer::Solved
                                                         : sudoku::MenuOffer::Resume;
        check(offer == want, "the offer names the one situation the save is actually in");
        checkEq(sudoku::canResume(game, true, level) ? 1 : 0, offer == sudoku::MenuOffer::Resume ? 1 : 0,
                "RESUME is the offer that opens the grid, and the only one");
      }
    }
  }
}

void testAPuzzleJustCarvedIsImmediatelyResumable() {
  // The predicate reads `puzzle.level`, which the generator writes by GRADING
  // rather than by copying the request. If those two ever came apart, the front
  // door would offer NEW PUZZLE the instant a board was made -- over the board
  // it had just made.
  sudoku::Workspace work;
  uint32_t rng = 0x51D0C0DEu;
  int made = 0;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    sudoku::Puzzle puzzle;
    if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
    ++made;
    sudoku::Game game;
    sudoku::startGame(game, puzzle);
    check(sudoku::canResume(game, true, level), "a puzzle just carved resumes at the level it was asked for");
    check(sudoku::menuOffer(game, true, level) == sudoku::MenuOffer::Resume, "and is not a level change");
  }
  checkEq(made, sudoku::kLevelCount, "one puzzle carved at every level");
}

// Every string that can land in the board's status capsule, against the width
// that capsule actually has.
//
// This is pinned as a character count rather than measured, and that is honest
// about its limits: the real constraint is 244px in the display cut, and the
// number 11 came off a render where 14 characters truncated. What makes it
// worth having is the FAILURE MODE it guards. The capsule ellipsizes with
// U+2026, the Toybox face is subset to ASCII, and a glyph the font does not
// have draws as NOTHING -- so an over-long notice loses a letter and gains no
// mark at all. "LAST FREE CELL" shipped for one render as "LAST FREE CEL" and
// looked like a typo rather than a layout bug.
void testEveryNoticeFitsTheCapsule() {
  for (int rung = 0; rung < sudoku::kTechniqueCount; ++rung) {
    const char* name = sudoku::techniqueName(static_cast<sudoku::Technique>(rung));
    check(static_cast<int>(std::strlen(name)) <= sudoku::kMaxNoticeChars, "a technique name fits the capsule");
    check(name[0] != '\0', "a technique name is not empty");
  }
  // The activity's own notices, which share the capsule.
  const char* const kNotices[] = {"MAKING ONE", "SOLVED", "WRONG DIGIT", "NOTHING YET"};
  for (const char* notice : kNotices) {
    check(static_cast<int>(std::strlen(notice)) <= sudoku::kMaxNoticeChars, "an activity notice fits the capsule");
  }
  // And the level names, which ride in the header band beside the title.
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    check(static_cast<int>(std::strlen(sudoku::levelName(static_cast<sudoku::Level>(i)))) <= 6,
          "a level name is short");
  }
}

void reportGenerationCost() {
  // Not an assertion: a measurement, printed so the number that decides whether
  // generation can block the render path is written down rather than guessed.
  sudoku::Workspace work;
  for (int i = 0; i < sudoku::kLevelCount; ++i) {
    const auto level = static_cast<sudoku::Level>(i);
    uint32_t rng = 0x13571357u + static_cast<uint32_t>(i);
    const auto started = std::chrono::steady_clock::now();
    int made = 0;
    long clueTotal = 0;
    const int wanted = 40;
    for (int trial = 0; trial < wanted; ++trial) {
      sudoku::Puzzle puzzle;
      if (!sudoku::generate(puzzle, level, work, rng, kAttempts)) continue;
      ++made;
      clueTotal += puzzle.clues;
    }
    const auto elapsed = std::chrono::steady_clock::now() - started;
    const double ms = std::chrono::duration<double, std::milli>(elapsed).count();
    std::printf("  %-7s %2d/%d puzzles, %6.1f ms each, %.1f clues average\n", sudoku::levelName(level), made, wanted,
                made > 0 ? ms / made : 0.0, made > 0 ? static_cast<double>(clueTotal) / made : 0.0);
    check(made == wanted, "every requested puzzle was generated within its attempt budget");
  }
}

}  // namespace

void testPrefsReadEveryVersion() {
  const uint8_t v1[] = {1, 0};
  sudoku::Prefs p = sudoku::decodePrefs(v1, sizeof(v1));
  check(!p.showMatches && p.numberFirst && p.explainHints && p.showTimer, "version 1 keeps the defaults for the rest");
  const uint8_t v2[] = {2, 1, 0};
  check(sudoku::decodePrefs(v2, sizeof(v2)).numberFirst, "version 2's cell first is not trusted");
  const uint8_t v3[] = {3, 1, 0};
  check(!sudoku::decodePrefs(v3, sizeof(v3)).numberFirst, "version 3's cell first is kept");
  sudoku::Prefs mine;
  mine.showMatches = false;
  mine.explainHints = false;
  mine.markMistakes = true;
  mine.shadeUnits = false;
  mine.showTimer = false;
  uint8_t bytes[sudoku::kPrefsBytes];
  sudoku::encodePrefs(mine, bytes);
  const sudoku::Prefs back = sudoku::decodePrefs(bytes, sizeof(bytes));
  check(!back.showMatches && back.numberFirst && !back.explainHints && back.markMistakes && !back.shadeUnits &&
            !back.showTimer,
        "version 4 reads back what it wrote");
  const uint8_t future[] = {9, 1, 1, 1, 1, 1, 1};
  check(sudoku::decodePrefs(future, sizeof(future)).showTimer && !sudoku::decodePrefs(future, sizeof(future)).markMistakes,
        "a newer file is not misread");
  check(sudoku::decodePrefs(v1, 1).showMatches, "a cut file gives the defaults");
}

void testTheHintGridTrustsOnlyRightNotes() {
  sudoku::Workspace work;
  uint32_t rng = 0x2468ACE1u;
  const sudoku::Puzzle puzzle = aPuzzle(sudoku::Level::Hard, rng, work);
  sudoku::Game game;
  sudoku::startGame(game, puzzle);
  int a = -1, b = -1;
  for (int cell = 0; cell < sudoku::kCells; ++cell) {
    if (sudoku::isGiven(game, cell)) continue;
    if (a < 0)
      a = cell;
    else if (b < 0)
      b = cell;
  }
  sudoku::Grid grid;
  check(sudoku::hintGrid(game, grid) == sudoku::kNoCell, "no notes: nothing lost");
  const sudoku::Mask all = grid.candidate[a];
  // A note set holding the answer narrows the candidates to it.
  game.note[a] = static_cast<sudoku::Mask>(sudoku::bitFor(puzzle.solution[a]) | sudoku::bitFor(puzzle.solution[a] % 9 + 1));
  check(sudoku::hintGrid(game, grid) == sudoku::kNoCell, "notes with the answer are trusted");
  checkEq(grid.candidate[a], static_cast<sudoku::Mask>(all & game.note[a]), "the notes narrow the candidates");
  // Every step from those candidates is still true.
  sudoku::Step step;
  check(sudoku::findStep(grid, sudoku::hardestTechnique(), step), "a step is found from the player's notes");
  if (step.places()) check(puzzle.solution[step.placeCell] == step.placeDigit, "the step places the answer");
  for (int n = 0; n < step.removalCount; ++n)
    check(!(step.removals[n].digits & sudoku::bitFor(puzzle.solution[step.removals[n].cell])),
          "the step never removes the answer");
  // Notes without the answer are reported, not reasoned from.
  game.note[b] = static_cast<sudoku::Mask>(sudoku::kAllDigits & ~sudoku::bitFor(puzzle.solution[b]));
  checkEq(sudoku::hintGrid(game, grid), b, "notes that lost the answer are named");
  // A wrong number is left out of the position, so it cannot mislead.
  game.note[b] = 0;
  game.entry[a] = static_cast<uint8_t>(puzzle.solution[a] % 9 + 1);
  game.note[a] = 0;
  sudoku::hintGrid(game, grid);
  checkEq(grid.value[a], 0, "a wrong number is not taken as known");
  // Removing notes: written first where there were none, one undo each.
  game.entry[a] = 0;
  const uint8_t undoBefore = game.undoCount;
  const sudoku::Mask candidates = grid.candidate[b];
  const sudoku::Mask drop = static_cast<sudoku::Mask>(candidates & ~sudoku::bitFor(puzzle.solution[b]) & (candidates - 1) & candidates);
  check(sudoku::removeNotes(game, b, drop ? drop : sudoku::bitFor(1), candidates) == 1 || drop == 0,
        "removing from a cell with no notes writes them");
  if (drop) {
    checkEq(game.note[b], static_cast<sudoku::Mask>(candidates & ~drop), "what was removed is gone, the rest written");
    checkEq(int(game.undoCount), int(undoBefore) + 1, "one undo step for the cell");
    check(sudoku::removeNotes(game, b, drop, candidates) == 0, "removing again changes nothing");
  }
}

int main() {
  std::printf("Sudoku rules\n");
  testTheUnitIndexingCoversEveryCellThreeTimes();
  testPrefsReadEveryVersion();
  testTheHintGridTrustsOnlyRightNotes();
  testTheLevelAndCeilingMapsAgree();
  testFillCompleteAlwaysProducesALegalGrid();
  testSolvingACompleteGridIsImmediate();
  testABrokenPositionIsReportedAsBroken();
  testEachRungIsActuallyNeededBySomething();
  testGeneratedPuzzlesAreUniqueByAnIndependentCount();
  testGeneratedPuzzlesAreSymmetricAndSanelyClued();
  testTheLabelIsNeverWrong();
  testHintsAlwaysNameTheTruth();
  testAHintOnAFinishedBoardIsHonestlyEmpty();
  testEveryNoticeFitsTheCapsule();
  std::printf("Sudoku steps\n");
  testFindStepIsHonestOnFinishedAndBrokenGrids();
  testEveryStepIsSoundAgainstTheAnswer();
  testEveryStrategyShowsItsTechnique();
  std::printf("Sudoku game\n");
  testNoTapOnAnyCellIsEverDead();
  testHoldPencilsAndRubsOut();
  testAutoNotesFillThenClearAndKeepThePlayersMarks();
  testUndoWalksTheBoardBackExactly();
  testVisibleNotesHideWhatAPeerHasTaken();
  testClashesAreFoundAndSolvingIsRecognised();
  testTheRecordOnlyTimesUnhintedSolves();
  testCyclingTheLevelRowBackReadsAsResumeAgain();
  testTheDoorIsHonestWithNoSaveAndWithAFinishedOne();
  testExactlyOneOfferOpensTheSavedGrid();
  testAPuzzleJustCarvedIsImmediatelyResumable();
  std::printf("Generation cost\n");
  reportGenerationCost();

  std::printf("%d checks, %d failed\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
