#include "SleepKeyStub.h"

#if defined(ARDUINO_ARCH_ESP32) && !defined(SIMULATOR)
#include <sdkconfig.h>
#endif

#if defined(ARDUINO_ARCH_ESP32) && !defined(SIMULATOR) && CONFIG_IDF_TARGET_ESP32S3
#include <esp_attr.h>
#include <esp_rom_sys.h>
#include <esp_sleep.h>
#include <soc/rtc_cntl_reg.h>
#include <soc/rtc_io_reg.h>
#include <soc/soc.h>

namespace {
// RTC slow memory, which the stub can read before anything else is up.
RTC_NOINIT_ATTR sleepkeystub::Watch watch;
RTC_NOINIT_ATTR sleepkeystub::Result result;
}  // namespace

// Everything the stub touches is in RTC memory, registers or ROM: the flash
// cache is not running yet. Timings match sleepkeys::Reader (SleepKeys.h).
extern "C" void RTC_IRAM_ATTR esp_wake_deep_sleep(void) {
  esp_default_wake_deep_sleep();
  if (watch.magic != sleepkeystub::kWatchMagic) return;
  result.magic = 0;
  // Only a key wake (ext1, RTC_EXT1_TRIG_EN = bit 1 of the cause) has a
  // gesture to read; a timer wake's ext1 status could be stale.
  if (!(REG_GET_FIELD(RTC_CNTL_SLP_WAKEUP_CAUSE_REG, RTC_CNTL_WAKEUP_CAUSE) & (1u << 1))) return;
  const uint32_t woke = REG_GET_FIELD(RTC_CNTL_EXT_WAKEUP1_STATUS_REG, RTC_CNTL_EXT_WAKEUP1_STATUS);
  if (!woke) return;
  const bool side = watch.sidePin < 22 && (woke & (1u << watch.sidePin)) &&
                    !(watch.powerPin < 22 && (woke & (1u << watch.powerPin)));
  const uint8_t pin = side ? watch.sidePin : watch.powerPin;
  if (pin >= 22) return;
  constexpr uint32_t kStepUs = 2000, kHoldMs = 500, kDoubleMs = 400, kStableMs = 8, kLongestMs = 3000;
  // A macro, not a lambda: a lambda's body may be placed in flash.
#define SLEEPKEY_DOWN() (((REG_READ(RTC_GPIO_IN_REG) >> (RTC_GPIO_IN_NEXT_S + pin)) & 1u) == 0)
  bool level = SLEEPKEY_DOWN(), pending = level;
  const bool startedDown = level;
  bool released = !level;  // let go after the wake press
  uint32_t pendingSince = 0, downSince = 0, releasedAt = 0, firstDownMs = 0;
  uint8_t gesture = 0;  // Press
  uint32_t now = 0;
  for (;; now += kStepUs / 1000) {
    // The RTC watchdog may be running for the flash boot: keep it fed.
    REG_WRITE(RTC_CNTL_WDTWPROTECT_REG, 0x50D83AA1);
    REG_WRITE(RTC_CNTL_WDTFEED_REG, 1u << RTC_CNTL_WDT_FEED_S);
    REG_WRITE(RTC_CNTL_WDTWPROTECT_REG, 0);
    const bool d = SLEEPKEY_DOWN();
    if (d != pending) {
      pending = d;
      pendingSince = now;
    }
    if (pending != level && now - pendingSince >= kStableMs) {
      level = pending;
      if (level) {
        if (released) {
          gesture = 1;  // Double
          break;
        }
        downSince = pendingSince;
      } else {
        released = true;
        releasedAt = pendingSince;
        if (startedDown && !firstDownMs) firstDownMs = releasedAt - downSince;
      }
    }
    if (!released && level && now - downSince >= kHoldMs) {
      gesture = 2;  // Hold
      firstDownMs = now - downSince;
      break;
    }
    if (released && !level && now - releasedAt >= kDoubleMs) break;  // Press
    if (now >= kLongestMs) {
      gesture = 2;
      break;
    }
    esp_rom_delay_us(kStepUs);
  }
#undef SLEEPKEY_DOWN
  result.side = side;
  result.gesture = gesture;
  result.heldAtStart = startedDown && firstDownMs >= kStableMs;
  result.lookedAtMs = static_cast<uint16_t>(now);
  result.magic = sleepkeystub::kResultMagic;
}

namespace sleepkeystub {
void arm(const uint8_t powerPin, const uint8_t sidePin) {
  result.magic = 0;
  watch.powerPin = powerPin;
  watch.sidePin = sidePin;
  watch.magic = kWatchMagic;
}
void disarm() {
  watch.magic = 0;
  result.magic = 0;
}
bool take(Result& out) {
  if (result.magic != kResultMagic) return false;
  out = result;
  result.magic = 0;
  return true;
}
}  // namespace sleepkeystub

#else
namespace sleepkeystub {
void arm(uint8_t, uint8_t) {}
void disarm() {}
bool take(Result&) { return false; }
}  // namespace sleepkeystub
#endif
