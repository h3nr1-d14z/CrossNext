#pragma once
#include <cstdint>
namespace quickui {
enum class Shortcut : uint8_t { Dark, Refresh, Rotate, Light, Wifi, Lock, Sleep, Off, Restart, Warm, Bluetooth, Count };
inline constexpr int kSlots = 4;
#if CROSSNEXT_LITE
inline constexpr int kChoices = int(Shortcut::Bluetooth);  // Bluetooth is last and not built in.
#else
inline constexpr int kChoices = int(Shortcut::Count);
#endif
}  // namespace quickui
