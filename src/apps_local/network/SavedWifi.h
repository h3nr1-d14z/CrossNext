#pragma once
#include <cstdint>
#include <functional>

namespace savedwifi {
enum class Result : uint8_t { Joined, NoNetwork, NotJoined, Stopped };
// Joins the last network used, unless already connected. Blocks up to 20 s.
Result join(const std::function<bool()>& shouldAbort);
}  // namespace savedwifi
