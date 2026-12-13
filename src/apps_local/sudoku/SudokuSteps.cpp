#include "SudokuSteps.h"

#include <memory>
#include <new>

#include <cstdio>

namespace sudoku {
namespace {

bool isOpen(const Grid& g, const int cell) { return g.value[cell] == 0; }

bool has(const Grid& g, const int cell, const int digit) {
  return g.value[cell] == 0 && (g.candidate[cell] & bitFor(digit)) != 0;
}

// Which slots of `unit` could still hold `digit`.
Mask slotsOf(const Grid& g, const int unit, const int digit) {
  Mask slots = 0;
  for (int slot = 0; slot < kSize; ++slot)
    if (has(g, unitCell(unit, slot), digit)) slots = static_cast<Mask>(slots | (1u << slot));
  return slots;
}

bool placedIn(const Grid& g, const int unit, const int digit) {
  for (int slot = 0; slot < kSize; ++slot)
    if (g.value[unitCell(unit, slot)] == digit) return true;
  return false;
}

int firstSlot(const Mask slots) {
  for (int slot = 0; slot < kSize; ++slot)
    if (slots & (1u << slot)) return slot;
  return -1;
}

bool nextCombination(int* index, const int k, const int n) {
  int i = k - 1;
  while (i >= 0 && index[i] == n - k + i) --i;
  if (i < 0) return false;
  ++index[i];
  for (int j = i + 1; j < k; ++j) index[j] = index[j - 1] + 1;
  return true;
}

void begin(Step& s, const Technique technique, const Variant variant = Variant::Plain) {
  s = Step{};
  s.technique = technique;
  s.variant = variant;
}

void mark(Step& s, const int cell, const Mask digits, const int group = 0) {
  for (int i = 0; i < s.markCount; ++i)
    if (s.marks[i].cell == cell) {
      s.marks[i].digits = static_cast<Mask>(s.marks[i].digits | digits);
      return;
    }
  if (s.markCount < Step::kMaxMarks) s.marks[s.markCount++] = {static_cast<uint8_t>(cell), digits, uint8_t(group)};
}

// Only what is really there is recorded, so a step with no removals did nothing.
void removeFrom(const Grid& g, Step& s, const int cell, const Mask digits) {
  if (!isOpen(g, cell)) return;
  const Mask present = static_cast<Mask>(g.candidate[cell] & digits);
  if (!present) return;
  for (int i = 0; i < s.removalCount; ++i)
    if (s.removals[i].cell == cell) {
      s.removals[i].digits = static_cast<Mask>(s.removals[i].digits | present);
      return;
    }
  if (s.removalCount < Step::kMaxRemovals) s.removals[s.removalCount++] = {static_cast<uint8_t>(cell), present};
}

void addUnit(Step& s, const int unit) {
  for (int i = 0; i < Step::kMaxUnits; ++i) {
    if (s.units[i] == unit) return;
    if (s.units[i] < 0) {
      s.units[i] = static_cast<int8_t>(unit);
      return;
    }
  }
}

bool sees(const int a, const int b) { return arePeers(a, b); }

// --- singles ---------------------------------------------------------------

bool findNakedSingle(const Grid& g, Step& s) {
  for (int cell = 0; cell < kCells; ++cell) {
    if (!isOpen(g, cell) || popcount(g.candidate[cell]) != 1) continue;
    begin(s, Technique::NakedSingle);
    s.placeCell = static_cast<int8_t>(cell);
    s.placeDigit = static_cast<uint8_t>(lowestDigit(g.candidate[cell]));
    s.digits = g.candidate[cell];
    mark(s, cell, g.candidate[cell]);
    return true;
  }
  return false;
}

bool findHiddenSingle(const Grid& g, Step& s) {
  for (int unit = 0; unit < kUnits; ++unit) {
    for (int digit = 1; digit <= kSize; ++digit) {
      if (placedIn(g, unit, digit)) continue;
      const Mask slots = slotsOf(g, unit, digit);
      if (popcount(slots) != 1) continue;
      const int cell = unitCell(unit, firstSlot(slots));
      if (popcount(g.candidate[cell]) == 1) continue;  // a naked single, one rung down
      begin(s, Technique::HiddenSingle);
      s.placeCell = static_cast<int8_t>(cell);
      s.placeDigit = static_cast<uint8_t>(digit);
      s.digits = bitFor(digit);
      mark(s, cell, bitFor(digit));
      addUnit(s, unit);
      return true;
    }
  }
  return false;
}

// --- intersections -----------------------------------------------------------

bool findLocked(const Grid& g, Step& s) {
  // Pointing: in a box the digit sits on one line, so the rest of the line loses it.
  for (int box = 0; box < kSize; ++box) {
    const int unit = boxUnit(box);
    for (int digit = 1; digit <= kSize; ++digit) {
      if (placedIn(g, unit, digit)) continue;
      const Mask slots = slotsOf(g, unit, digit);
      if (popcount(slots) < 2) continue;
      int row = -1, column = -1;
      bool sameRow = true, sameColumn = true;
      for (int slot = 0; slot < kSize; ++slot) {
        if (!(slots & (1u << slot))) continue;
        const int cell = unitCell(unit, slot);
        if (row < 0) row = rowOf(cell);
        else if (rowOf(cell) != row) sameRow = false;
        if (column < 0) column = columnOf(cell);
        else if (columnOf(cell) != column) sameColumn = false;
      }
      if (!sameRow && !sameColumn) continue;
      const int line = sameRow ? rowUnit(row) : columnUnit(column);
      begin(s, Technique::LockedCandidates, Variant::Pointing);
      for (int slot = 0; slot < kSize; ++slot) {
        const int cell = unitCell(line, slot);
        if (boxOf(cell) != box) removeFrom(g, s, cell, bitFor(digit));
      }
      if (!s.removalCount) continue;
      for (int slot = 0; slot < kSize; ++slot)
        if (slots & (1u << slot)) mark(s, unitCell(unit, slot), bitFor(digit));
      addUnit(s, unit);
      addUnit(s, line);
      s.digits = bitFor(digit);
      return true;
    }
  }
  // Claiming: on a line the digit sits in one box, so the rest of the box loses it.
  for (int line = 0; line < 2 * kSize; ++line) {
    for (int digit = 1; digit <= kSize; ++digit) {
      if (placedIn(g, line, digit)) continue;
      const Mask slots = slotsOf(g, line, digit);
      if (popcount(slots) < 2) continue;
      int box = -1;
      bool sameBox = true;
      for (int slot = 0; slot < kSize; ++slot) {
        if (!(slots & (1u << slot))) continue;
        const int b = boxOf(unitCell(line, slot));
        if (box < 0) box = b;
        else if (b != box) sameBox = false;
      }
      if (!sameBox) continue;
      begin(s, Technique::LockedCandidates, Variant::Claiming);
      for (int slot = 0; slot < kSize; ++slot) {
        const int cell = unitCell(boxUnit(box), slot);
        const bool onLine = line < kSize ? rowOf(cell) == line : columnOf(cell) == line - kSize;
        if (!onLine) removeFrom(g, s, cell, bitFor(digit));
      }
      if (!s.removalCount) continue;
      for (int slot = 0; slot < kSize; ++slot)
        if (slots & (1u << slot)) mark(s, unitCell(line, slot), bitFor(digit));
      addUnit(s, line);
      addUnit(s, boxUnit(box));
      s.digits = bitFor(digit);
      return true;
    }
  }
  return false;
}

// --- subsets ---------------------------------------------------------------

bool findNakedSubset(const Grid& g, const int size, const Technique technique, Step& s) {
  for (int unit = 0; unit < kUnits; ++unit) {
    int open[kSize], openCount = 0;
    for (int slot = 0; slot < kSize; ++slot)
      if (isOpen(g, unitCell(unit, slot))) open[openCount++] = unitCell(unit, slot);
    if (openCount <= size) continue;
    int index[4] = {0, 1, 2, 3};
    do {
      Mask spanned = 0;
      bool usable = true;
      for (int i = 0; i < size && usable; ++i) {
        const int count = popcount(g.candidate[open[index[i]]]);
        usable = count >= 2 && count <= size;
        spanned = static_cast<Mask>(spanned | g.candidate[open[index[i]]]);
      }
      if (!usable || popcount(spanned) != size) continue;
      begin(s, technique);
      for (int other = 0; other < openCount; ++other) {
        bool inside = false;
        for (int i = 0; i < size; ++i) inside |= index[i] == other;
        if (!inside) removeFrom(g, s, open[other], spanned);
      }
      if (!s.removalCount) continue;
      for (int i = 0; i < size; ++i) mark(s, open[index[i]], g.candidate[open[index[i]]]);
      addUnit(s, unit);
      s.digits = spanned;
      return true;
    } while (nextCombination(index, size, openCount));
  }
  return false;
}

bool findHiddenSubset(const Grid& g, const int size, const Technique technique, Step& s) {
  for (int unit = 0; unit < kUnits; ++unit) {
    int digits[kSize], digitCount = 0, openCount = 0;
    Mask where[kSize];
    for (int slot = 0; slot < kSize; ++slot) openCount += isOpen(g, unitCell(unit, slot));
    if (openCount <= size) continue;  // a full house is not a subset worth naming
    for (int digit = 1; digit <= kSize; ++digit) {
      if (placedIn(g, unit, digit)) continue;
      const Mask slots = slotsOf(g, unit, digit);
      const int count = popcount(slots);
      if (count < 2 || count > size) continue;
      digits[digitCount] = digit;
      where[digitCount++] = slots;
    }
    if (digitCount < size) continue;
    int index[4] = {0, 1, 2, 3};
    do {
      Mask covered = 0, wanted = 0;
      for (int i = 0; i < size; ++i) {
        covered = static_cast<Mask>(covered | where[index[i]]);
        wanted = static_cast<Mask>(wanted | bitFor(digits[index[i]]));
      }
      if (popcount(covered) != size) continue;
      begin(s, technique);
      for (int slot = 0; slot < kSize; ++slot)
        if (covered & (1u << slot)) removeFrom(g, s, unitCell(unit, slot), static_cast<Mask>(kAllDigits & ~wanted));
      if (!s.removalCount) continue;
      for (int slot = 0; slot < kSize; ++slot) {
        const int cell = unitCell(unit, slot);
        if (covered & (1u << slot)) mark(s, cell, static_cast<Mask>(g.candidate[cell] & wanted));
      }
      addUnit(s, unit);
      s.digits = wanted;
      return true;
    } while (nextCombination(index, size, digitCount));
  }
  return false;
}

// --- fish --------------------------------------------------------------------

bool findFish(const Grid& g, const int size, const Technique technique, Step& s) {
  for (int orientation = 0; orientation < 2; ++orientation) {
    const bool byRow = orientation == 0;
    for (int digit = 1; digit <= kSize; ++digit) {
      int line[kSize], found = 0;
      Mask cross[kSize];
      for (int i = 0; i < kSize; ++i) {
        const int unit = byRow ? rowUnit(i) : columnUnit(i);
        if (placedIn(g, unit, digit)) continue;
        const Mask slots = slotsOf(g, unit, digit);
        const int count = popcount(slots);
        if (count < 2 || count > size) continue;
        line[found] = i;
        cross[found++] = slots;
      }
      if (found < size) continue;
      int index[4] = {0, 1, 2, 3};
      do {
        Mask covered = 0;
        for (int i = 0; i < size; ++i) covered = static_cast<Mask>(covered | cross[index[i]]);
        if (popcount(covered) != size) continue;
        begin(s, technique);
        for (int slot = 0; slot < kSize; ++slot) {
          if (!(covered & (1u << slot))) continue;
          for (int i = 0; i < kSize; ++i) {
            bool base = false;
            for (int k = 0; k < size; ++k) base |= line[index[k]] == i;
            if (!base) removeFrom(g, s, byRow ? cellAt(i, slot) : cellAt(slot, i), bitFor(digit));
          }
        }
        if (!s.removalCount) continue;
        for (int k = 0; k < size; ++k) {
          const int l = line[index[k]];
          addUnit(s, byRow ? rowUnit(l) : columnUnit(l));
          for (int slot = 0; slot < kSize; ++slot)
            if (cross[index[k]] & (1u << slot)) mark(s, byRow ? cellAt(l, slot) : cellAt(slot, l), bitFor(digit));
        }
        s.digits = bitFor(digit);
        return true;
      } while (nextCombination(index, size, found));
    }
  }
  return false;
}

// --- wings -------------------------------------------------------------------

bool findXYWing(const Grid& g, Step& s) {
  for (int pivot = 0; pivot < kCells; ++pivot) {
    if (!isOpen(g, pivot) || popcount(g.candidate[pivot]) != 2) continue;
    const int a = lowestDigit(g.candidate[pivot]);
    const int b = lowestDigit(static_cast<Mask>(g.candidate[pivot] & ~bitFor(a)));
    for (int first = 0; first < kCells; ++first) {
      if (!sees(pivot, first) || !isOpen(g, first) || popcount(g.candidate[first]) != 2) continue;
      const bool hasA = (g.candidate[first] & bitFor(a)) != 0, hasB = (g.candidate[first] & bitFor(b)) != 0;
      if (hasA == hasB) continue;
      const int shared = hasA ? a : b, other = hasA ? b : a;
      const int third = lowestDigit(static_cast<Mask>(g.candidate[first] & ~bitFor(shared)));
      if (third == 0 || third == other) continue;
      const Mask wanted = static_cast<Mask>(bitFor(other) | bitFor(third));
      for (int second = 0; second < kCells; ++second) {
        if (second == first || !sees(pivot, second) || !isOpen(g, second) || g.candidate[second] != wanted) continue;
        begin(s, Technique::XYWing);
        for (int cell = 0; cell < kCells; ++cell) {
          if (cell == pivot || cell == first || cell == second) continue;
          if (sees(cell, first) && sees(cell, second)) removeFrom(g, s, cell, bitFor(third));
        }
        if (!s.removalCount) continue;
        mark(s, pivot, g.candidate[pivot], 0);
        mark(s, first, g.candidate[first], 1);
        mark(s, second, g.candidate[second], 1);
        s.digits = static_cast<Mask>(g.candidate[pivot] | bitFor(third));
        return true;
      }
    }
  }
  return false;
}

bool findXYZWing(const Grid& g, Step& s) {
  for (int pivot = 0; pivot < kCells; ++pivot) {
    if (!isOpen(g, pivot) || popcount(g.candidate[pivot]) != 3) continue;
    const Mask all = g.candidate[pivot];
    for (int first = 0; first < kCells; ++first) {
      if (!sees(pivot, first) || !isOpen(g, first) || popcount(g.candidate[first]) != 2) continue;
      if ((g.candidate[first] & all) != g.candidate[first]) continue;
      for (int second = first + 1; second < kCells; ++second) {
        if (!sees(pivot, second) || !isOpen(g, second) || popcount(g.candidate[second]) != 2) continue;
        if ((g.candidate[second] & all) != g.candidate[second] || g.candidate[second] == g.candidate[first]) continue;
        if ((g.candidate[first] | g.candidate[second]) != all) continue;
        const Mask z = static_cast<Mask>(g.candidate[first] & g.candidate[second]);
        begin(s, Technique::XYZWing);
        for (int cell = 0; cell < kCells; ++cell) {
          if (cell == pivot || cell == first || cell == second) continue;
          if (sees(cell, pivot) && sees(cell, first) && sees(cell, second)) removeFrom(g, s, cell, z);
        }
        if (!s.removalCount) continue;
        mark(s, pivot, all, 0);
        mark(s, first, g.candidate[first], 1);
        mark(s, second, g.candidate[second], 1);
        s.digits = all;
        return true;
      }
    }
  }
  return false;
}

// --- single-digit patterns ------------------------------------------------------

// Two rows (or columns) where the digit has exactly two homes, one end of each
// on a shared crossing line. The other two ends, the roof, hold at least one.
bool findSkyscraper(const Grid& g, Step& s) {
  for (int orientation = 0; orientation < 2; ++orientation) {
    const bool byRow = orientation == 0;
    for (int digit = 1; digit <= kSize; ++digit) {
      const Mask bit = bitFor(digit);
      for (int i = 0; i < kSize; ++i) {
        const Mask a = slotsOf(g, byRow ? rowUnit(i) : columnUnit(i), digit);
        if (popcount(a) != 2) continue;
        for (int j = i + 1; j < kSize; ++j) {
          const Mask b = slotsOf(g, byRow ? rowUnit(j) : columnUnit(j), digit);
          if (popcount(b) != 2 || popcount(static_cast<Mask>(a & b)) != 1) continue;
          const int base = firstSlot(static_cast<Mask>(a & b));
          const int roofA = firstSlot(static_cast<Mask>(a & ~b)), roofB = firstSlot(static_cast<Mask>(b & ~a));
          const auto at = [byRow](const int line, const int slot) { return byRow ? cellAt(line, slot) : cellAt(slot, line); };
          const int baseI = at(i, base), baseJ = at(j, base), topI = at(i, roofA), topJ = at(j, roofB);
          begin(s, Technique::Skyscraper);
          for (int cell = 0; cell < kCells; ++cell) {
            if (cell == baseI || cell == baseJ || cell == topI || cell == topJ) continue;
            if (sees(cell, topI) && sees(cell, topJ)) removeFrom(g, s, cell, bit);
          }
          if (!s.removalCount) continue;
          mark(s, baseI, bit, 0);
          mark(s, baseJ, bit, 0);
          mark(s, topI, bit, 1);
          mark(s, topJ, bit, 1);
          addUnit(s, byRow ? rowUnit(i) : columnUnit(i));
          addUnit(s, byRow ? rowUnit(j) : columnUnit(j));
          s.digits = bit;
          return true;
        }
      }
    }
  }
  return false;
}

// A row and a column where the digit has two homes each, one end of each in
// the same box. Those two cannot both hold it, so one of the far ends does.
bool findKite(const Grid& g, Step& s) {
  for (int digit = 1; digit <= kSize; ++digit) {
    const Mask bit = bitFor(digit);
    for (int row = 0; row < kSize; ++row) {
      const Mask r = slotsOf(g, rowUnit(row), digit);
      if (popcount(r) != 2) continue;
      const int rc[2] = {cellAt(row, firstSlot(r)), cellAt(row, firstSlot(static_cast<Mask>(r & (r - 1))))};
      for (int column = 0; column < kSize; ++column) {
        const Mask c = slotsOf(g, columnUnit(column), digit);
        if (popcount(c) != 2) continue;
        const int cc[2] = {cellAt(firstSlot(c), column), cellAt(firstSlot(static_cast<Mask>(c & (c - 1))), column)};
        for (int x = 0; x < 2; ++x) {
          for (int y = 0; y < 2; ++y) {
            const int inRow = rc[x], inColumn = cc[y], farRow = rc[1 - x], farColumn = cc[1 - y];
            if (inRow == inColumn || boxOf(inRow) != boxOf(inColumn)) continue;
            if (farRow == farColumn || farRow == inColumn || farColumn == inRow) continue;
            if (boxOf(farRow) == boxOf(inRow) || boxOf(farColumn) == boxOf(inRow)) continue;
            begin(s, Technique::TwoStringKite);
            for (int cell = 0; cell < kCells; ++cell) {
              if (cell == inRow || cell == inColumn || cell == farRow || cell == farColumn) continue;
              if (sees(cell, farRow) && sees(cell, farColumn)) removeFrom(g, s, cell, bit);
            }
            if (!s.removalCount) continue;
            mark(s, inRow, bit, 0);
            mark(s, inColumn, bit, 0);
            mark(s, farRow, bit, 1);
            mark(s, farColumn, bit, 1);
            addUnit(s, rowUnit(row));
            addUnit(s, columnUnit(column));
            addUnit(s, boxUnit(boxOf(inRow)));
            s.digits = bit;
            return true;
          }
        }
      }
    }
  }
  return false;
}

// The other home of `digit` when `cell` is one end of a conjugate pair in
// `unit`, else -1.
int partnerIn(const Grid& g, const int unit, const int digit, const int cell) {
  const Mask slots = slotsOf(g, unit, digit);
  if (popcount(slots) != 2) return -1;
  const int a = unitCell(unit, firstSlot(slots)), b = unitCell(unit, firstSlot(static_cast<Mask>(slots & (slots - 1))));
  if (a == cell) return b;
  if (b == cell) return a;
  return -1;
}

bool findColoring(const Grid& g, Step& s) {
  for (int digit = 1; digit <= kSize; ++digit) {
    const Mask bit = bitFor(digit);
    int8_t colour[kCells];
    for (int cell = 0; cell < kCells; ++cell) colour[cell] = -1;
    bool done[kCells] = {};
    for (int start = 0; start < kCells; ++start) {
      if (done[start] || !has(g, start, digit)) continue;
      // Gather the cluster joined to `start` by conjugate pairs, two-coloured.
      int cluster[kCells], size = 0, head = 0;
      bool odd = false;
      colour[start] = 0;
      done[start] = true;
      cluster[size++] = start;
      while (head < size) {
        const int cell = cluster[head++];
        const int units[3] = {rowUnit(rowOf(cell)), columnUnit(columnOf(cell)), boxUnit(boxOf(cell))};
        for (const int unit : units) {
          const int other = partnerIn(g, unit, digit, cell);
          if (other < 0) continue;
          if (colour[other] < 0) {
            colour[other] = static_cast<int8_t>(1 - colour[cell]);
            done[other] = true;
            cluster[size++] = other;
          } else if (colour[other] == colour[cell]) {
            odd = true;
          }
        }
      }
      if (odd || size < 2 || size > Step::kMaxMarks) continue;
      // Wrap: two cells of one colour see each other, so that colour is false.
      for (int i = 0; i < size; ++i) {
        for (int j = i + 1; j < size; ++j) {
          if (colour[cluster[i]] != colour[cluster[j]] || !sees(cluster[i], cluster[j])) continue;
          const int wrong = colour[cluster[i]];
          begin(s, Technique::SimpleColoring, Variant::ColorWrap);
          mark(s, cluster[i], bit, wrong);
          mark(s, cluster[j], bit, wrong);
          for (int k = 0; k < size; ++k) {
            mark(s, cluster[k], bit, colour[cluster[k]]);
            if (colour[cluster[k]] == wrong) removeFrom(g, s, cluster[k], bit);
          }
          s.digits = bit;
          return true;
        }
      }
      // Trap: a cell outside the cluster that sees both colours.
      begin(s, Technique::SimpleColoring, Variant::ColorTrap);
      for (int cell = 0; cell < kCells; ++cell) {
        if (!has(g, cell, digit) || colour[cell] >= 0) continue;
        bool seesZero = false, seesOne = false;
        for (int k = 0; k < size; ++k) {
          if (!sees(cell, cluster[k])) continue;
          (colour[cluster[k]] == 0 ? seesZero : seesOne) = true;
        }
        if (seesZero && seesOne) removeFrom(g, s, cell, bit);
      }
      if (!s.removalCount) continue;
      for (int k = 0; k < size; ++k) mark(s, cluster[k], bit, colour[cluster[k]]);
      s.digits = bit;
      return true;
    }
  }
  return false;
}

bool findWWing(const Grid& g, Step& s) {
  for (int first = 0; first < kCells; ++first) {
    if (!isOpen(g, first) || popcount(g.candidate[first]) != 2) continue;
    const Mask pair = g.candidate[first];
    for (int second = first + 1; second < kCells; ++second) {
      if (!isOpen(g, second) || g.candidate[second] != pair || sees(first, second)) continue;
      for (int pick = 0; pick < 2; ++pick) {
        const int a = pick == 0 ? lowestDigit(pair) : lowestDigit(static_cast<Mask>(pair & (pair - 1)));
        const Mask b = static_cast<Mask>(pair & ~bitFor(a));
        for (int unit = 0; unit < kUnits; ++unit) {
          const Mask slots = slotsOf(g, unit, a);
          if (popcount(slots) != 2) continue;
          const int e1 = unitCell(unit, firstSlot(slots)), e2 = unitCell(unit, firstSlot(static_cast<Mask>(slots & (slots - 1))));
          if (e1 == first || e1 == second || e2 == first || e2 == second) continue;
          const bool straight = sees(e1, first) && sees(e2, second);
          const bool crossed = sees(e1, second) && sees(e2, first);
          if (!straight && !crossed) continue;
          begin(s, Technique::WWing);
          for (int cell = 0; cell < kCells; ++cell) {
            if (cell == first || cell == second) continue;
            if (sees(cell, first) && sees(cell, second)) removeFrom(g, s, cell, b);
          }
          if (!s.removalCount) continue;
          mark(s, first, pair, 0);
          mark(s, second, pair, 0);
          mark(s, straight ? e1 : e2, bitFor(a), 1);
          mark(s, straight ? e2 : e1, bitFor(a), 1);
          addUnit(s, unit);
          s.digits = pair;
          return true;
        }
      }
    }
  }
  return false;
}

// Type 1: three corners of a two-box rectangle hold only {a, b}. If the fourth
// were a or b too, a and b could swap and the puzzle would have two answers.
bool findUniqueRectangle(const Grid& g, Step& s) {
  for (int r1 = 0; r1 < kSize; ++r1) {
    for (int r2 = r1 + 1; r2 < kSize; ++r2) {
      for (int c1 = 0; c1 < kSize; ++c1) {
        for (int c2 = c1 + 1; c2 < kSize; ++c2) {
          const bool sameBand = r1 / kBoxSize == r2 / kBoxSize, sameStack = c1 / kBoxSize == c2 / kBoxSize;
          if (sameBand == sameStack) continue;  // one box, or four
          const int corner[4] = {cellAt(r1, c1), cellAt(r1, c2), cellAt(r2, c1), cellAt(r2, c2)};
          bool open = true;
          for (const int cell : corner) open &= isOpen(g, cell);
          if (!open) continue;
          for (int odd = 0; odd < 4; ++odd) {
            const Mask pair = g.candidate[corner[(odd + 1) % 4]];
            if (popcount(pair) != 2) continue;
            bool three = true;
            for (int k = 0; k < 4; ++k)
              if (k != odd) three &= g.candidate[corner[k]] == pair;
            if (!three || (g.candidate[corner[odd]] & pair) == 0 || popcount(g.candidate[corner[odd]]) < 3) continue;
            begin(s, Technique::UniqueRectangle);
            removeFrom(g, s, corner[odd], pair);
            for (int k = 0; k < 4; ++k) mark(s, corner[k], pair, k == odd ? 1 : 0);
            s.digits = pair;
            return true;
          }
        }
      }
    }
  }
  return false;
}

// --- chains ----------------------------------------------------------------

// Breadth-first from each start, so the chain found is the shortest from it.
// A node is a cell with the digit known on or off; parent links rebuild it.
// The path back from `node`, start first; 0 when longer than a step can mark.
int pathTo(const int16_t* parent, const int node, int16_t* path) {
  int length = 0;
  for (int at = node; at >= 0; at = parent[at]) ++length;
  if (length > Step::kMaxMarks) return 0;
  int k = length;
  for (int at = node; at >= 0; at = parent[at]) path[--k] = static_cast<int16_t>(at);
  return length;
}

bool findXChain(const Grid& g, Step& s) {
  for (int digit = 1; digit <= kSize; ++digit) {
    const Mask bit = bitFor(digit);
    for (int start = 0; start < kCells; ++start) {
      if (!has(g, start, digit)) continue;
      // index = cell * 2 + on
      int16_t parent[kCells * 2];
      for (int16_t& p : parent) p = -2;
      int16_t queue[kCells * 2];
      int head = 0, tail = 0;
      parent[start * 2 + 0] = -1;  // start assumed off
      queue[tail++] = static_cast<int16_t>(start * 2);
      while (head < tail) {
        const int node = queue[head++], cell = node / 2, on = node % 2;
        if (on && cell != start) {
          begin(s, Technique::XChain);
          for (int other = 0; other < kCells; ++other) {
            if (other == start || other == cell) continue;
            if (sees(other, start) && sees(other, cell)) removeFrom(g, s, other, bit);
          }
          int16_t path[Step::kMaxMarks];
          const int length = s.removalCount ? pathTo(parent, node, path) : 0;
          for (int k = 0; k < length; ++k) mark(s, path[k] / 2, bit, path[k] % 2);
          // A cell twice on the path would merge marks and lose an end.
          if (length && s.markCount == length) {
            s.digits = bit;
            return true;
          }
        }
        const auto push = [&](const int next) {
          if (parent[next] != -2) return;
          parent[next] = static_cast<int16_t>(node);
          queue[tail++] = static_cast<int16_t>(next);
        };
        if (!on) {
          // Off here: its conjugate partner in any unit is on.
          const int units[3] = {rowUnit(rowOf(cell)), columnUnit(columnOf(cell)), boxUnit(boxOf(cell))};
          for (const int unit : units) {
            const int other = partnerIn(g, unit, digit, cell);
            if (other >= 0) push(other * 2 + 1);
          }
        } else {
          // On here: every peer holding the digit is off.
          for (int other = 0; other < kCells; ++other)
            if (other != cell && has(g, other, digit) && sees(cell, other)) push(other * 2);
        }
      }
    }
  }
  return false;
}

bool findXYChain(const Grid& g, Step& s) {
  // About 3 KB of search state: on the heap, not the device's main-loop stack.
  std::unique_ptr<int16_t[]> scratch(new (std::nothrow) int16_t[2 * kCells * kSize]);
  if (!scratch) return false;
  for (int start = 0; start < kCells; ++start) {
    if (!isOpen(g, start) || popcount(g.candidate[start]) != 2) continue;
    for (int pick = 0; pick < 2; ++pick) {
      const Mask pair = g.candidate[start];
      const int z = pick == 0 ? lowestDigit(pair) : lowestDigit(static_cast<Mask>(pair & (pair - 1)));
      // index = cell * 9 + (digit known on - 1)
      int16_t* const parent = scratch.get();
      for (int n = 0; n < kCells * kSize; ++n) parent[n] = -2;
      int16_t* const queue = scratch.get() + kCells * kSize;
      int head = 0, tail = 0;
      const int first = start * kSize + (lowestDigit(static_cast<Mask>(pair & ~bitFor(z))) - 1);
      parent[first] = -1;  // start is not z, so it is its other digit
      queue[tail++] = static_cast<int16_t>(first);
      while (head < tail) {
        const int node = queue[head++], cell = node / kSize, on = node % kSize + 1;
        if (on == z && cell != start) {
          begin(s, Technique::XYChain);
          for (int other = 0; other < kCells; ++other) {
            if (other == start || other == cell) continue;
            if (sees(other, start) && sees(other, cell)) removeFrom(g, s, other, bitFor(z));
          }
          int16_t path[Step::kMaxMarks];
          const int length = s.removalCount ? pathTo(parent, node, path) : 0;
          for (int k = 0; k < length; ++k) mark(s, path[k] / kSize, g.candidate[path[k] / kSize], k % 2);
          if (length && s.markCount == length) {
            s.digits = bitFor(z);
            return true;
          }
        }
        // `on` here: a bivalue peer holding it is the other of its pair.
        for (int other = 0; other < kCells; ++other) {
          if (other == cell || !isOpen(g, other) || popcount(g.candidate[other]) != 2) continue;
          if (!(g.candidate[other] & bitFor(on)) || !sees(cell, other)) continue;
          const int next = other * kSize + (lowestDigit(static_cast<Mask>(g.candidate[other] & ~bitFor(on))) - 1);
          if (parent[next] != -2) continue;
          parent[next] = static_cast<int16_t>(node);
          queue[tail++] = static_cast<int16_t>(next);
        }
      }
    }
  }
  return false;
}

bool usable(const Grid& g) {
  bool open = false;
  for (int cell = 0; cell < kCells; ++cell) {
    if (!isOpen(g, cell)) continue;
    open = true;
    if (g.candidate[cell] == 0) return false;
  }
  return open;
}

// --- words -----------------------------------------------------------------

std::string cellName(const int cell) {
  char text[8];
  std::snprintf(text, sizeof(text), "H%dC%d", rowOf(cell) + 1, columnOf(cell) + 1);
  return text;
}

std::string unitName(const int unit) {
  char text[16];
  if (unit < kSize) std::snprintf(text, sizeof(text), "hàng %d", unit + 1);
  else if (unit < 2 * kSize) std::snprintf(text, sizeof(text), "cột %d", unit - kSize + 1);
  else std::snprintf(text, sizeof(text), "khối %d", unit - 2 * kSize + 1);
  return text;
}

std::string joinWords(const std::string* items, const int count) {
  std::string out;
  for (int i = 0; i < count; ++i) {
    if (i) out += i == count - 1 ? " và " : ", ";
    out += items[i];
  }
  return out;
}

std::string countWord(const int n) {
  static const char* const kWords[] = {"không", "một", "hai", "ba", "bốn", "năm", "sáu", "bảy", "tám", "chín"};
  return n >= 0 && n <= 9 ? kWords[n] : std::to_string(n);
}

std::string digitsText(const Mask mask) {
  std::string items[kSize];
  int count = 0;
  for (int digit = 1; digit <= kSize; ++digit)
    if (mask & bitFor(digit)) items[count++] = std::to_string(digit);
  return joinWords(items, count);
}

std::string cellsText(const int* cells, const int count) {
  std::string items[Step::kMaxMarks];
  const int shown = count < Step::kMaxMarks ? count : Step::kMaxMarks;
  for (int i = 0; i < shown; ++i) items[i] = cellName(cells[i]);
  return joinWords(items, shown);
}

std::string markedCells(const Step& s, const int from, const int to, const int group = -1) {
  int cells[Step::kMaxMarks], count = 0;
  for (int i = from; i < to && i < s.markCount; ++i)
    if (group < 0 || s.marks[i].group == group) cells[count++] = s.marks[i].cell;
  return cellsText(cells, count);
}

std::string unitsText(const Step& s) {
  std::string items[Step::kMaxUnits];
  int count = 0;
  for (const int8_t unit : s.units)
    if (unit >= 0) items[count++] = unitName(unit);
  return joinWords(items, count);
}

// "Xoá 4 khỏi H1C2 và H5C2." or, when the digits differ by cell,
// "Xoá 3 khỏi H1C2; 3 và 7 khỏi H1C5." Long lists are cut.
std::string removalsText(const Step& s) {
  if (!s.removalCount) return {};
  bool same = true;
  for (int i = 1; i < s.removalCount; ++i) same &= s.removals[i].digits == s.removals[0].digits;
  constexpr int kShown = 6;
  const bool cut = s.removalCount > kShown;
  const int shown = cut ? kShown - 1 : s.removalCount;
  const std::string more = cut ? std::to_string(s.removalCount - shown) + " ô khác" : "";
  std::string out = "Xoá ";
  if (same) {
    std::string items[kShown];
    for (int i = 0; i < shown; ++i) items[i] = cellName(s.removals[i].cell);
    if (cut) items[shown] = more;
    out += digitsText(s.removals[0].digits) + " khỏi " + joinWords(items, cut ? shown + 1 : shown);
  } else {
    for (int i = 0; i < shown; ++i) {
      if (i) out += "; ";
      out += digitsText(s.removals[i].digits) + " khỏi " + cellName(s.removals[i].cell);
    }
    if (cut) out += "; và ở " + more;
  }
  return out + ".";
}

// Rows or columns, named by the axis the marks share, e.g. the fish's cover.
std::string crossLines(const Step& s, const bool baseIsRow) {
  bool seen[kSize] = {};
  std::string items[kSize];
  int count = 0;
  for (int i = 0; i < s.markCount; ++i) {
    const int line = baseIsRow ? columnOf(s.marks[i].cell) : rowOf(s.marks[i].cell);
    if (seen[line]) continue;
    seen[line] = true;
  }
  for (int line = 0; line < kSize; ++line)
    if (seen[line]) items[count++] = unitName(baseIsRow ? columnUnit(line) : rowUnit(line));
  return joinWords(items, count);
}

}  // namespace

bool findStepOf(const Grid& grid, const Technique technique, Step& out) {
  Step s;
  bool found = false;
  switch (technique) {
    case Technique::None:
      return false;
    case Technique::NakedSingle:
      found = findNakedSingle(grid, s);
      break;
    case Technique::HiddenSingle:
      found = findHiddenSingle(grid, s);
      break;
    case Technique::LockedCandidates:
      found = findLocked(grid, s);
      break;
    case Technique::NakedPair:
      found = findNakedSubset(grid, 2, technique, s);
      break;
    case Technique::HiddenPair:
      found = findHiddenSubset(grid, 2, technique, s);
      break;
    case Technique::NakedTriple:
      found = findNakedSubset(grid, 3, technique, s);
      break;
    case Technique::HiddenTriple:
      found = findHiddenSubset(grid, 3, technique, s);
      break;
    case Technique::XWing:
      found = findFish(grid, 2, technique, s);
      break;
    case Technique::XYWing:
      found = findXYWing(grid, s);
      break;
    case Technique::Swordfish:
      found = findFish(grid, 3, technique, s);
      break;
    case Technique::NakedQuad:
      found = findNakedSubset(grid, 4, technique, s);
      break;
    case Technique::HiddenQuad:
      found = findHiddenSubset(grid, 4, technique, s);
      break;
    case Technique::Skyscraper:
      found = findSkyscraper(grid, s);
      break;
    case Technique::TwoStringKite:
      found = findKite(grid, s);
      break;
    case Technique::SimpleColoring:
      found = findColoring(grid, s);
      break;
    case Technique::XYZWing:
      found = findXYZWing(grid, s);
      break;
    case Technique::WWing:
      found = findWWing(grid, s);
      break;
    case Technique::Jellyfish:
      found = findFish(grid, 4, technique, s);
      break;
    case Technique::UniqueRectangle:
      found = findUniqueRectangle(grid, s);
      break;
    case Technique::XChain:
      found = findXChain(grid, s);
      break;
    case Technique::XYChain:
      found = findXYChain(grid, s);
      break;
  }
  if (found) out = s;
  return found;
}

bool findStep(const Grid& grid, const Technique ceiling, Step& out) {
  if (!usable(grid)) return false;
  for (int rung = 1; rung <= static_cast<int>(ceiling) && rung < kTechniqueCount; ++rung)
    if (findStepOf(grid, static_cast<Technique>(rung), out)) return true;
  return false;
}

bool applyStep(Grid& grid, const Step& step) {
  if (step.places()) return assign(grid, step.placeCell, step.placeDigit);
  bool ok = true;
  for (int i = 0; i < step.removalCount; ++i) {
    const int cell = step.removals[i].cell;
    if (grid.value[cell] != 0) continue;
    grid.candidate[cell] = static_cast<Mask>(grid.candidate[cell] & ~step.removals[i].digits);
    if (grid.candidate[cell] == 0) ok = false;
  }
  return ok;
}

Technique hardestTechnique() { return Technique::XYChain; }

const char* techniqueTitle(const Technique technique) {
  switch (technique) {
    case Technique::None:
      return "Chưa có";
    case Technique::NakedSingle:
      return "Số duy nhất của ô (Naked Single)";
    case Technique::HiddenSingle:
      return "Ô duy nhất của số (Hidden Single)";
    case Technique::LockedCandidates:
      return "Ứng viên khoá (Locked Candidates)";
    case Technique::NakedPair:
      return "Cặp lộ (Naked Pair)";
    case Technique::HiddenPair:
      return "Cặp ẩn (Hidden Pair)";
    case Technique::NakedTriple:
      return "Bộ ba lộ (Naked Triple)";
    case Technique::HiddenTriple:
      return "Bộ ba ẩn (Hidden Triple)";
    case Technique::XWing:
      return "Cánh X (X-Wing)";
    case Technique::XYWing:
      return "Cánh XY (XY-Wing)";
    case Technique::Swordfish:
      return "Cá kiếm (Swordfish)";
    case Technique::NakedQuad:
      return "Bộ bốn lộ (Naked Quad)";
    case Technique::HiddenQuad:
      return "Bộ bốn ẩn (Hidden Quad)";
    case Technique::Skyscraper:
      return "Toà nhà chọc trời (Skyscraper)";
    case Technique::TwoStringKite:
      return "Diều hai dây (2-String Kite)";
    case Technique::SimpleColoring:
      return "Tô màu đơn (Simple Coloring)";
    case Technique::XYZWing:
      return "Cánh XYZ (XYZ-Wing)";
    case Technique::WWing:
      return "Cánh W (W-Wing)";
    case Technique::Jellyfish:
      return "Sứa (Jellyfish)";
    case Technique::UniqueRectangle:
      return "Chữ nhật duy nhất (Unique Rectangle)";
    case Technique::XChain:
      return "Chuỗi X (X-Chain)";
    case Technique::XYChain:
      return "Chuỗi XY (XY-Chain)";
  }
  return "Chưa có";
}

std::string explainStep(const Step& s) {
  const std::string removal = removalsText(s);
  const std::string digit = digitsText(s.digits);
  switch (s.technique) {
    case Technique::None:
      return {};
    case Technique::NakedSingle:
      return "Ô " + cellName(s.placeCell) + " chỉ còn một ứng viên là " + std::to_string(s.placeDigit) +
             ": mọi số khác đã có mặt trong hàng, cột hoặc khối của nó. Điền " + std::to_string(s.placeDigit) +
             " vào " + cellName(s.placeCell) + ".";
    case Technique::HiddenSingle: {
      const std::string where = s.units[0] >= 0 ? unitName(s.units[0]) : "đơn vị này";
      return "Trong " + where + ", số " + std::to_string(s.placeDigit) + " chỉ còn đặt được ở ô " +
             cellName(s.placeCell) + ": các ô trống khác đều đã thấy số " + std::to_string(s.placeDigit) +
             ". Điền " + std::to_string(s.placeDigit) + " vào " + cellName(s.placeCell) + ".";
    }
    case Technique::LockedCandidates: {
      const std::string first = unitName(s.units[0]), second = unitName(s.units[1]);
      if (s.variant == Variant::Pointing)
        return "Trong " + first + ", số " + digit + " chỉ nằm ở " + markedCells(s, 0, s.markCount) + ", cùng trên " +
               second + ". Dù đặt ở ô nào, số " + digit + " của " + second + " cũng nằm trong " + first +
               ". " + removal;
      return "Trên " + first + ", số " + digit + " chỉ nằm ở " + markedCells(s, 0, s.markCount) + ", cùng trong " +
             second + ". Vậy số " + digit + " của " + second + " phải nằm trên " + first +
             ", không thể ở ô khác của khối. " + removal;
    }
    case Technique::NakedPair:
    case Technique::NakedTriple:
    case Technique::NakedQuad: {
      const std::string count = countWord(s.markCount);
      return "Trong " + unitsText(s) + ", " + count + " ô " + markedCells(s, 0, s.markCount) +
             " chỉ chứa các ứng viên " + digit + ". Các số này phải lấp đúng " + count +
             " ô đó, nên các ô khác của " + unitsText(s) + " không thể chứa chúng. " + removal;
    }
    case Technique::HiddenPair:
    case Technique::HiddenTriple:
    case Technique::HiddenQuad: {
      const std::string count = countWord(s.markCount);
      return "Trong " + unitsText(s) + ", các số " + digit + " chỉ có thể nằm ở " + count + " ô " +
             markedCells(s, 0, s.markCount) + ". Vậy " + count + " ô này dành riêng cho " + count +
             " số đó, mọi ứng viên khác trong chúng đều sai. " + removal;
    }
    case Technique::XWing:
    case Technique::Swordfish:
    case Technique::Jellyfish: {
      const bool baseIsRow = s.units[0] >= 0 && s.units[0] < kSize;
      return "Trên " + unitsText(s) + ", số " + digit + " chỉ nằm trong " + crossLines(s, baseIsRow) +
             ". Mỗi " + (baseIsRow ? "hàng" : "cột") + " cần một số " + digit + ", nên các số " + digit +
             " ấy chiếm hết những " + (baseIsRow ? "cột" : "hàng") + " này. " + removal;
    }
    case Technique::XYWing:
      return "Ô trục " + cellName(s.marks[0].cell) + " có " + digitsText(s.marks[0].digits) + "; hai cánh " +
             cellName(s.marks[1].cell) + " (" + digitsText(s.marks[1].digits) + ") và " + cellName(s.marks[2].cell) +
             " (" + digitsText(s.marks[2].digits) + ") đều thấy trục. Trục là số nào thì một cánh cũng thành " +
             digitsText(s.removals[0].digits) + ", nên ô thấy cả hai cánh không thể là số đó. " + removal;
    case Technique::XYZWing:
      return "Ô trục " + cellName(s.marks[0].cell) + " có " + digitsText(s.marks[0].digits) + "; hai cánh " +
             cellName(s.marks[1].cell) + " (" + digitsText(s.marks[1].digits) + ") và " + cellName(s.marks[2].cell) +
             " (" + digitsText(s.marks[2].digits) + "). Dù trục là số nào, số " + digitsText(s.removals[0].digits) +
             " cũng nằm ở trục hoặc một cánh, nên ô thấy cả ba ô không thể là nó. " + removal;
    case Technique::Skyscraper:
      return "Số " + digit + " trên " + unitsText(s) + " chỉ có hai chỗ, và hai chân " + markedCells(s, 0, 2) +
             " cùng " +
             (rowOf(s.marks[0].cell) == rowOf(s.marks[1].cell) ? unitName(rowUnit(rowOf(s.marks[0].cell)))
                                                               : unitName(columnUnit(columnOf(s.marks[0].cell)))) +
             " nên không thể cùng là " + digit + ". Vậy ít nhất một trong hai đỉnh " +
             markedCells(s, 2, 4) + " là " + digit + ". " + removal;
    case Technique::TwoStringKite:
      return "Số " + digit + " trên " + unitName(s.units[0]) + " và trên " + unitName(s.units[1]) +
             " đều chỉ có hai chỗ. Hai đầu " + markedCells(s, 0, 2) + " cùng " + unitName(s.units[2]) +
             " nên không thể cùng là " + digit + ", vậy một trong hai đầu xa " + markedCells(s, 2, 4) + " là " +
             digit + ". " + removal;
    case Technique::SimpleColoring:
      if (s.variant == Variant::ColorWrap)
        return "Tô hai màu xen kẽ theo các cặp chỉ-hai-chỗ của số " + digit +
               ": đúng một màu là thật. Hai ô cùng màu " + markedCells(s, 0, 2) +
               " lại thấy nhau nên màu ấy sai. " + removal;
      return "Tô hai màu xen kẽ theo các cặp chỉ-hai-chỗ của số " + digit +
             ": đúng một màu là thật. Ô thấy cả hai màu thì dù màu nào đúng cũng không thể là " + digit + ". " +
             removal;
    case Technique::WWing:
      return "Hai ô " + markedCells(s, 0, 2) + " cùng chỉ có " + digitsText(s.marks[0].digits) + ". Trong " +
             unitsText(s) + ", số " + digitsText(s.marks[2].digits) + " chỉ ở " + markedCells(s, 2, 4) +
             ", mỗi ô thấy một ô kia, nên hai ô không thể cùng là " + digitsText(s.marks[2].digits) +
             " — một ô phải là " + digitsText(static_cast<Mask>(s.marks[0].digits & ~s.marks[2].digits)) + ". " +
             removal;
    case Technique::UniqueRectangle:
      return "Bốn ô " + markedCells(s, 0, s.markCount) + " tạo hình chữ nhật trên hai khối, ba ô chỉ có " + digit +
             ". Nếu ô còn lại cũng là " + digitsText(s.digits & static_cast<Mask>(s.digits & -s.digits)) + " hoặc " +
             digitsText(static_cast<Mask>(s.digits & (s.digits - 1))) +
             " thì hai số có thể đổi chỗ cho nhau và đề có hai lời giải, điều đề hợp lệ không cho phép. " +
             removal;
    case Technique::XChain:
      return "Chuỗi số " + digit + " qua " + countWord(s.markCount) +
             " ô, xen kẽ liên kết mạnh (chỉ hai chỗ trong một đơn vị) và yếu. Nếu " + cellName(s.marks[0].cell) +
             " không phải " + digit + " thì " + cellName(s.marks[s.markCount - 1].cell) +
             " phải là " + digit + ", nên một trong hai đầu là " + digit + ". " + removal;
    case Technique::XYChain:
      return "Chuỗi " + countWord(s.markCount) + " ô hai ứng viên từ " + cellName(s.marks[0].cell) + " đến " +
             cellName(s.marks[s.markCount - 1].cell) + ", ô kề nhau thấy nhau và chung một số. Nếu đầu chuỗi không phải " +
             digit + " thì chuỗi đổ tới cuối và ô cuối là " + digit + ". " + removal;
  }
  return {};
}

}  // namespace sudoku
