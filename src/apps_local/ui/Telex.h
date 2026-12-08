#pragma once
// Vietnamese Telex. Freestanding: host-tests/telex runs it on a laptop.
//
// A word is always worked out again from the keys typed for it, so a word that
// turns out not to be Vietnamese goes back to those keys.
#include <cstddef>
#include <cstring>
#include <string>

namespace telex {
// Tones: none, huyền (f), sắc (s), hỏi (r), ngã (x), nặng (j).
inline constexpr const char* kTones = "\1fsrxj";
enum Mark : char { None, Hat, Horn };  // Hat: â ê ô. Horn: ă ơ ư.
struct Vowel {
  char base;
  Mark mark;
  const char* lower[6];
  const char* upper[6];
};
inline constexpr Vowel kVowels[] = {
    {'a', None, {"a", "à", "á", "ả", "ã", "ạ"}, {"A", "À", "Á", "Ả", "Ã", "Ạ"}},
    {'a', Horn, {"ă", "ằ", "ắ", "ẳ", "ẵ", "ặ"}, {"Ă", "Ằ", "Ắ", "Ẳ", "Ẵ", "Ặ"}},
    {'a', Hat, {"â", "ầ", "ấ", "ẩ", "ẫ", "ậ"}, {"Â", "Ầ", "Ấ", "Ẩ", "Ẫ", "Ậ"}},
    {'e', None, {"e", "è", "é", "ẻ", "ẽ", "ẹ"}, {"E", "È", "É", "Ẻ", "Ẽ", "Ẹ"}},
    {'e', Hat, {"ê", "ề", "ế", "ể", "ễ", "ệ"}, {"Ê", "Ề", "Ế", "Ể", "Ễ", "Ệ"}},
    {'i', None, {"i", "ì", "í", "ỉ", "ĩ", "ị"}, {"I", "Ì", "Í", "Ỉ", "Ĩ", "Ị"}},
    {'o', None, {"o", "ò", "ó", "ỏ", "õ", "ọ"}, {"O", "Ò", "Ó", "Ỏ", "Õ", "Ọ"}},
    {'o', Hat, {"ô", "ồ", "ố", "ổ", "ỗ", "ộ"}, {"Ô", "Ồ", "Ố", "Ổ", "Ỗ", "Ộ"}},
    {'o', Horn, {"ơ", "ờ", "ớ", "ở", "ỡ", "ợ"}, {"Ơ", "Ờ", "Ớ", "Ở", "Ỡ", "Ợ"}},
    {'u', None, {"u", "ù", "ú", "ủ", "ũ", "ụ"}, {"U", "Ù", "Ú", "Ủ", "Ũ", "Ụ"}},
    {'u', Horn, {"ư", "ừ", "ứ", "ử", "ữ", "ự"}, {"Ư", "Ừ", "Ứ", "Ử", "Ữ", "Ự"}},
    {'y', None, {"y", "ỳ", "ý", "ỷ", "ỹ", "ỵ"}, {"Y", "Ỳ", "Ý", "Ỷ", "Ỹ", "Ỵ"}},
};
inline constexpr size_t kMaxKeys = 14;  // nghieengs is nine

inline bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
inline bool isVowel(char c) { return c && std::strchr("aeiouy", c); }
// `list` is words between spaces, with one at each end.
inline bool listed(const char* list, const std::string& word) {
  return std::strstr(list, (" " + word + " ").c_str()) != nullptr;
}

class Word {
 public:
  // A mark typed twice is taken back, and the rest of the word left as typed.
  void type(char key) {
    const char k = lower(key);
    if (literal_ || count_ >= int(kMaxKeys)) return add(key);
    if (foreign_ || (changed_ && !settle())) {
      foreign_ = true;
      return;
    }
    split();
    const bool vowel = end_ > start_;
    if (k == 'd' && count_ && letters_[0].base == 'd') {
      if (letters_[0].barred) return undo(letters_[0], key);
      if (vowel || count_ == 1) {
        letters_[0].barred = changed_ = true;
        return;
      }
    }
    if (k == 'z' && tone_) {
      tone_ = 0;
      return;
    }
    if (const char* at = vowel ? std::strchr(kTones, k) : nullptr) {
      const int tone = int(at - kTones);
      changed_ = true;
      if (tone_ == tone) {
        tone_ = 0;
        literal_ = true;
        return add(key);
      }
      tone_ = tone;
      return;
    }
    if (vowel && (k == 'a' || k == 'e' || k == 'o') && hat(k, key)) return;
    if (k == 'w' && horn(key)) return;
    add(key);
  }

