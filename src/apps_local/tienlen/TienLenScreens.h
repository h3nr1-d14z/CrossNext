#pragma once

#include "../ui/ToyboxScreen.h"
#include "TienLenCore.h"

namespace tienlenui {
namespace fui = freeink::ui;

enum : fui::ActionId { ActionCard = 1, ActionButton = 2 };
enum Button : int { Pass, Hint, Play, Resume, Reset, Level, Rules, NextHand, ToMenu };

struct Board {
  const tienlen::Game* game = nullptr;
  tienlen::Cards picked = 0;
  int chop = 0;  // points at stake in the chop on the table
  bool hintPass = false;
};

void buildMenu(toybox::Screen&, const tienlen::Game&, bool playing, bool expert, bool askReset);
void buildBoard(toybox::Screen&, const Board&);
void buildResult(toybox::Screen&, const tienlen::Game&);
void buildRules(toybox::Screen&);

}  // namespace tienlenui
