#pragma once
#include <cstdint>

// The sleep keys' gesture, read by a deep-sleep wake stub: code in RTC memory
// that the ROM runs the moment the chip wakes, before the bootloader and the
// app. By the time the app could look, a double press is long over (1.23.0
// missed every one), so the stub watches the key from the start instead and
// leaves its verdict here. X4 Pro only; see SleepKeys.h for the gestures.
namespace sleepkeystub {

struct Watch {
  uint32_t magic;  // kWatchMagic when the stub should time the wake key
  uint8_t powerPin, sidePin;  // GPIO = RTC IO numbers on the S3; 0xFF for none
};

struct Result {
  uint32_t magic;  // kResultMagic once the stub has decided
  uint8_t side;    // 1 when the side key woke the reader
  uint8_t gesture; // sleepkeys::Gesture
  uint8_t heldAtStart;  // down when the stub first looked, for "long press to wake"
  uint16_t lookedAtMs;  // how long the verdict took
};

constexpr uint32_t kWatchMagic = 0x57A7C4ED;
constexpr uint32_t kResultMagic = 0x6E57DEC1;

// Set before sleeping (magic 0 turns the stub off), read and cleared on wake.
void arm(uint8_t powerPin, uint8_t sidePin);
void disarm();
bool take(Result& out);

}  // namespace sleepkeystub
