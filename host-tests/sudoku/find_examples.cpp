// Finds a puzzle for each strategy-guide entry: one whose cheapest-first solve
// (findStep, as exampleFor runs it) reaches that technique and variant. Not a
// test; run by hand when the ladder changes, and paste what it prints into
// SudokuStrategies.cpp:
//
//   SRC=src/apps_local/sudoku
//   c++ -std=c++17 -O2 -I$SRC host-tests/sudoku/find_examples.cpp $SRC/SudokuCore.cpp \
//     $SRC/SudokuSteps.cpp $SRC/SudokuStrategies.cpp -o /tmp/find_examples && /tmp/find_examples 20000 1
//
// Arguments: how many grids to dig, and a seed.
//
// The dig keeps a pair of clues out only while the full ladder WITHOUT the
// unique rectangle still solves the rest. A unique rectangle is only sound on
// a puzzle with one answer, and digging is exactly how a puzzle loses that.
// Every puzzle printed is also checked unique by brute force.

#include <cstdio>
#include <cstdlib>

#include "SudokuSteps.h"

using namespace sudoku;

namespace {

bool fitsAt(const uint8_t* v, const int cell, const int digit) {
  for (int other = 0; other < kCells; ++other)
    if (arePeers(cell, other) && v[other] == digit) return false;
  return true;
}

int countSolutions(uint8_t* v, const int limit) {
  int cell = -1;
  for (int i = 0; i < kCells; ++i)
    if (!v[i]) {
      cell = i;
      break;
    }
  if (cell < 0) return 1;
  int found = 0;
  for (int digit = 1; digit <= kSize && found < limit; ++digit) {
    if (!fitsAt(v, cell, digit)) continue;
    v[cell] = static_cast<uint8_t>(digit);
    found += countSolutions(v, limit - found);
    v[cell] = 0;
  }
  return found;
}

bool solvesWithoutUniqueness(const uint8_t* given) {
  Grid grid;
  if (!load(grid, given)) return false;
  for (int guard = 0; guard < 4096; ++guard) {
    if (isComplete(grid)) return true;
    Step step;
    bool found = false;
    for (int rung = 1; rung < kTechniqueCount && !found; ++rung) {
      if (static_cast<Technique>(rung) == Technique::UniqueRectangle) continue;
      found = findStepOf(grid, static_cast<Technique>(rung), step);
    }
    if (!found || !applyStep(grid, step)) return false;
  }
  return false;
}

constexpr int kTargets = kTechniqueCount * 5;
int key(const Technique t, const Variant v) { return static_cast<int>(t) * 5 + static_cast<int>(v); }

}  // namespace

int main(int argc, char** argv) {
  const int grids = argc > 1 ? std::atoi(argv[1]) : 2000;
  uint32_t rng = argc > 2 ? static_cast<uint32_t>(std::atoi(argv[2])) : 1u;
  Workspace work;
  bool have[kTargets] = {};
  char puzzle[kTargets][kCells + 1] = {};
  int clues[kTargets] = {};
  for (int n = 0; n < grids; ++n) {
    uint8_t solution[kCells], given[kCells];
    if (!fillComplete(solution, work, rng)) continue;
    for (int i = 0; i < kCells; ++i) given[i] = solution[i];
    int leader[41], count = 0;
    for (int cell = 0; cell <= 40; ++cell) leader[count++] = cell;
    for (int i = count - 1; i > 0; --i) {
      const int j = static_cast<int>(nextRandom(rng) % static_cast<uint32_t>(i + 1));
      const int t = leader[i];
      leader[i] = leader[j];
      leader[j] = t;
    }
    for (int i = 0; i < count; ++i) {
      const int a = leader[i], b = kCells - 1 - a;
      const uint8_t ka = given[a], kb = given[b];
      given[a] = given[b] = 0;
      if (!solvesWithoutUniqueness(given)) {
        given[a] = ka;
        given[b] = kb;
      }
    }
    uint8_t probe[kCells];
    for (int i = 0; i < kCells; ++i) probe[i] = given[i];
    if (countSolutions(probe, 2) != 1) continue;
    // Walk it as exampleFor does and note every first.
    // The hardest step it needs: a lesson's puzzle is best when that is the
    // lesson itself, so practising it practises the lesson, not something harder.
    Grid grid;
    load(grid, given);
    Step step;
    int hardest = 0;
    while (!isComplete(grid) && findStep(grid, hardestTechnique(), step) && applyStep(grid, step))
      if (static_cast<int>(step.technique) > hardest) hardest = static_cast<int>(step.technique);
    load(grid, given);
    while (!isComplete(grid) && findStep(grid, hardestTechnique(), step)) {
      const int k = key(step.technique, step.variant);
      int filled = 0;
      for (int i = 0; i < kCells; ++i) filled += given[i] != 0;
      // On topic beats off, then more clues reads easier around the lesson.
      const int score = (hardest == static_cast<int>(step.technique) ? 100 : 0) + filled;
      if (!have[k] || score > clues[k]) {
        filled = score;
        if (!have[k]) std::fprintf(stderr, "grid %d: %s/%d\n", n, techniqueName(step.technique), int(step.variant));
        have[k] = true;
        clues[k] = filled;
        for (int i = 0; i < kCells; ++i) puzzle[k][i] = static_cast<char>('0' + given[i]);
      }
      if (!applyStep(grid, step)) break;
    }
  }
  for (int k = 0; k < kTargets; ++k)
    if (have[k])
      std::printf("%-12s v%d score %3d  \"%s\"\n", techniqueName(static_cast<Technique>(k / 5)), k % 5, clues[k],
                  puzzle[k]);
  return 0;
}
