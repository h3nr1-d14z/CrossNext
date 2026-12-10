#pragma once

// Kakuro, the rules. Freestanding: no renderer, no storage, no heap, so it all
// runs on a laptop under host-tests/kakuro/run.sh.
//
// A puzzle is a grid of blocks and white cells. Every run of white cells, across
// or down, has a sum written on the block before it; the run holds digits 1-9,
// none twice, adding up to that sum. Puzzles are made on the device: a pattern,
// digits that fit it, then a solver that must find exactly one answer to the
// sums alone. Anything with two answers is thrown away, never shown.

#include <cstdint>

namespace kakuro {

constexpr int kMaxSize = 10;  // blocks along the top and left included
constexpr int kMaxCells = kMaxSize * kMaxSize;
constexpr int kMaxRuns = 96;
constexpr uint8_t kNoRun = 0xFF;
constexpr int kNoCell = -1;

// A set of digits. Bit 0 is the digit 1.
using Mask = uint16_t;
constexpr Mask kAllDigits = 0x1FF;
constexpr Mask bitFor(const int digit) { return static_cast<Mask>(1u << (digit - 1)); }
int popcount(Mask mask);
int lowestDigit(Mask mask);

enum class Level : uint8_t { Easy, Medium, Hard };
constexpr int kLevelCount = 3;
int sizeFor(Level level);

struct Run {
  uint8_t first = 0, length = 0, step = 1, sum = 0;  // step 1 across, `size` down
};

struct Puzzle {
  Level level = Level::Easy;
  uint8_t size = 0;
  uint8_t solution[kMaxCells]{};  // 0 on a block
  // Everything below is worked out from the solution by deriveRuns().
  uint8_t runCount = 0;
  Run runs[kMaxRuns]{};
  uint8_t across[kMaxCells]{}, down[kMaxCells]{};          // the runs through a white cell
  uint8_t acrossSum[kMaxCells]{}, downSum[kMaxCells]{};    // the clues on a block, 0 for none
};

inline bool isBlock(const Puzzle& p, const int cell) { return p.solution[cell] == 0; }
int whiteCount(const Puzzle& p);

// Fills runs, run indexes and clues from `solution` and `size`. False when the
// shape breaks a rule: a run of one cell, or a white cell outside any run.
bool deriveRuns(Puzzle& p);

// Digits that can still go in a run: `count` cells left to fill to reach `sum`,
// none of them in `used`. Sets `ok` false when it cannot be done at all.
Mask runOptions(int count, int sum, Mask used, bool& ok);
// Every way to write `sum` in `count` different digits, for the helper line:
// masks written to `out` (at most 12 exist), returns how many.
int combinations(int count, int sum, Mask out[12]);

// Scratch for the solver and the maker, owned by the caller (about 1.5 KB).
struct Workspace {
  uint8_t value[kMaxCells];
  int8_t stackCell[kMaxCells];
  Mask stackLeft[kMaxCells];
  Mask runUsed[kMaxRuns];
  uint8_t runFilled[kMaxRuns];
  uint8_t runTotal[kMaxRuns];
  Mask runOpen[kMaxRuns];
  uint8_t order[kMaxCells];
};

// 0, 1 or `limit` answers to the sums alone; -1 when `budget` search steps ran out.
// With `other`, an answer that differs from p.solution is copied there.
int countSolutions(const Puzzle& p, Workspace& work, int limit, uint32_t budget, uint8_t* other = nullptr);

uint32_t nextRandom(uint32_t& state);

// One try at a puzzle: a shape, digits for it, and a check that the sums have
// one answer only. Up to `attempts` tries; true with `out` ready.
bool generate(Puzzle& out, Level level, Workspace& work, uint32_t& rng, int attempts);

}  // namespace kakuro
