#pragma once
// The strategy guide: one entry per technique (and per variant players learn
// apart), easiest first, in Vietnamese. Each carries a real puzzle that needs
// it, so the guide can show it happening on a board and the player can practise
// on the same puzzle.

#include "SudokuSteps.h"

namespace sudoku {

struct Strategy {
  Technique technique;
  Variant variant;
  const char* title;    // "Cánh X (X-Wing)"
  const char* summary;  // one line for the list
  const char* body;     // the lesson: when to look, how it works, what to remove; '\n' between paragraphs
  const char* puzzle;   // 81 chars, '0' or '.' for empty; solving it cheapest-first reaches this technique
};

int strategyCount();
const Strategy& strategyAt(int index);
// The entry for a technique, or the first one for it; -1 when there is none.
int strategyIndexFor(Technique technique, Variant variant);

// Runs the entry's puzzle cheapest-first until the first step of this
// technique (and variant, unless Plain): `before` is the position just before
// it, candidates included. False if the puzzle never needs it.
bool exampleFor(const Strategy& strategy, Grid& before, Step& step);

}  // namespace sudoku
