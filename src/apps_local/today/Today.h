#pragma once
#include <cstdint>
#include <functional>

class GfxRenderer;

// The "Today" sleep screen: a large clock, the date and lunar date, Hanoi
// weather, prices, the calendar and what is left to do. The device wakes every
// minute to change the digits, and every hour to repaint the whole page. On a
// low battery the day of the month takes the clock's place.
namespace today {
bool enabled();

// Draws into the frame buffer; the caller puts it on the panel. False when the
// clock is not set, so there is no date to show.
bool draw(GfxRenderer& renderer);

// A wake for the next minute, handled before the settings are read. FullPage
// means it is not one: carry on with the ordinary timer wake.
enum class Tick : uint8_t { FullPage, TooEarly, Paint };
Tick tick();
// The page with the minute on the panel, then with the one to show now. False
// when the page saved by draw() cannot be read.
bool drawShownMinute(GfxRenderer& renderer);
bool drawNextMinute(GfxRenderer& renderer);

// The weather, the prices or the Google data is old enough to fetch, and the last try was
// not just now. With nobody there, only every six hours, and every three for the rest.
bool refreshDue(bool unattended);
// Why there is no weather yet. Shown in its place.
enum class Issue : uint8_t { None, NoNetwork, NotJoined, NotLoaded, LowBattery, Stopped };
// `attempted` holds off the next try, so a place without Wi-Fi is not retried
// on every sleep.
void note(Issue issue, bool attempted);
// No weather, or nothing from Google: the page says why.
bool incomplete();
// Needs a connection. False when the weather did not load; `changed` is set when
// there is something new to draw.
// `force` fetches everything set up, due or not: someone asked, on a key.
bool refresh(const std::function<bool()>& shouldAbort, bool& changed, bool force = false);

// The next draw() shows the next page of the footer's events and tasks, past
// what the first page has room for, wrapping back to the first after the last.
// Only that draw: the hourly repaint starts again on the first page.
void requestNextPage();

// Seconds until the next self-wake, 0 for none.
uint32_t secondsToWake();
// A timer wake that has something to do, rather than one that came early.
bool wakeDue();
}  // namespace today
