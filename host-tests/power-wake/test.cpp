#include <cstdio>
#include <initializer_list>

#include "apps_local/power/PowerButtonPolicy.h"
#include "apps_local/power/PowerWakePolicy.h"
#include "apps_local/power/SleepKeys.h"
#include "util/EdgeLightGesture.h"

namespace {
int checks = 0;
int failures = 0;
void check(const bool ok, const char* description) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("FAIL: %s\n", description);
  }
}
}  // namespace

int main() {
  using namespace powermenu;
  check(configuredAction(ButtonAction::None, 2, 0) == PressAction::Ignore, "idle does not trigger a power assignment");
  check(configuredAction(ButtonAction::ShortPress, 2, 0) == PressAction::ToggleLight, "short press can toggle light");
  check(configuredAction(ButtonAction::LongPress, 2, 0) == PressAction::Sleep, "long press can suspend directly");
  check(configuredAction(ButtonAction::ShortPress, 255, 255) == PressAction::Sleep,
        "invalid short action stays recoverable");
  check(configuredAction(ButtonAction::LongPress, 255, 255) == PressAction::Menu,
        "invalid hold action opens power menu");
  for (const auto width : {480, 800}) {
    const int height = width == 480 ? 800 : 480;
    const auto leftUp = edgelight::classify(6, 300, 12, 100, width, height, 1, 2);
    const auto rightDown = edgelight::classify(width - 6, 100, width - 12, 300, width, height, 1, 2);
    check(leftUp.action == edgelight::Action::Brightness && leftUp.step == 10, "left upward gesture raises brightness");
    check(rightDown.action == edgelight::Action::Warmth && rightDown.step == -10,
          "right downward gesture lowers warmth");
    check(edgelight::classify(width / 2, 300, width / 2, 100, width, height, 1, 2).action == edgelight::Action::None,
          "middle swipe remains owned by the activity");
    check(edgelight::classify(6, 100, width / 2, 105, width, height, 1, 2).action == edgelight::Action::None,
          "horizontal edge-back swipe remains available");
    check(edgelight::classify(6, 300, 12, 100, width, height, 0, 0).action == edgelight::Action::None,
          "edge shortcuts default to disabled");
    check(edgelight::classify(6, 300, 12, 280, width, height, 1, 2).action == edgelight::Action::None,
          "tap slop does not adjust the light");
  }
  check(acceptsWake(WakeMode::ShortPress, false), "released short wake is accepted");
  check(acceptsWake(WakeMode::ShortPress, true), "holding Power also wakes in short mode");
  check(!acceptsWake(WakeMode::LongPress, false), "released short wake is rejected in hold mode");
  check(acceptsWake(WakeMode::LongPress, true), "verified hold wakes in hold mode");
  check(acceptsWake(static_cast<WakeMode>(255), false), "invalid mode cannot lock out a short wake");

  for (const auto mode : {WakeMode::ShortPress, WakeMode::LongPress}) {
    if (!acceptsWake(mode, true)) continue;
    ButtonPolicy policy;
    check(policy.update(true, false, 5000, false) == ButtonAction::None, "wake hold during boot is ignored");
    check(policy.update(true, false, 6000, true) == ButtonAction::None, "inherited wake hold cannot open menu");
    check(policy.update(false, true, 6000, true) == ButtonAction::None, "wake release cannot suspend");
    check(policy.update(true, false, 20, true) == ButtonAction::None, "new short press starts a gesture");
    check(policy.update(false, true, 80, true) == ButtonAction::ShortPress, "next short press still suspends");
    check(policy.update(true, false, 700, true) == ButtonAction::LongPress, "new hold still opens power menu");
    check(policy.update(false, true, 800, true) == ButtonAction::None, "menu hold release cannot suspend");
  }

  {
    using namespace sleepkeys;
    // Runs a key trace: `downs` lists [from, to) spans in ms when the key is down,
    // sampled every 5 ms from 0, up to 3 s. Returns the gesture, and whether it held at start.
    struct Span {
      uint32_t from, to;
    };
    const auto run = [](std::initializer_list<Span> downs, uint32_t& at, bool& held) {
      Reader r;
      for (uint32_t t = 0; t < 3000; t += 5) {
        bool down = false;
        for (const auto& s : downs)
          if (t >= s.from && t < s.to) down = true;
        Gesture g;
        if (r.update(t, down, g)) {
          at = t;
          held = r.heldAtStart(t);
          return static_cast<int>(g);
        }
      }
      return -1;
    };
    uint32_t at = 0;
    bool held = false;
    check(run({}, at, held) == int(Gesture::Press) && at >= kDoubleMs && !held, "released at first look: a press");
    check(run({{0, 60}}, at, held) == int(Gesture::Press) && held, "a press still down at first look");
    check(run({{0, 2000}}, at, held) == int(Gesture::Hold) && at >= kHoldMs && at < kHoldMs + 20 && held,
          "held through kHoldMs: a hold, decided at once");
    check(run({{0, 400}}, at, held) == int(Gesture::Press), "shorter than a hold: a press");
    check(run({{200, 260}}, at, held) == int(Gesture::Double) && at < 230, "released, then down again: a double");
    check(run({{0, 80}, {250, 320}}, at, held) == int(Gesture::Double) && held, "down, up, down: a double");
    check(run({{0, 80}, {600, 700}}, at, held) == int(Gesture::Press), "second press too late: a press");
    check(run({{0, 3}, {6, 9}}, at, held) == int(Gesture::Press) && !held, "a 3 ms bounce is not a press");
    check(run({{0, 80}, {200, 203}}, at, held) == int(Gesture::Press), "a bounce after release is not a double");

    Config c;
    check(!powerNeedsGesture(c) && !sideArmed(c), "defaults: power wakes as before, side key not armed");
    check(actionFor(c, Key::Power, Gesture::Hold) == Action::Wake, "default power hold wakes");
    check(actionFor(c, Key::Side, Gesture::Press) == Action::Nothing, "default side press does nothing");
    c.side[int(Gesture::Double)] = uint8_t(Action::Light);
    check(sideArmed(c) && !powerNeedsGesture(c), "one side gesture arms the side key only");
    c.power[int(Gesture::Hold)] = uint8_t(Action::RefreshToday);
    check(powerNeedsGesture(c), "a power gesture other than wake needs telling apart");
    c.power[0] = 200;
    check(actionFor(c, Key::Power, Gesture::Press) == Action::Wake, "a bad stored action falls back to wake");
    check(shelfTitle(App::Discord) != nullptr && shelfTitle(App::Home) == nullptr &&
              shelfTitle(App::ContinueReading) == nullptr,
          "only shelf apps open through a title");
  }

  std::printf("power-wake: %d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
