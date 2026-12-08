#pragma once

#include <memory>

#include "../../activities/Activity.h"
#include "TienLenScreens.h"

// Tiến lên miền Nam against three opponents. Upright, like Solitaire.
class TienLenActivity final : public Activity {
 public:
  TienLenActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("TienLen", renderer, mappedInput) {}
  static std::unique_ptr<Activity> create(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class View : uint8_t { Menu, Board, Result, Rules };
  void press(int button);
  void opponents();
  void startHand();  // after a deal
  void afterPlay();
  void save() const;
  bool load();

  tienlen::Game game{};
  tienlen::Cards picked = 0;
  View view = View::Menu;
  bool playing = false;  // a session exists
  bool expert = false;
  bool askReset = false;
  bool hintPass = false;
  bool ready = false;
  bool flash = false;
  uint32_t movedAt = 0;
  toybox::Interactions interactions;
};
