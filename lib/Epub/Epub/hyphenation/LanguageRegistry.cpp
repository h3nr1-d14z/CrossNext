#include "LanguageRegistry.h"

#include <algorithm>
#include <array>

#include "HyphenationCommon.h"
#include "generated/hyph-en.trie.h"
#if !CROSSNEXT_ENGLISH_ONLY
#include "generated/hyph-es.trie.h"
#endif

namespace {

// English hyphenation patterns (3/3 minimum prefix/suffix length)
LanguageHyphenator englishHyphenator(en_patterns, isLatinLetter, toLowerLatin, 3, 3);

#if CROSSNEXT_ENGLISH_ONLY
// English-only builds drop the Spanish trie; Spanish books fall back to explicit
// hyphens and the long-word wrap, like every other unlisted language.
using EntryArray = std::array<LanguageEntry, 1>;

const EntryArray& entries() {
  static const EntryArray kEntries = {{{"english", "en", &englishHyphenator}}};
  return kEntries;
}
#else
LanguageHyphenator spanishHyphenator(es_patterns, isLatinLetter, toLowerLatin);

using EntryArray = std::array<LanguageEntry, 2>;

const EntryArray& entries() {
  static const EntryArray kEntries = {{{"english", "en", &englishHyphenator}, {"spanish", "es", &spanishHyphenator}}};
  return kEntries;
}
#endif

}  // namespace

const LanguageHyphenator* getLanguageHyphenatorForPrimaryTag(const std::string& primaryTag) {
  const auto& allEntries = entries();
  const auto it = std::find_if(allEntries.begin(), allEntries.end(),
                               [&primaryTag](const LanguageEntry& entry) { return primaryTag == entry.primaryTag; });
  return (it != allEntries.end()) ? it->hyphenator : nullptr;
}

LanguageEntryView getLanguageEntries() {
  const auto& allEntries = entries();
  return LanguageEntryView{allEntries.data(), allEntries.size()};
}
