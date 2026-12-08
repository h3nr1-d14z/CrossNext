#pragma once
// Google Calendar events and Google Tasks for the Today screen and To Do,
// through the user's own Apps Script web app (tools_local/google-sync). Its
// address, which is the only secret, is in /google-sync.txt.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "GoogleTasks.h"

namespace googlesync {
struct Event {
  int day = 0;             // readingstats day index
  int start = 0, end = 0;  // minutes into the day; 0 to 1440 is all day
  std::string title;
};

bool configured();
// Old enough to fetch, or something was ticked or added since.
bool due(int64_t now, bool unattended);
// Needs a connection. True when there is something new to draw.
bool run(int64_t now, const std::function<bool()>& shouldAbort);
std::vector<Event> events(int fromDay, int toDay);
// See googletasks::knownOf.
std::vector<googletasks::Task> tasks();
// The open lines of the list, with their due days.
std::vector<googletasks::Task> openTasks();
// Sets the due day (0 for none) of a drawn line of the list. Sent at the next sync.
bool setDue(const std::string& doc, size_t row, int due);
bool addTask(const std::string& text, int due, std::string& message);
// "Fri 11/12", or for the sleep screen "11/12".
std::string dueLabel(int due, int today, bool sleepScreen);
// For a Sync button: joins the last network if need be, syncs, and leaves the
// radio as it was. Blocks, for up to a minute; the power button stops it.
// `message` says how it went.
bool syncNow(std::string& message);
// Set up, but not synced in the last day.
bool waiting(int64_t now);
// What to say when there is nothing from Google to show, or empty. `offline` is
// why there was no connection, or null.
std::string status(int64_t now, const char* offline);
}  // namespace googlesync