  // Empty when the marks typed do not make a Vietnamese syllable.
  std::string text() {
    if (!changed_) return plain();
    if (foreign_ || (!literal_ && !settle())) return {};
    split();
    const int toned = tone_ ? tonePlace() : -1;
    std::string out;
    for (int n = 0; n < count_; ++n) out += spell(letters_[n], n == toned ? tone_ : 0);
    return out;
  }

 private:
  struct Letter {
    char base = 0;  // lower case
    Mark mark = None;
    bool upper = false, barred = false, fromW = false, given = false;  // given: a horn not typed yet
  };
  Letter letters_[kMaxKeys + 1];
  std::string rest_;
  int count_ = 0, start_ = 0, end_ = 0, tone_ = 0;  // vowels are [start_, end_)
  bool changed_ = false, literal_ = false, foreign_ = false;

  // Whether the marks so far make a Vietnamese syllable.
  bool settle() {
    split();
    // ươ needs both horns, but is typed with one: only uơ alone (thuở) does not.
    for (int n = start_; n + 1 < end_; ++n)
      if (letters_[n].base == 'u' && letters_[n + 1].base == 'o') {
        if (letters_[n].mark == Horn && letters_[n + 1].mark != Horn) {
          letters_[n + 1].mark = Horn;
          letters_[n + 1].given = true;
        }
        if (letters_[n + 1].mark == Horn && n + 2 < count_) letters_[n].mark = Horn;
      }
    return valid();
  }
  void add(char key) {
    if (count_ >= int(kMaxKeys)) {
      rest_ += key;
      literal_ = true;
      return;
    }
    letters_[count_] = {};
    letters_[count_].base = lower(key);
    letters_[count_++].upper = key != lower(key);
  }
  void undo(Letter& letter, char key) {
    letter.mark = None;
    letter.barred = false;
    literal_ = changed_ = true;
    if (letter.fromW)
      letter.base = 'w';
    else
      add(key);
  }
  void split() {
    start_ = 0;
    while (start_ < count_ && !isVowel(letters_[start_].base)) ++start_;
    // The u of qu, and the i of gi before another vowel, belong to the consonant.
    if (start_ == 1 && count_ > 1) {
      const char first = letters_[0].base, second = letters_[1].base;
      if ((first == 'q' && second == 'u') || (first == 'g' && second == 'i' && count_ > 2 && isVowel(letters_[2].base)))
        ++start_;
    }
    end_ = start_;
    while (end_ < count_ && isVowel(letters_[end_].base)) ++end_;
  }
  bool hat(char k, char key) {
    for (int n = end_ - 1; n >= start_; --n) {
      if (letters_[n].base != k) continue;
      if (letters_[n].mark == Hat) {
        undo(letters_[n], key);
        return true;
      }
      const Mark before = letters_[n].mark;
      letters_[n].mark = Hat;
      // oe + o is oeo, not ôe.
      if (!vowelsKnown()) {
        letters_[n].mark = before;
        return false;
      }
      return changed_ = true;
    }
    return false;
  }
  bool horn(char key) {
    if (end_ == start_) {
      // nhw is như.
      if (!count_ || end_ != count_ || !onsetKnown()) return false;
      add(key);
      letters_[count_ - 1].base = 'u';
      letters_[count_ - 1].mark = Horn;
      letters_[count_ - 1].fromW = true;
      return changed_ = true;
    }
    int at = -1;
    for (int n = start_; n < end_ && at < 0; ++n)
      if (letters_[n].base == 'u' && n + 1 < end_) {
        if (letters_[n + 1].base == 'o')
          at = n + 1;
        else if (letters_[n + 1].base == 'a')
          at = n;
      }
    for (const char wanted : {'a', 'o', 'u'})
      for (int n = start_; n < end_ && at < 0; ++n)
        if (letters_[n].base == wanted) at = n;
    if (at < 0) return false;
    if (letters_[at].given) {
      letters_[at].given = false;
      return true;
    }
    if (letters_[at].mark == Horn) {
      undo(letters_[at], key);
      return true;
    }
    letters_[at].mark = Horn;
    return changed_ = true;
  }
  std::string spell(const Letter& l, int tone) const {
    if (l.barred) return l.upper ? "Đ" : "đ";
    for (const auto& v : kVowels)
      if (v.base == l.base && v.mark == l.mark) return (l.upper ? v.upper : v.lower)[tone];
    return std::string(1, l.upper ? char(l.base - 32) : l.base);
  }
  std::string plain() const {
    std::string out;
    for (int n = 0; n < count_; ++n) out += spell(letters_[n], 0);
    return out + rest_;
  }
  std::string part(int from, int to) const {
    std::string out;
    for (int n = from; n < to; ++n) {
      Letter l = letters_[n];
      l.upper = false;
      out += spell(l, 0);
    }
    return out;
  }
  bool onsetKnown() const {
    return listed(" b c ch d đ g gh gi h k kh l m n ng ngh nh p ph qu r s t th tr v x ", part(0, start_)) || !start_;
  }
  // Those that end a syllable, then those a consonant may follow. Some are only
  // on the way to a vowel with its marks: ie, uo, uye.
  static constexpr const char* kOpen =
      " ai ao au ay âu ây eo eu êu ia iu oi ôi ơi ui uu ưa ưi ưu ieu iêu oai oao oay oeo uây uoi uôi uou uya uyu ưoi "
      "ươi ưou ươu yeu yêu uơ ";
  static constexpr const char* kClosed =
      " a ă â e ê i o ô ơ u ư y ie iê oa oă oe oo ua uâ ue uê uo uô uy uye uyê ưo ươ ye yê ";
  bool vowelsKnown() const {
    const auto vowels = part(start_, end_);
    return listed(kOpen, vowels) || listed(kClosed, vowels);
  }
  bool valid() const {
    if (!onsetKnown()) return false;
    if (end_ == start_) return count_ == start_ && !tone_;
    if (end_ == count_) return vowelsKnown();
    const auto coda = part(end_, count_);
    if (!listed(kClosed, part(start_, end_))) return false;
    // Đắk Lắk.
    const bool stop = listed(" c ch p t ", coda) || (coda == "k" && part(start_, end_) == "ă");
    return stop ? tone_ == 0 || tone_ == 2 || tone_ == 5 : listed(" m n ng nh ", coda);
  }
  // As in hòa and thúy.
  int tonePlace() const {
    for (int n = end_ - 1; n >= start_; --n)
      if (letters_[n].mark != None) return n;
    const int size = end_ - start_;
    if (size == 3) return start_ + 1;
    return end_ < count_ ? end_ - 1 : start_;
  }
};

inline std::string compose(const std::string& keys) {
  if (keys.size() > kMaxKeys) return keys;
  Word word;
  for (const char key : keys) word.type(key);
  const auto text = word.text();
  return text.empty() ? keys : text;
}

// The keys that would type `word`, or nothing if none would.
inline std::string keysOf(const std::string& word) {
  std::string keys;
  char tone = 0;
  for (size_t at = 0; at < word.size();) {
    if (isLetter(word[at])) {
      keys += word[at++];
      continue;
    }
    size_t size = 0;
    const bool small = !word.compare(at, 2, "đ");
    if (small || !word.compare(at, 2, "Đ")) {
      keys += small ? "dd" : "DD";
      size = 2;
    }
    for (const auto& v : kVowels)
      for (int t = 0; t < 6 && !size; ++t)
        for (const bool upper : {false, true}) {
          const char* text = (upper ? v.upper : v.lower)[t];
          if (size || !text[1] || word.compare(at, std::strlen(text), text)) continue;
          size = std::strlen(text);
          const char base = upper ? char(v.base - 32) : v.base;
          keys += base;
          if (v.mark) keys += v.mark == Horn ? 'w' : base;
          if (t) tone = kTones[t];
        }
    if (!size) return {};
    at += size;
  }
  if (tone) keys += tone;
  return compose(keys) == word ? keys : std::string();
}

// Keeps the keys of the word being typed.
class Input {
 public:
  // Types `key` at `cursor` in `text`. False, with nothing changed, when that
  // would make it longer than `limit` bytes (0 for none).
  bool type(std::string& text, size_t& cursor, char key, size_t limit) {
    size_t from = cursor;
    while (from && (isLetter(text[from - 1]) || (text[from - 1] & 0x80))) --from;
    const std::string word = text.substr(from, cursor - from);
    // Moved, deleted or typed some other way since.
    std::string keys = word == shown_ ? keys_ : keysOf(word);
    const bool known = word.empty() || !keys.empty();
    if (word.empty()) keys.clear();
    keys += key;
    const std::string next = known ? compose(keys) : word + key;
    if (limit && text.size() - word.size() + next.size() > limit) return false;
    text.replace(from, word.size(), next);
    cursor = from + next.size();
    keys_ = known ? keys : std::string();
    shown_ = known ? next : std::string();
    return true;
  }

 private:
  std::string keys_, shown_;
};
}  // namespace telex
