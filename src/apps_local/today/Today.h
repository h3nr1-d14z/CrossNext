#pragma once
#include <cstdint>
#include <functional>

class GfxRenderer;

// The "Today" sleep screen: date and lunar date, Hanoi weather, the book being
// read and what is left to do. It repaints itself at midnight and fetches fresh
// weather at six, so the panel never shows yesterday in the morning.
namespace today {
bool enabled();

// Draws into the frame buffer; the caller puts it on the panel. False when the
// clock is not set, so there is no date to show.
bool draw(GfxRenderer& renderer);

// The weather is old enough to fetch, and the last try was not just now.
bool refreshDue();
// Call before trying to join Wi-Fi, so a place without it is not retried on
// every sleep.
void noteAttempt();
// Needs a connection. True when there is something new to draw.
bool refresh(const std::function<bool()>& shouldAbort);

// Seconds until the next self-wake, 0 for none.
uint32_t secondsToWake();
// A timer wake that has something to do, rather than one that came early.
bool wakeDue();
}  // namespace today
