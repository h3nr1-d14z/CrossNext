#pragma once
#include <cstdint>
#include <functional>
#include <string>

// Who tagged the user on Discord, for the Today sleep screen. It asks the
// relay when the screen is fetching anyway, or when the caller's interval
// has passed, and only for ids and names.
namespace discordwatch {
// /discord.json is set up and the last ask is `minutes` old. Reads the card only.
bool due(int64_t now, int minutes);
// Needs a connection. True when the line to show changed.
bool run(int64_t now, const std::function<bool()>& shouldAbort);
// The line for the screen, "" when every tag has been seen in the app.
std::string line();
}  // namespace discordwatch
