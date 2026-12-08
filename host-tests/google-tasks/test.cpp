#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "../../src/apps_local/google/GoogleTasks.h"
using namespace googletasks;

int main() {
  const std::vector<Task> base{{"a", "Mua sữa"}, {"b", "Gọi mẹ"}, {"c", "Mua sữa"}};
  const std::string doc = documentOf(base);
  assert(changesSince(base, doc).empty());
  assert(changesSince({}, "").empty());
  // Turned into a page: still the same tasks.
  assert(changesSince(base, "Mua sữa\nGọi mẹ\nMua sữa\n").empty());

  auto c = changesSince(base, "- [ ] Mua sữa\n- [x] Gọi mẹ\n- [ ] Mua sữa\n");
  assert(c.done == std::vector<std::string>{"b"} && c.added.empty());
  // Ticked and cleared.
  c = changesSince(base, "- [ ] Mua sữa\n- [ ] Gọi mẹ\n");
  assert(c.done == std::vector<std::string>{"c"} && c.added.empty());
  // One of two alike ticked.
  c = changesSince(base, "- [x] Mua sữa\n- [ ] Gọi mẹ\n- [ ] Mua sữa\n");
  assert(c.done == std::vector<std::string>{"a"});
  // Added, and added then ticked before any sync.
  c = changesSince(base, doc + "- [ ] Nộp thuế\n- [x] Xong rồi\n\n- [ ] \n");
  assert(c.done.empty() && c.added == std::vector<std::string>{"Nộp thuế"});
  // Edited.
  c = changesSince(base, "- [ ] Mua sữa\n- [ ] Gọi bố\n- [ ] Mua sữa\n");
  assert(c.done == std::vector<std::string>{"b"} && c.added == std::vector<std::string>{"Gọi bố"});

  assert(oneLine("  a\r\n\t b  ") == "a b");
  std::string longText;
  for (int n = 0; n < 200; ++n) longText += "ữ";
  const auto cut = oneLine(longText);
  assert(cut.size() == 480);
  // What is written back must match what was stored, or it would sync forever.
  for (const char* text : {"- [x] lồng nhau", "  thụt  ", "# tiêu đề", "a\\b", "* sao"}) {
    const std::vector<Task> one{{"x", oneLine(text)}};
    assert(changesSince(one, documentOf(one)).empty());
  }
  std::puts("google tasks ok");
}
