#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../../src/apps_local/kakuro/KakuroGame.h"

using namespace kakuro;
#define CHECK(x) \
  if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); }

static void print(const Puzzle& p) {
  for (int r = 0; r < p.size; ++r) {
    for (int c = 0; c < p.size; ++c) {
      const int n = r * p.size + c;
      if (!isBlock(p, n))
        std::printf("   %d   ", p.solution[n]);
      else if (p.acrossSum[n] || p.downSum[n])
        std::printf(" %2d\\%-2d ", p.downSum[n], p.acrossSum[n]);
      else
        std::printf("  ###  ");
    }
    std::printf("\n");
  }
}

int main(int argc, char** argv) {
  bool ok = false;
  CHECK(runOptions(2, 3, 0, ok) == (bitFor(1) | bitFor(2)) && ok);
  CHECK(runOptions(2, 17, 0, ok) == (bitFor(8) | bitFor(9)));
  CHECK(runOptions(3, 6, bitFor(1), ok) == 0 && !ok);
  CHECK(runOptions(0, 0, 0, ok) == 0 && ok);
  runOptions(0, 3, 0, ok);
  CHECK(!ok);
  runOptions(2, -1, 0, ok);
  CHECK(!ok);
  CHECK(runOptions(9, 45, 0, ok) == kAllDigits);
  Mask combos[12];
  CHECK(combinations(2, 10, combos) == 4);  // 1+9 2+8 3+7 4+6
  CHECK(combinations(3, 6, combos) == 1 && combos[0] == (bitFor(1) | bitFor(2) | bitFor(3)));

  Workspace work;
  // 3x3, four white cells: sums 3 and 4 across, 4 and 3 down. One answer.
  Puzzle tiny;
  tiny.size = 3;
  const uint8_t grid[9] = {0, 0, 0, 0, 1, 2, 0, 3, 1};
  std::memcpy(tiny.solution, grid, 9);
  CHECK(deriveRuns(tiny) && tiny.runCount == 4);
  CHECK(tiny.acrossSum[3] == 3 && tiny.acrossSum[6] == 4 && tiny.downSum[1] == 4 && tiny.downSum[2] == 3);
  CHECK(countSolutions(tiny, work, 2, 1000) == 1);
  // Sums 3/3 across, 3/3 down: 1 2 / 2 1 and 2 1 / 1 2 both fit.
  const uint8_t twice[9] = {0, 0, 0, 0, 1, 2, 0, 2, 1};
  std::memcpy(tiny.solution, twice, 9);
  CHECK(deriveRuns(tiny) && countSolutions(tiny, work, 2, 1000) == 2);
  // A run of one cell is not allowed.
  const uint8_t lonely[9] = {0, 0, 0, 0, 1, 0, 0, 0, 0};
  std::memcpy(tiny.solution, lonely, 9);
  CHECK(!deriveRuns(tiny));

  // Playing the tiny one: 1 2 / 3 1.
  std::memcpy(tiny.solution, grid, 9);
  CHECK(deriveRuns(tiny));
  Game game;
  startGame(game, tiny);
  CHECK(emptyCount(game) == 4 && !setDigit(game, 0, 5) && !setDigit(game, 4, 0));
  CHECK(setDigit(game, 4, 2) && setDigit(game, 5, 2));
  CHECK(cellClashes(game, 4) && cellClashes(game, 5) && runWrong(game, tiny.across[4]));
  CHECK(!runWrong(game, tiny.down[4]));  // 2 of 4 so far
  CHECK(undoOnce(game) == 5 && game.entry[5] == 0 && !cellClashes(game, 4));
  CHECK(toggleNote(game, 5, 3) && game.note[5] == bitFor(3) && toggleNote(game, 5, 3) && game.note[5] == 0);
  CHECK(setDigit(game, 7, 9) && runWrong(game, tiny.across[7]));  // 9 > 4
  CHECK(hint(game, 5) == 4 && game.entry[4] == 1 && game.hintsUsed == 1);  // the wrong 2 first
  CHECK(hint(game, 5) == 7 && game.entry[7] == 3);                          // then the wrong 9
  CHECK(hint(game, 5) == 5 && hint(game, kNoCell) == 8 && game.solved && emptyCount(game) == 0);
  CHECK(!setDigit(game, 4, 5) && undoOnce(game) == kNoCell);  // finished is finished
  Record record;
  recordSolve(record, game);
  CHECK(record.solved[0] == 1 && record.bestMs[0] == 0);  // hints: no best time
  game.hintsUsed = 0;
  game.elapsedMs = 61000;
  recordSolve(record, game);
  CHECK(record.solved[0] == 2 && record.bestMs[0] == 61000 && totalSolved(record) == 2);

  // Saved and read back, and nothing else accepted.
  Puzzle big;
  uint32_t seed = 99;
  CHECK(generate(big, Level::Hard, work, seed, 100000));
  startGame(game, big);
  int some = 0;
  while (!isWhite(game, some)) ++some;
  setDigit(game, some, 7);
  int other = some + 1;
  while (!isWhite(game, other) || game.entry[other]) ++other;
  toggleNote(game, other, 9);
  game.elapsedMs = 123456;
  uint8_t bytes[kSaveBytes];
  const int length = writeSave(record, &game, bytes);
  CHECK(length <= kSaveBytes);
  Record r2;
  Game g2;
  bool has = false;
  CHECK(readSave(bytes, length, r2, g2, has) && has);
  CHECK(r2.bestMs[0] == 61000 && g2.elapsedMs == 123456 && g2.entry[some] == 7 && g2.note[other] == bitFor(9));
  CHECK(g2.puzzle.runCount == big.runCount && std::memcmp(g2.puzzle.acrossSum, big.acrossSum, kMaxCells) == 0);
  CHECK(!readSave(bytes, length - 1, r2, g2, has) && !has);
  bytes[0] = 7;
  CHECK(!readSave(bytes, length, r2, g2, has));
  bytes[0] = kSaveVersion;
  bytes[1 + kLevelCount * 6 + 2] = 6;  // a size that is not the level's
  CHECK(!readSave(bytes, length, r2, g2, has));
  const int empty = writeSave(record, nullptr, bytes);
  CHECK(readSave(bytes, empty, r2, g2, has) && !has && r2.solved[0] == 2);

  const int perLevel = argc > 1 ? std::atoi(argv[1]) : 20;
  uint32_t rng = 12345;
  for (int level = 0; level < kLevelCount; ++level) {
    const auto begin = std::chrono::steady_clock::now();
    int made = 0, tries = 0;
    double worst = 0;
    Puzzle p;
    while (made < perLevel) {
      const auto one = std::chrono::steady_clock::now();
      ++tries;
      if (!generate(p, static_cast<Level>(level), work, rng, 1)) continue;
      ++made;
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - one).count();
      worst = ms > worst ? ms : worst;
      // Made puzzles keep their promises.
      Puzzle check = p;
      CHECK(deriveRuns(check) && countSolutions(check, work, 2, 2000000) == 1);
      for (int n = 0; n < p.size * p.size; ++n) {
        if (isBlock(p, n)) continue;
        CHECK(p.solution[n] >= 1 && p.solution[n] <= 9);
      }
    }
    const double total = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    std::printf("level %d (%dx%d): %d puzzles, %d tries, %.1f ms each, slowest single try %.1f ms, whites %d\n", level,
                p.size, p.size, made, tries, total / made, worst, whiteCount(p));
    if (argc > 2) print(p);
  }
  std::printf("kakuro ok\n");
}
