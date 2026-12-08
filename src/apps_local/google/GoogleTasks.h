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
  int due = 0;  // readingstats day index, 0 for none
};

struct Changes {
  std::vector<std::string> done;  // ids
  std::vector<std::string> added;
  bool empty() const { return done.empty() && added.empty(); }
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

// What was done on the reader since `base`. A line that is gone counts as done,
// never as deleted: ticked lines get cleared, and Google keeps completed tasks.
// An edited line is therefore the old task done and a new one added.
inline Changes changesSince(const std::vector<Task>& base, const std::string& doc) {
  Changes out;
  std::vector<bool> open(base.size(), false), seen(base.size(), false);
  const auto lines = notes::parse(doc);
  for (const size_t n : notes::drawnLines(doc, lines)) {
    const std::string text = oneLine(notes::textOf(doc, lines[n]));
    if (text.empty()) continue;
    const bool ticked = lines[n].isTask && lines[n].checked;
    size_t match = 0;
    while (match < base.size() && (seen[match] || base[match].text != text)) ++match;
    if (match < base.size()) {
      seen[match] = true;
      open[match] = !ticked;
    } else if (!ticked) {
      out.added.push_back(text);
    }
  }
  for (size_t n = 0; n < base.size(); ++n)
    if (!open[n]) out.done.push_back(base[n].id);
  return out;
}

// The due day of the first synced task with this text, which is then used up.
inline int takeDue(std::vector<Task>& synced, const std::string& text) {
  const std::string wanted = oneLine(text);
  for (auto& task : synced) {
    if (task.id.empty() || task.text != wanted) continue;
    task.id.clear();
    return task.due;
  }
  return 0;
}

inline std::string documentOf(const std::vector<Task>& tasks) {
  std::string doc;
  for (const auto& task : tasks) doc += "- [ ] " + task.text + "\n";
  return doc;
}
}  // namespace googletasks
