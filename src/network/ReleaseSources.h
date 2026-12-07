#pragma once

namespace release_sources {
constexpr const char* const kUrls[] = {
    // Never upstream: its release would replace the Lite build.
    "https://api.github.com/repos/h3nr1-d14z/CrossNext/releases/latest",
};
constexpr int kCount = static_cast<int>(sizeof(kUrls) / sizeof(kUrls[0]));
}  // namespace release_sources
