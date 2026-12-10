#pragma once

// Kakuro on the device: a front door, the board, the result. Puzzles are made
// here, one try per loop pass, so the screen keeps saying what it is doing.

#include <memory>

#include "../../activities/Activity.h"
#include "../ui/ToyboxScreen.h"
#include "KakuroGame.h"

class KakuroActivity final : public Activity {
 public:
  KakuroActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Kakuro", renderer, mappedInput) {}
  ~KakuroActivity() override = default;

  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool handleHomeGesture() override;

 private:
  enum class Screen : uint8_t { Menu, HowTo, Board, Result };

  void goTo(Screen next);
  void beginGame();
  void loadState();
  void saveState();
  void tickClock();
  void pressCell(int cell);
  void pressKey(int digit);
  void finishIfSolved();
  uint32_t surfaceMeaning() const override;

  Screen screen = Screen::Menu;
  kakuro::Level menuLevel = kakuro::Level::Easy;
  kakuro::Record record{};
  bool hasGame = false;
  bool resultRecorded = false;
  bool newBest = false;
  int selected = kakuro::kNoCell;
  bool notesMode = false;
  const char* notice = nullptr;

  bool generating = false;
  bool generateDeferred = false;
  uint32_t rng = 1;
  unsigned long lastTickMs = 0;
  unsigned long lastPaintMs = 0;

  toybox::Interactions interactions;
  bool interactionsReady = false;

  // Last, about 3.5 KB: the game, the puzzle being made, solver scratch.
  kakuro::Game game{};
  kakuro::Puzzle making{};
  kakuro::Workspace work{};
};
