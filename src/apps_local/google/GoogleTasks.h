#pragma once
// Two-way sync between Google Tasks and one To Do list. Freestanding:
// host-tests/google-tasks runs it on a laptop.
//
// A line in a list has no id, so the last synced state is kept beside it and
// lines are matched to it by their text.
#include <string>
#include <vector>

#include "../notes/NotesCore.h"

namespace googletasks {
struct Task {
  std::string id, text;
  int due = 0;         // readingstats day index, 0 for none
  bool moved = false;  // the due day was set on the reader since the last sync
};

struct Changes {
  std::vector<std::string> done;  // ids
  std::vector<Task> added;        // without ids
  std::vector<Task> moved;        // still open, with a new due day
  bool empty() const { return done.empty() && added.empty() && moved.empty(); }
};

inline constexpr size_t kMaxText = 480;

// One line, trimmed, cut between characters.
inline std::string oneLine(const std::string& text) {
  std::string out;
  for (const char c : text) {
    const bool space = static_cast<unsigned char>(c) <= ' ';
    if (!space)
      out += c;
    else if (!out.empty() && out.back() != ' ')
      out += ' ';
  }
  if (out.size() > kMaxText) {
    size_t end = kMaxText;
    while (end && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) --end;
    out.resize(end);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

// For each drawn line of the list, the task it stands for, or -1. `known` is the
// synced tasks, then those dated on the reader and not sent yet, without ids.
inline std::vector<int> knownOf(const std::vector<Task>& known, const std::string& doc) {
  std::vector<int> out;
  std::vector<bool> seen(known.size(), false);
  const auto lines = notes::parse(doc);
  for (const size_t n : notes::drawnLines(doc, lines)) {
    const std::string text = oneLine(notes::textOf(doc, lines[n]));
    size_t match = 0;
    while (match < known.size() && (seen[match] || known[match].text != text)) ++match;
    if (match < known.size()) seen[match] = true;
    out.push_back(match < known.size() ? int(match) : -1);
  }
  return out;
}

// What was done on the reader since the last sync. A line that is gone counts as done,
// never as deleted: ticked lines get cleared, and Google keeps completed tasks.
// An edited line is therefore the old task done and a new one added.
inline Changes changesSince(const std::vector<Task>& known, const std::string& doc) {
  Changes out;
  std::vector<bool> open(known.size(), false);
  const auto lines = notes::parse(doc);
  const auto match = knownOf(known, doc);
  size_t row = 0;
  for (const size_t n : notes::drawnLines(doc, lines)) {
    const int at = match[row++];
    if (lines[n].isTask && lines[n].checked) continue;
    const std::string text = oneLine(notes::textOf(doc, lines[n]));
    if (text.empty()) continue;
    if (at >= 0) open[at] = true;
    if (at < 0 || known[at].id.empty()) out.added.push_back({"", text, at < 0 ? 0 : known[at].due});
  }
  for (size_t n = 0; n < known.size(); ++n) {
    if (known[n].id.empty()) continue;
    if (!open[n])
      out.done.push_back(known[n].id);
    else if (known[n].moved)
      out.moved.push_back(known[n]);
  }
  return out;
}

inline std::string documentOf(const std::vector<Task>& tasks) {
  std::string doc;
  for (const auto& task : tasks) doc += "- [ ] " + task.text + "\n";
  return doc;
}
}  // namespace googletasks
