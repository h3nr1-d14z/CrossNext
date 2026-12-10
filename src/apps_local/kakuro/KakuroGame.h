#pragma once

// Kakuro, the player's side: digits and notes, undo, the clock, mistakes,
// hints, records, and the bytes a game is saved as. Freestanding like the core.

#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "KakuroCore.h"

namespace kakuro {

constexpr int kUndoDepth = 32;

struct Change {
  uint8_t cell = 0, entry = 0;
  Mask note = 0;
};

struct Game {
  Puzzle puzzle{};
  uint8_t entry[kMaxCells]{};
  Mask note[kMaxCells]{};
  Change undo[kUndoDepth]{};
  uint8_t undoNext = 0, undoCount = 0;
  uint32_t elapsedMs = 0;
  uint8_t hintsUsed = 0;
  uint8_t solved = 0;
};

struct Record {
  uint16_t solved[kLevelCount]{};
  uint32_t bestMs[kLevelCount]{};
};

inline void startGame(Game& game, const Puzzle& puzzle) {
  game = Game{};
  game.puzzle = puzzle;
}

inline bool isWhite(const Game& game, const int cell) {
  return cell >= 0 && cell < game.puzzle.size * game.puzzle.size && !isBlock(game.puzzle, cell);
}

// What the player has in a run: digits used, how many cells, their total.
struct RunState {
  Mask used = 0;
  int filled = 0, total = 0;
  bool repeated = false;
};

inline RunState runState(const Game& game, const int run) {
  RunState s;
  const Run& r = game.puzzle.runs[run];
  for (int k = 0, at = r.first; k < r.length; ++k, at += r.step) {
    const int d = game.entry[at];
    if (!d) continue;
    if (s.used & bitFor(d)) s.repeated = true;
    s.used = static_cast<Mask>(s.used | bitFor(d));
    ++s.filled;
    s.total += d;
  }
  return s;
}

// A run that cannot be right as it stands: a digit twice, a total past the
// sum, or full and adding up to something else.
inline bool runWrong(const Game& game, const int run) {
  const RunState s = runState(game, run);
  const Run& r = game.puzzle.runs[run];
  return s.repeated || s.total > r.sum || (s.filled == r.length && s.total != r.sum);
}

// The cell's digit repeats in one of its runs.
inline bool cellClashes(const Game& game, const int cell) {
  const int d = game.entry[cell];
  if (!d) return false;
  for (const uint8_t run : {game.puzzle.across[cell], game.puzzle.down[cell]}) {
    const Run& r = game.puzzle.runs[run];
    for (int k = 0, at = r.first; k < r.length; ++k, at += r.step)
      if (at != cell && game.entry[at] == d) return true;
  }
  return false;
}

inline int emptyCount(const Game& game) {
  int count = 0;
  for (int n = 0; n < game.puzzle.size * game.puzzle.size; ++n) count += isWhite(game, n) && !game.entry[n];
  return count;
}

inline bool isSolved(const Game& game) {
  for (int n = 0; n < game.puzzle.size * game.puzzle.size; ++n)
    if (isWhite(game, n) && game.entry[n] != game.puzzle.solution[n]) return false;
  return true;
}

inline void pushUndo(Game& game, const int cell) {
  game.undo[game.undoNext] = Change{static_cast<uint8_t>(cell), game.entry[cell], game.note[cell]};
  game.undoNext = static_cast<uint8_t>((game.undoNext + 1) % kUndoDepth);
  if (game.undoCount < kUndoDepth) ++game.undoCount;
}

// The cell the undone change was in, or kNoCell with nothing to undo.
inline int undoOnce(Game& game) {
  if (!game.undoCount || game.solved) return kNoCell;
  game.undoNext = static_cast<uint8_t>((game.undoNext + kUndoDepth - 1) % kUndoDepth);
  --game.undoCount;
  const Change& c = game.undo[game.undoNext];
  game.entry[c.cell] = c.entry;
  game.note[c.cell] = c.note;
  return c.cell;
}

// Digit 0 erases. Returns false when nothing changed.
inline bool setDigit(Game& game, const int cell, const int digit) {
  if (!isWhite(game, cell) || game.solved || digit < 0 || digit > 9) return false;
  if (digit == 0 && !game.entry[cell] && !game.note[cell]) return false;
  if (digit != 0 && game.entry[cell] == digit) return false;
  pushUndo(game, cell);
  game.entry[cell] = static_cast<uint8_t>(digit);
  if (digit == 0) game.note[cell] = 0;
  if (isSolved(game)) game.solved = 1;
  return true;
}

inline bool toggleNote(Game& game, const int cell, const int digit) {
  if (!isWhite(game, cell) || game.solved || digit < 1 || digit > 9 || game.entry[cell]) return false;
  pushUndo(game, cell);
  game.note[cell] = static_cast<Mask>(game.note[cell] ^ bitFor(digit));
  return true;
}

// A wrong digit first, else the selected cell when it is empty, else the first
// empty cell: filled in with its answer. Returns the cell, or kNoCell.
inline int hint(Game& game, const int selected) {
  if (game.solved) return kNoCell;
  const int cells = game.puzzle.size * game.puzzle.size;
  int target = kNoCell;
  for (int n = 0; n < cells && target == kNoCell; ++n)
    if (isWhite(game, n) && game.entry[n] && game.entry[n] != game.puzzle.solution[n]) target = n;
  if (target == kNoCell && isWhite(game, selected) && !game.entry[selected]) target = selected;
  for (int n = 0; n < cells && target == kNoCell; ++n)
    if (isWhite(game, n) && !game.entry[n]) target = n;
  if (target == kNoCell) return kNoCell;
  pushUndo(game, target);
  game.entry[target] = game.puzzle.solution[target];
  game.note[target] = 0;
  if (game.hintsUsed < 255) ++game.hintsUsed;
  if (isSolved(game)) game.solved = 1;
  return target;
}

inline void recordSolve(Record& record, const Game& game) {
  const int level = static_cast<int>(game.puzzle.level);
  if (level < 0 || level >= kLevelCount) return;
  if (record.solved[level] < 65535) ++record.solved[level];
  if (game.hintsUsed == 0 && (record.bestMs[level] == 0 || game.elapsedMs < record.bestMs[level]))
    record.bestMs[level] = game.elapsedMs;
}

inline int totalSolved(const Record& record) {
  int total = 0;
  for (const auto n : record.solved) total += n;
  return total;
}

// The save: a version byte, the record, then the game. Only the solution's
// cells are stored; the runs and clues are worked out again on load.
constexpr uint8_t kSaveVersion = 1;
constexpr int kSaveBytes = 1 + kLevelCount * 6 + 1 + 3 + kMaxCells * 4 + 4 + 2;

inline int writeSave(const Record& record, const Game* game, uint8_t* out) {
  int at = 0;
  out[at++] = kSaveVersion;
  for (int n = 0; n < kLevelCount; ++n) {
    out[at++] = static_cast<uint8_t>(record.solved[n]);
    out[at++] = static_cast<uint8_t>(record.solved[n] >> 8);
    for (int b = 0; b < 4; ++b) out[at++] = static_cast<uint8_t>(record.bestMs[n] >> (8 * b));
  }
  out[at++] = game ? 1 : 0;
  if (!game) return at;
  const Puzzle& p = game->puzzle;
  out[at++] = static_cast<uint8_t>(p.level);
  out[at++] = p.size;
  out[at++] = game->solved;
  const int cells = p.size * p.size;
  for (int n = 0; n < cells; ++n) {
    out[at++] = p.solution[n];
    out[at++] = game->entry[n];
    out[at++] = static_cast<uint8_t>(game->note[n]);
    out[at++] = static_cast<uint8_t>(game->note[n] >> 8);
  }
  for (int b = 0; b < 4; ++b) out[at++] = static_cast<uint8_t>(game->elapsedMs >> (8 * b));
  out[at++] = game->hintsUsed;
  return at;
}

// False for anything not written by writeSave(): wrong version, wrong size,
// or a grid that breaks the rules. `hasGame` says whether `game` was filled.
inline bool readSave(const uint8_t* in, const int length, Record& record, Game& game, bool& hasGame) {
  hasGame = false;
  int at = 0;
  if (length < 2 + kLevelCount * 6 || in[at++] != kSaveVersion) return false;
  Record r;
  for (int n = 0; n < kLevelCount; ++n) {
    r.solved[n] = static_cast<uint16_t>(in[at] | in[at + 1] << 8);
    at += 2;
    r.bestMs[n] = 0;
    for (int b = 0; b < 4; ++b) r.bestMs[n] |= static_cast<uint32_t>(in[at++]) << (8 * b);
  }
  record = r;
  if (!in[at++]) return true;
  if (length < at + 3) return false;
  Game g;
  g.puzzle.level = static_cast<Level>(in[at++]);
  g.puzzle.size = in[at++];
  g.solved = in[at++];
  const int level = static_cast<int>(g.puzzle.level);
  if (level < 0 || level >= kLevelCount || g.puzzle.size != sizeFor(g.puzzle.level)) return false;
  const int cells = g.puzzle.size * g.puzzle.size;
  if (length < at + cells * 4 + 5) return false;
  for (int n = 0; n < cells; ++n) {
    g.puzzle.solution[n] = in[at++];
    g.entry[n] = in[at++];
    g.note[n] = static_cast<Mask>((in[at] | in[at + 1] << 8) & kAllDigits);
    at += 2;
    if (g.puzzle.solution[n] > 9 || g.entry[n] > 9 || (!g.puzzle.solution[n] && (g.entry[n] || g.note[n])))
      return false;
  }
  for (int b = 0; b < 4; ++b) g.elapsedMs |= static_cast<uint32_t>(in[at++]) << (8 * b);
  g.hintsUsed = in[at++];
  if (!deriveRuns(g.puzzle)) return false;
  game = g;
  hasGame = true;
  return true;
}

}  // namespace kakuro
