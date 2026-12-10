#include "KakuroCore.h"

#include <initializer_list>

namespace kakuro {
namespace {

// The 511 non-empty digit sets, grouped by (size, sum): bucket (k, s) is
// kSets[kStart[k][s] .. kStart[k][s + 1]). Built once, 1.5 KB of static data.
struct Sets {
  Mask masks[511];
  uint16_t start[10][47];
};

const Sets& sets() {
  static Sets table{};
  static bool built = false;
  if (built) return table;
  uint16_t count[10][46]{};
  for (int m = 1; m < 512; ++m) {
    int k = 0, s = 0;
    for (int d = 1; d <= 9; ++d)
      if (m & (1 << (d - 1))) ++k, s += d;
    ++count[k][s];
  }
  uint16_t at = 0;
  for (int k = 0; k < 10; ++k)
    for (int s = 0; s <= 46; ++s) {
      table.start[k][s] = at;
      if (s < 46) at = static_cast<uint16_t>(at + count[k][s]);
    }
  uint16_t fill[10][46]{};
  for (int m = 1; m < 512; ++m) {
    int k = 0, s = 0;
    for (int d = 1; d <= 9; ++d)
      if (m & (1 << (d - 1))) ++k, s += d;
    table.masks[table.start[k][s] + fill[k][s]++] = static_cast<Mask>(m);
  }
  built = true;
  return table;
}

void mirror(const int size, const int cell, int& other) {
  const int r = cell / size, c = cell % size;
  other = (size - r) * size + (size - c);  // interior 1..size-1 turned half way round
}

}  // namespace

int popcount(Mask mask) {
  int count = 0;
  for (; mask; mask = static_cast<Mask>(mask & (mask - 1))) ++count;
  return count;
}

int lowestDigit(const Mask mask) {
  for (int d = 1; d <= 9; ++d)
    if (mask & bitFor(d)) return d;
  return 0;
}

int sizeFor(const Level level) {
  switch (level) {
    case Level::Easy:
      return 6;
    case Level::Medium:
      return 8;
    case Level::Hard:
      return 10;
  }
  return 6;
}

int whiteCount(const Puzzle& p) {
  int count = 0;
  for (int n = 0; n < p.size * p.size; ++n) count += !isBlock(p, n);
  return count;
}

bool deriveRuns(Puzzle& p) {
  const int size = p.size, cells = size * size;
  p.runCount = 0;
  for (int n = 0; n < cells; ++n) {
    p.across[n] = p.down[n] = kNoRun;
    p.acrossSum[n] = p.downSum[n] = 0;
  }
  for (int pass = 0; pass < 2; ++pass) {
    const int step = pass == 0 ? 1 : size;
    for (int n = 0; n < cells; ++n) {
      if (isBlock(p, n)) continue;
      const int before = pass == 0 ? (n % size ? n - 1 : -1) : n - size;
      if (before >= 0 && !isBlock(p, before)) continue;  // not the start of a run
      if (before < 0) return false;                       // every run starts after a block
      int length = 0, sum = 0;
      for (int at = n; at < cells && (pass == 1 || at / size == n / size) && !isBlock(p, at); at += step)
        ++length, sum += p.solution[at];
      if (length < 2 || length > 9 || p.runCount >= kMaxRuns) return false;
      Run& run = p.runs[p.runCount];
      run.first = static_cast<uint8_t>(n);
      run.length = static_cast<uint8_t>(length);
      run.step = static_cast<uint8_t>(step);
      run.sum = static_cast<uint8_t>(sum);
      for (int k = 0, at = n; k < length; ++k, at += step) (pass == 0 ? p.across : p.down)[at] = p.runCount;
      (pass == 0 ? p.acrossSum : p.downSum)[before] = static_cast<uint8_t>(sum);
      ++p.runCount;
    }
  }
  for (int n = 0; n < cells; ++n)
    if (!isBlock(p, n) && (p.across[n] == kNoRun || p.down[n] == kNoRun)) return false;
  return true;
}

Mask runOptions(const int count, const int sum, const Mask used, bool& ok) {
  ok = true;
  if (count == 0) {
    ok = sum == 0;
    return 0;
  }
  if (count < 0 || count > 9 || sum < 1 || sum > 45) {
    ok = false;
    return 0;
  }
  const Sets& t = sets();
  Mask out = 0;
  for (int i = t.start[count][sum]; i < t.start[count][sum + 1]; ++i)
    if (!(t.masks[i] & used)) out |= t.masks[i];
  ok = out != 0;
  return out;
}

int combinations(const int count, const int sum, Mask out[12]) {
  if (count < 1 || count > 9 || sum < 1 || sum > 45) return 0;
  const Sets& t = sets();
  int n = 0;
  for (int i = t.start[count][sum]; i < t.start[count][sum + 1] && n < 12; ++i) out[n++] = t.masks[i];
  return n;
}

uint32_t nextRandom(uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}

int countSolutions(const Puzzle& p, Workspace& w, const int limit, uint32_t budget, uint8_t* other) {
  const int cells = p.size * p.size;
  for (int n = 0; n < cells; ++n) w.value[n] = 0;
  for (int r = 0; r < p.runCount; ++r) w.runUsed[r] = 0, w.runFilled[r] = 0, w.runTotal[r] = 0;
  int depth = 0, found = 0;
  const auto place = [&](const int cell, const int digit) {
    const int sign = digit > 0 ? 1 : -1, d = digit > 0 ? digit : w.value[cell];
    for (const uint8_t r : {p.across[cell], p.down[cell]}) {
      w.runUsed[r] = static_cast<Mask>(w.runUsed[r] ^ bitFor(d));
      w.runFilled[r] = static_cast<uint8_t>(w.runFilled[r] + sign);
      w.runTotal[r] = static_cast<uint8_t>(w.runTotal[r] + sign * d);
    }
    w.value[cell] = static_cast<uint8_t>(digit > 0 ? digit : 0);
  };
  while (true) {
    if (budget-- == 0) return -1;
    // Choose: what each run still allows, then the cell with fewest choices.
    bool dead = false;
    for (int r = 0; r < p.runCount && !dead; ++r) {
      bool ok = false;
      w.runOpen[r] = runOptions(p.runs[r].length - w.runFilled[r], p.runs[r].sum - w.runTotal[r], w.runUsed[r], ok);
      dead = !ok;
    }
    int best = kNoCell, bestCount = 10;
    Mask bestMask = 0;
    for (int n = 0; n < cells && !dead; ++n) {
      if (isBlock(p, n) || w.value[n]) continue;
      const Mask m = static_cast<Mask>(w.runOpen[p.across[n]] & w.runOpen[p.down[n]]);
      const int c = popcount(m);
      if (c == 0) dead = true;
      else if (c < bestCount) best = n, bestCount = c, bestMask = m;
    }
    if (!dead && best == kNoCell) {
      if (other) {
        bool differs = false;
        for (int n = 0; n < cells && !differs; ++n) differs = w.value[n] != p.solution[n];
        if (differs)
          for (int n = 0; n < cells; ++n) other[n] = w.value[n];
      }
      if (++found >= limit) return found;
      dead = true;  // count it and look for another
    }
    if (!dead) {
      w.stackCell[depth] = static_cast<int8_t>(best);
      w.stackLeft[depth] = bestMask;
      ++depth;
    }
    // Next digit for the deepest cell that has one left.
    while (true) {
      if (depth == 0) return found;
      const int cell = w.stackCell[depth - 1];
      if (w.value[cell]) place(cell, 0);
      const Mask left = w.stackLeft[depth - 1];
      if (!left) {
        --depth;
        continue;
      }
      const int digit = lowestDigit(left);
      w.stackLeft[depth - 1] = static_cast<Mask>(left & ~bitFor(digit));
      place(cell, digit);
      break;
    }
  }
}

namespace {

// A shape with rotational symmetry: blocks along the top and left, the rest
// mostly white, every white cell in an across run and a down run of 2 to 9,
// and all of them joined.
bool makeShape(Puzzle& p, const Level level, uint32_t& rng) {
  const int size = p.size, cells = size * size, inner = (size - 1) * (size - 1);
  const int density = level == Level::Easy ? 26 : level == Level::Medium ? 28 : 30;  // percent blocks inside
  for (int n = 0; n < cells; ++n) p.solution[n] = (n < size || n % size == 0) ? 0 : 1;
  int blocks = 0;
  for (int tries = 0; blocks * 100 < inner * density && tries < 400; ++tries) {
    const int n = static_cast<int>(nextRandom(rng) % cells);
    if (n < size || n % size == 0 || !p.solution[n]) continue;
    int other;
    mirror(size, n, other);
    p.solution[n] = p.solution[other] = 0;
    blocks += n == other ? 1 : 2;
  }
  // A white cell alone in its row or column part cannot be a run: block it.
  for (bool changed = true; changed;) {
    changed = false;
    for (int n = 0; n < cells; ++n) {
      if (!p.solution[n]) continue;
      const int c = n % size;
      const bool left = c > 0 && p.solution[n - 1], right = c + 1 < size && p.solution[n + 1];
      const bool up = n >= size && p.solution[n - size], below = n + size < cells && p.solution[n + size];
      if ((left || right) && (up || below)) continue;
      int other;
      mirror(size, n, other);
      p.solution[n] = p.solution[other] = 0;
      changed = true;
    }
  }
  // Joined, and big enough to be a puzzle.
  int whites = 0, start = -1;
  for (int n = 0; n < cells; ++n)
    if (p.solution[n]) ++whites, start = start < 0 ? n : start;
  if (whites * 100 < inner * (100 - density - 12) || start < 0) return false;
  uint8_t seen[kMaxCells]{};
  int queue[kMaxCells], head = 0, tail = 0, reached = 0;
  queue[tail++] = start;
  seen[start] = 1;
  while (head < tail) {
    const int n = queue[head++];
    ++reached;
    const int next[4] = {n % size ? n - 1 : -1, n % size + 1 < size ? n + 1 : -1, n - size, n + size};
    for (const int m : next)
      if (m >= 0 && m < cells && p.solution[m] && !seen[m]) seen[m] = 1, queue[tail++] = m;
  }
  return reached == whites;
}

// Digits for the white cells, none twice in a run, in random order.
bool fillDigits(Puzzle& p, Workspace& w, uint32_t& rng) {
  const int cells = p.size * p.size;
  int count = 0;
  for (int n = 0; n < cells; ++n)
    if (p.solution[n]) w.order[count++] = static_cast<uint8_t>(n), p.solution[n] = 0xFF;
  // Plain backtracking; what a cell's runs already hold is read off its neighbours.
  const auto taken = [&](const int cell) {
    Mask m = 0;
    for (int at = cell - 1; at >= 0 && at / p.size == cell / p.size && p.solution[at]; --at)
      if (p.solution[at] != 0xFF) m |= bitFor(p.solution[at]);
    for (int at = cell + 1; at < cells && at / p.size == cell / p.size && p.solution[at]; ++at)
      if (p.solution[at] != 0xFF) m |= bitFor(p.solution[at]);
    for (int at = cell - p.size; at >= 0 && p.solution[at]; at -= p.size)
      if (p.solution[at] != 0xFF) m |= bitFor(p.solution[at]);
    for (int at = cell + p.size; at < cells && p.solution[at]; at += p.size)
      if (p.solution[at] != 0xFF) m |= bitFor(p.solution[at]);
    return m;
  };
  int depth = 0, steps = 0;
  for (int i = 0; i < count; ++i) w.stackLeft[i] = 0;
  bool fresh = true;
  while (depth < count) {
    if (++steps > 20000) return false;
    const int cell = w.order[depth];
    if (fresh) w.stackLeft[depth] = static_cast<Mask>(kAllDigits & ~taken(cell));
    const Mask left = w.stackLeft[depth];
    if (!left) {
      p.solution[cell] = 0xFF;
      if (depth == 0) return false;
      --depth;
      p.solution[w.order[depth]] = 0xFF;
      fresh = false;
      continue;
    }
    // A random digit of those left.
    int pick = static_cast<int>(nextRandom(rng) % popcount(left)), digit = 0;
    for (int d = 1; d <= 9; ++d)
      if ((left & bitFor(d)) && pick-- == 0) {
        digit = d;
        break;
      }
    w.stackLeft[depth] = static_cast<Mask>(left & ~bitFor(digit));
    p.solution[cell] = static_cast<uint8_t>(digit);
    ++depth;
    fresh = true;
  }
  return true;
}

// Two answers: change a digit where they differ, so the sums tell them apart,
// and ask again. Most fills get to one answer within a few dozen changes.
bool repair(Puzzle& p, Workspace& w, uint32_t& rng, const int rounds) {
  const int cells = p.size * p.size;
  uint8_t other[kMaxCells];
  for (int round = 0; round < rounds; ++round) {
    for (int n = 0; n < cells; ++n) other[n] = p.solution[n];
    const int answers = countSolutions(p, w, 2, 60000, other);
    if (answers == 1) return true;
    if (answers <= 0) return false;
    int differ[kMaxCells], count = 0;
    for (int n = 0; n < cells; ++n)
      if (other[n] != p.solution[n]) differ[count++] = n;
    if (!count) return false;
    const int cell = differ[nextRandom(rng) % count];
    Mask taken = 0;
    for (const uint8_t r : {p.across[cell], p.down[cell]}) {
      const Run& run = p.runs[r];
      for (int k = 0, at = run.first; k < run.length; ++k, at += run.step)
        if (at != cell) taken |= bitFor(p.solution[at]);
    }
    const Mask free = static_cast<Mask>(kAllDigits & ~taken & ~bitFor(p.solution[cell]));
    if (!free) continue;
    // The digit whose runs then have the fewest ways to make their sums: an
    // extreme sum (3 in two, 17 in two) pins its digits down.
    int best = 0, bestScore = 1 << 30, ties = 0;
    const int old = p.solution[cell];
    for (int d = 1; d <= 9; ++d) {
      if (!(free & bitFor(d))) continue;
      int score = 1;
      for (const uint8_t r : {p.across[cell], p.down[cell]}) {
        Mask ways[12];
        score *= combinations(p.runs[r].length, p.runs[r].sum - old + d, ways);
      }
      if (score < bestScore || (score == bestScore && nextRandom(rng) % ++ties == 0)) {
        if (score < bestScore) ties = 1;
        best = d, bestScore = score;
      }
    }
    p.solution[cell] = static_cast<uint8_t>(best);
    deriveRuns(p);
  }
  return false;
}

}  // namespace

bool generate(Puzzle& out, const Level level, Workspace& work, uint32_t& rng, const int attempts) {
  for (int attempt = 0; attempt < attempts; ++attempt) {
    out = Puzzle{};
    out.level = level;
    out.size = static_cast<uint8_t>(sizeFor(level));
    if (!makeShape(out, level, rng) || !fillDigits(out, work, rng) || !deriveRuns(out)) continue;
    if (repair(out, work, rng, 80)) return true;
  }
  return false;
}

}  // namespace kakuro
