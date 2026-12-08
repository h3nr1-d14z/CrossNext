#pragma once

#include <string>
#include <string_view>
#include <vector>

// Names and listings of the comic server: "<series> <number>[ <chapter>]".
namespace comics {

inline bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Where the volume number starts: the first word of two or more digits that has
// a name before it. npos when the name has none.
inline size_t numberAt(std::string_view stem) {
  for (size_t at = stem.find(' '); at != std::string_view::npos; at = stem.find(' ', at + 1)) {
    size_t end = at + 1;
    while (end < stem.size() && isDigit(stem[end])) ++end;
    if (at > 0 && end - at > 2 && (end == stem.size() || stem[end] == ' ')) return at + 1;
  }
  return std::string_view::npos;
}

inline std::string_view seriesOf(std::string_view stem) {
  const size_t at = numberAt(stem);
  return at == std::string_view::npos ? stem : stem.substr(0, at - 1);
}

// The number and chapter, or the whole name for a single book.
inline std::string_view volumeOf(std::string_view stem) {
  const size_t at = numberAt(stem);
  return at == std::string_view::npos ? stem : stem.substr(at);
}

inline std::string_view stemOf(std::string_view path) {
  path = path.substr(path.find_last_of('/') + 1);
  return path.substr(0, path.find_last_of('.'));
}

struct Entry {
  std::string title, url, note;
  bool folder = false;
};

// Reads the server's <c><i><t/><u/><a/><d/></i>...</c>. False if it is not one.
inline bool parse(std::string_view xml, std::vector<Entry>& out) {
  if (xml.find("<c>") == std::string_view::npos || xml.find("</c>") == std::string_view::npos) return false;
  const auto field = [](std::string_view item, std::string_view open, std::string_view close) {
    const size_t from = item.find(open);
    if (from == std::string_view::npos) return std::string{};
    const size_t to = item.find(close, from);
    if (to == std::string_view::npos) return std::string{};
    return std::string(item.substr(from + open.size(), to - from - open.size()));
  };
  for (size_t at = xml.find("<i>"); at != std::string_view::npos; at = xml.find("<i>", at + 1)) {
    const auto item = xml.substr(at, xml.find("</i>", at) - at);
    Entry entry{field(item, "<t>", "</t>"), field(item, "<u>", "</u>"), field(item, "<a>", "</a>"),
                item.find("<d/>") != std::string_view::npos};
    // The title becomes a file name on the card.
    if (entry.title.empty() || entry.title[0] == '.' || entry.title.find_first_of("/\\:*?\"<>|") != std::string::npos ||
        entry.url.empty() || entry.url[0] != '/')
      continue;
    out.push_back(std::move(entry));
  }
  return true;
}

}  // namespace comics
