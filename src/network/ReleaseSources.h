#pragma once

namespace release_sources {
constexpr const char* const kUrls[] = {
    // A plain download, written by publish_lite.sh. The API allows 60 requests an
    // hour for everyone behind one address, so it only comes second.
    "https://github.com/h3nr1-d14z/CrossNext/releases/latest/download/latest.json",
    // Never upstream: its release would replace the Lite build.
    "https://api.github.com/repos/h3nr1-d14z/CrossNext/releases/latest",
};
constexpr int kCount = static_cast<int>(sizeof(kUrls) / sizeof(kUrls[0]));
}  // namespace release_sources
