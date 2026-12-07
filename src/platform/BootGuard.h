#pragma once

// Falls back to the previous firmware when a freshly installed one never gets
// as far as running normally. The user's X4 Pro cannot be flashed over USB, so
// the other app slot is the only way back from a build that crashes at boot.
//
// Only an image otadata does not yet call VALID is guarded. Once confirmed, an
// image is never judged again: a corrupt book or setting must not swap firmware.
namespace bootguard {

// First thing in setup(). May switch to the other slot and restart.
void begin();

// From loop(). Confirms the image once it has run for a while with storage up.
void tick();

// Before a deliberate sleep or restart, which would otherwise look like a
// failed first boot. Does nothing unless loop() has already run.
void confirmBeforeReset();

// This boot must not count as a good one: the card did not mount (so no later
// update could be read from it), or it only came up to report a crash.
void rejectBoot();

// What the last new firmware saw on its first boot: "bootloader" when the
// bootloader itself rolls back, "app only" when just the counter here does.
const char* rollbackSupport();

}  // namespace bootguard
