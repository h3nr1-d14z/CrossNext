#include "BootGuard.h"

#if defined(ARDUINO_ARCH_ESP32) && !defined(SIMULATOR)

#include <Arduino.h>
#include <Logging.h>
#include <Preferences.h>
#include <esp_ota_ops.h>

#include <cstring>

// Arduino otherwise confirms the image before setup() even runs, which makes
// the bootloader's own rollback useless for anything that crashes later.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr uint32_t kMaxAttempts = 3;
constexpr unsigned long kHealthyMs = 10000;

bool unproven = false;
bool looping = false;
bool bootOk = true;

uint32_t imageId() {
  uint32_t id = 0;
  memcpy(&id, esp_app_get_description()->app_elf_sha256, sizeof(id));
  return id;
}

void confirm() {
  // Cleared even on failure: retrying a failed flash write every loop pass
  // would wear the sector. The next boot tries again.
  unproven = false;
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  if (err != ESP_OK) {
    LOG_ERR("GUARD", "Could not confirm firmware: %s", esp_err_to_name(err));
    return;
  }
  Preferences prefs;
  if (prefs.begin("bootguard", false)) {
    prefs.putUInt("tries", 0);
    prefs.end();
  }
  LOG_INF("GUARD", "Firmware confirmed");
}

}  // namespace

namespace bootguard {

void begin() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK) return;
  // PENDING_VERIFY: this bootloader does rollback itself, on the next reset.
  // NEW: it does not, and the attempt counter below is the only fallback.
  if (state != ESP_OTA_IMG_PENDING_VERIFY && state != ESP_OTA_IMG_NEW) return;
  unproven = true;

  Preferences prefs;
  if (!prefs.begin("bootguard", false)) return;
  prefs.putUChar("loader", state == ESP_OTA_IMG_PENDING_VERIFY ? 1 : 0);
  const uint32_t id = imageId();
  const uint32_t tries = prefs.getUInt("image", 0) == id ? prefs.getUInt("tries", 0) : 0;
  if (tries < kMaxAttempts) {
    prefs.putUInt("image", id);
    prefs.putUInt("tries", tries + 1);
    prefs.end();
    return;
  }
  prefs.putUInt("tries", 0);
  prefs.end();

  // Verifies the other image in full first, so an empty or half-written slot
  // leaves this firmware selected.
  const esp_partition_t* previous = esp_ota_get_next_update_partition(running);
  if (previous && previous != running && esp_ota_set_boot_partition(previous) == ESP_OK) ESP.restart();
}

void tick() {
  looping = true;
  if (unproven && bootOk && millis() >= kHealthyMs) confirm();
}

void confirmBeforeReset() {
  if (unproven && looping && bootOk) confirm();
}

void rejectBoot() { bootOk = false; }

const char* rollbackSupport() {
  Preferences prefs;
  if (!prefs.begin("bootguard", true)) return "?";
  const uint8_t loader = prefs.getUChar("loader", 2);
  prefs.end();
  return loader == 1 ? "bootloader" : loader == 0 ? "app only" : "?";
}

}  // namespace bootguard

#else

namespace bootguard {
void begin() {}
void tick() {}
void confirmBeforeReset() {}
void rejectBoot() {}
const char* rollbackSupport() { return "-"; }
}  // namespace bootguard

#endif
