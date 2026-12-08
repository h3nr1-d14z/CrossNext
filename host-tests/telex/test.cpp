#include <cstdio>

#include "../../src/apps_local/ui/Telex.h"

int main() {
  const char* cases[][2] = {
      {"xin", "xin"}, {"chaof", "chào"}, {"vieetj", "việt"}, {"Vieetj", "Việt"}, {"vietej", "việt"}, {"nam", "nam"},
      {"tieengs", "tiếng"}, {"tiesneg", "tiếng"}, {"dduwowcj", "được"}, {"dduwocj", "được"},
      {"dduocwj", "được"}, {"truwowngf", "trường"}, {"truowngf", "trường"}, {"thuowr", "thuở"}, {"nguwowif", "người"},
      {"nguowif", "người"}, {"ruowuj", "rượu"}, {"huwu", "hưu"}, {"huuw", "hưu"}, {"nhw", "như"}, {"muaw", "mưa"},
      {"muwa", "mưa"}, {"muaf", "mùa"}, {"muas", "múa"}, {"hoaf", "hòa"}, {"hoanf", "hoàn"}, {"hoacwj", "hoặc"},
      {"thuys", "thúy"}, {"quys", "quý"}, {"quoocs", "quốc"}, {"quaan", "quân"}, {"quawng", "quăng"}, {"giaf", "già"},
      {"gif", "gì"}, {"gieengs", "giếng"}, {"ginf", "gìn"}, {"nghieeng", "nghiêng"}, {"nghieengx", "nghiễng"},
      {"khuyeens", "khuyến"}, {"khuya", "khuya"}, {"khuyur", "khuỷu"}, {"ngoaif", "ngoài"}, {"ngoaos", "ngoáo"},
      {"khoeor", "khoẻo"}, {"toans", "toán"}, {"tuaans", "tuấn"}, {"tuansa", "tuấn"}, {"neues", "nếu"},
      {"neeus", "nếu"}, {"yeeu", "yêu"}, {"yeue", "yêu"}, {"suwar", "sửa"}, {"suawx", "sữa"}, {"banhs", "bánh"},
      {"mif", "mì"}, {"hopj", "họp"}, {"khachs", "khách"}, {"ddi", "đi"}, {"did", "đi"}, {"DDi", "Đi"}, {"Ddi", "Đi"},
      {"DDAWKS", "ĐẮK"}, {"lawks", "lắk"}, {"uw", "ư"}, {"uwowcs", "ước"}, {"uoongs", "uống"}, {"owr", "ở"},
      {"as", "á"}, {"asz", "a"}, {"asf", "à"}, {"baans", "bấn"}, {"baasn", "bấn"}, {"bawst", "bắt"}, {"xooong", "xoong"},
      {"huyeenj", "huyện"}, {"thuees", "thuế"}, {"bieenr", "biển"}, {"gawpj", "gặp"}, {"ruouwj", "rượu"},
      // Typed twice: taken back.
      {"boss", "bos"}, {"tesst", "test"}, {"aaa", "aa"}, {"ddd", "dd"}, {"nhww", "nhw"}, {"uww", "uw"},
      {"passsword", "password"}, {"coool", "cool"},
      // Not Vietnamese.
      {"window", "window"}, {"w", "w"}, {"wifi", "wifi"}, {"canada", "canada"}, {"facebook", "facebook"},
      {"google", "google"}, {"first", "first"}, {"book", "book"}, {"address", "address"}, {"zalo", "zalo"},
      {"email", "email"}, {"project", "project"}, {"meeting", "meeting"}, {"deadline", "deadline"},
      {"internationalization", "internationalization"}, {"dd", "đ"}, {"str", "str"}, {"mix", "mĩ"}, {"", ""},
  };
  int failed = 0;
  for (const auto& c : cases) {
    const auto got = telex::compose(c[0]);
    if (got == c[1]) continue;
    std::printf("%s: %s, wanted %s\n", c[0], got.c_str(), c[1]);
    ++failed;
  }
  const auto check = [&failed](bool ok, const char* what) {
    if (!ok) std::printf("%s\n", what), ++failed;
  };
  for (const char* word : {"người", "Đường", "thuở", "hoặc", "khuỷu", "ẤM", "đ", "quý", "giếng", "nam", "ước", "mưa"})
    check(telex::compose(telex::keysOf(word)) == word, word);
  check(telex::keysOf("bos").empty() && telex::keysOf("ñu").empty(), "keysOf");

  telex::Input input;
  std::string text;
  size_t cursor = 0;
  const auto type = [&](const char* keys) {
    for (; *keys; ++keys)
      if (telex::isLetter(*keys))
        input.type(text, cursor, *keys, 0);
      else
        text.insert(cursor++, 1, *keys);
  };
  type("Mua suwax, tesst Google laf ok");
  check(text == "Mua sữa, test Google là ok", text.c_str());
  // After a deletion, the word goes on from what is left.
  text = "việ", cursor = text.size();
  type("t");
  check(text == "việt", text.c_str());
  // In the middle of a line, and after a word taken back.
  text = "bos x", cursor = 3;
  type("s");
  check(text == "boss x" && cursor == 4, text.c_str());
  text = "a", cursor = 1;
  check(!input.type(text, cursor, 's', 1) && text == "a", "limit");
  if (failed) return 1;
  std::puts("telex ok");
}
