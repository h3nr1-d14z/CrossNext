#pragma once

#include <cstdint>

// What the X4 Pro's power key and the side key next to it (GPIO7) do while the
// reader is asleep. Pure, so host-tests/power-wake covers it; main.cpp reads
// the pins and runs the actions.
//
// A wake from deep sleep is a chip reset, and the first moment the firmware can
// look at a key is some time after the press began (ROM, bootloader, the app
// start-up: logged as "first look" on every gesture wake). So every gesture is
// measured from that first look, not from the press:
//   * hold:   still down at the first look, and for kHoldMs after it;
//   * double: let go, then down again within kDoubleMs;
//   * press:  anything else.
// A second press that lands and lifts entirely inside the start-up is never
// seen, and that double reads as a press. Pressing twice at a relaxed pace
// (a third to half a second apart) is what makes it reliable.
namespace sleepkeys {

enum class Action : uint8_t {
  Wake = 0,      // the ordinary wake, into the menus (power's default)
  Nothing,       // straight back to sleep (the side key's default)
  RefreshToday,  // fetch and redraw the Today sleep screen
  Light,         // frontlight on, staying asleep on screen; the same again turns it off
  NextPage,      // the Today sleep screen's next page of tasks and events
  OpenApp,       // wake straight into the chosen app
  Count
};

enum class Gesture : uint8_t { Press = 0, Double, Hold };
constexpr int kGestures = 3;

enum class Key : uint8_t { Power = 0, Side };

// Where "Open an app" goes. Persisted by index: append only.
enum class App : uint8_t { Home = 0, ContinueReading, Discord, Sudoku, ToDo, Notes, Comics, Calendar, Count };

// The shelf title an app opens through, or nullptr for the two that are not
// shelf items.
constexpr const char* shelfTitle(const App app) {
  switch (app) {
    case App::Discord:
      return "DISCORD";
    case App::Sudoku:
      return "SUDOKU";
    case App::ToDo:
      return "TO DO LIST";
    case App::Notes:
      return "NOTES";
    case App::Comics:
      return "COMICS";
    case App::Calendar:
      return "CALENDAR";
    default:
      return nullptr;
  }
}

// The mapping, as kept across deep sleep (RTC memory) and in the settings.
struct Config {
  uint8_t power[kGestures] = {0, 0, 0};  // Action per Gesture
  uint8_t side[kGestures] = {1, 1, 1};
  uint8_t app = 0;
};

constexpr Action sanitize(const uint8_t raw, const Action fallback) {
  return raw < static_cast<uint8_t>(Action::Count) ? static_cast<Action>(raw) : fallback;
}

constexpr Action actionFor(const Config& c, const Key key, const Gesture g) {
  const int i = static_cast<int>(g);
  return key == Key::Power ? sanitize(c.power[i], Action::Wake) : sanitize(c.side[i], Action::Nothing);
}

// Power needs telling apart only when some gesture is not a plain wake; left
// alone it wakes exactly as it always has, with no waiting.
constexpr bool powerNeedsGesture(const Config& c) {
  for (int g = 0; g < kGestures; ++g)
    if (actionFor(c, Key::Power, static_cast<Gesture>(g)) != Action::Wake) return true;
  return false;
}

// The side key is armed as a wake source only when it does something.
constexpr bool sideArmed(const Config& c) {
  for (int g = 0; g < kGestures; ++g)
    if (actionFor(c, Key::Side, static_cast<Gesture>(g)) != Action::Nothing) return true;
  return false;
}

constexpr uint32_t kHoldMs = 500;
constexpr uint32_t kDoubleMs = 400;
constexpr uint32_t kStableMs = 8;  // a level must last this long to count

// Fed the key's level every few milliseconds from the first look on; says
// which gesture it was as soon as that is known.
class Reader {
 public:
  void start(const uint32_t now, const bool down) {
    begun_ = true;
    startedDown_ = down;
    level_ = down;
    pending_ = down;
    pendingSince_ = now;
    downSince_ = now;
    state_ = down ? State::FirstDown : State::Released;
    releasedAt_ = now;
    downTime_ = 0;
  }

  // True once decided; `out` is then the gesture.
  bool update(const uint32_t now, const bool down, Gesture& out) {
    if (!begun_) start(now, down);
    // Debounce: a level counts once it has held for kStableMs.
    if (down != pending_) {
      pending_ = down;
      pendingSince_ = now;
    }
    if (pending_ != level_ && now - pendingSince_ >= kStableMs) {
      level_ = pending_;
      if (level_) {
        downSince_ = pendingSince_;
      } else {
        releasedAt_ = pendingSince_;
        if (state_ == State::FirstDown) downTime_ = releasedAt_ - downSince_;
      }
      if (state_ == State::FirstDown && !level_) state_ = State::Released;
      else if (state_ == State::Released && level_) {
        out = Gesture::Double;
        return true;
      }
    }
    if (state_ == State::FirstDown && level_ && now - downSince_ >= kHoldMs) {
      out = Gesture::Hold;
      return true;
    }
    if (state_ == State::Released && !level_ && now - releasedAt_ >= kDoubleMs) {
      out = Gesture::Press;
      return true;
    }
    return false;
  }

  // Down at the first look and still down kStableMs later: what the old
  // "long press to wake" check asked for.
  bool heldAtStart(const uint32_t now) const {
    if (!startedDown_) return false;
    if (state_ == State::FirstDown) return level_ && now - downSince_ >= kStableMs;
    return downTime_ >= kStableMs;
  }

 private:
  enum class State : uint8_t { FirstDown, Released };
  bool begun_ = false;
  bool startedDown_ = false;
  bool level_ = false, pending_ = false;
  uint32_t pendingSince_ = 0, downSince_ = 0, releasedAt_ = 0, downTime_ = 0;
  State state_ = State::Released;
};

}  // namespace sleepkeys
