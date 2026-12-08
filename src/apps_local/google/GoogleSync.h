#pragma once
// Google Calendar events and Google Tasks for the Today screen and To Do,
// through the user's own Apps Script web app (tools_local/google-sync). Its
// address, which is the only secret, is in /google-sync.txt.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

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
std::vector<Event> events();
// Set up, but not synced in the last day.
bool waiting(int64_t now);
// What to say when there is nothing from Google to show, or empty. `offline` is
// why there was no connection, or null.
std::string status(int64_t now, const char* offline);
}  // namespace googlesync
