#pragma once

#include <HalMemory.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "../../activities/Activity.h"
#include "../ui/ToyboxScreen.h"
#include "GameBoyCore.h"

// Plays the Game Boy cartridges in /GameBoy. The machine runs on its own task at
// its own speed; the panel shows the newest picture each time it is ready for one.
class GameBoyActivity final : public Activity {
 public:
  GameBoyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("GameBoy", renderer, mappedInput) {}
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void prepareForChild() override;
  void prepareForSleep() override;
  void loop() override;
  void render(RenderLock&&) override;
  // Full CPU speed while a game runs; loop() paces itself.
  bool skipLoopDelay() override { return view == View::Play; }

 private:
  enum class View : uint8_t { List, Paused, Play };
  enum class Slot : uint8_t { Empty, Full, Painting };
  struct Free {
    void operator()(uint8_t* p) const { free(p); }
  };

  void press(int button);
  void play();
  void pause();
  bool open(const std::string& name);
  void close();
  void run();   // start the machine's task
  void stop();  // and wait until it has ended
  void machineLoop();
  void save();
  bool loadState();
  void buildList(toybox::Screen& screen);
  void buildPaused(toybox::Screen& screen);
  void drawPad(toybox::Screen& screen);

  View view = View::List;
  std::vector<std::string> games;
  int page = 0;
  bool askRestart = false;
  const char* message = nullptr;

  std::string game;  // file name without its extension
  HalMemory::PsramBuffer rom, ram, pictures;
  std::unique_ptr<uint8_t, Free> machine;
  GbCart cart{};
  uint8_t* shown = nullptr;  // the picture handed to the panel

  std::atomic<bool> running{false}, stopping{false}, crashed{false};
  std::atomic<Slot> slot{Slot::Empty};
  std::atomic<uint8_t> held{0}, tapped{0};
  std::atomic<bool> pictureOnly{false};  // the pad is already on the panel
  std::atomic<bool> stale{true};         // the whole screen must be drawn first
  bool settle = false;
  bool ghosts = false;  // quick paints since the last full-strength one
  uint32_t quickPaints = 0, paintedAt = 0;
  // Measured for the pause screen.
  std::atomic<uint32_t> frames{0}, busyMicros{0}, paints{0}, paintMillis{0};

  bool ready = false;
  toybox::Interactions interactions;
};
