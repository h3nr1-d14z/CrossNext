#include "../../src/apps_local/comics/ComicNames.h"

#include <cassert>
#include <cstdio>

int main() {
  using namespace comics;
  assert(seriesOf("Saga 012") == "Saga" && volumeOf("Saga 012") == "012");
  assert(seriesOf("Saga ngang 012") == "Saga ngang");
  assert(seriesOf("Thu nghiem 02 Chuong 10") == "Thu nghiem" && volumeOf("Thu nghiem 02 Chuong 10") == "02 Chuong 10");
  assert(seriesOf("One shot") == "One shot" && volumeOf("One shot") == "One shot");
  assert(seriesOf("20 nam sau 01") == "20 nam sau");
  assert(seriesOf("Phan 2 01") == "Phan 2");
  assert(stemOf("/Comics/A b 01.xtch") == "A b 01");
  std::vector<Entry> out;
  assert(parse("<c><i><t>A</t><u>/k/A</u><a>3 tap</a><d/></i><i><t>A 01</t><u>/k/A/1</u><a></a></i>"
               "<i><t>../x</t><u>/k/x</u></i></c>", out));
  assert(out.size() == 2 && out[0].folder && out[0].note == "3 tap" && !out[1].folder && out[1].url == "/k/A/1");
  assert(parse("<c></c>", out) && !parse("<html>login</html>", out) && !parse("<c><i><t>A", out));
  std::puts("comics: ok");
}
