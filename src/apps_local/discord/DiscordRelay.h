#pragma once
#include <functional>
#include <string>

#include "DiscordCore.h"

namespace discord {
// One call to the relay with this reader's key. The HTTP status, or 0 without
// an answer. Certificates are always checked; an answer over `maxAnswer` bytes
// is cut off. `shouldAbort` may stop the call early.
int relayRequest(const Config& config, const char* method, const std::string& path, const std::string& body,
                 std::string& answer, size_t maxAnswer, const std::function<bool()>& shouldAbort);
}  // namespace discord
