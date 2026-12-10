#include "../../src/apps_local/discord/DiscordCore.h"

#include <cstdlib>

using namespace discord;
#define CHECK(x) \
  if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); }

int main() {
  Config c;
  CHECK(parseConfig(R"({"url":"https://r.example.dev/","key":"0123456789abcdef0123456789abcdef0123","poll":5})", c));
  CHECK(c.url == "https://r.example.dev" && c.poll == 20 && c.title == "Discord");
  CHECK(!parseConfig(R"({"url":"http://r.example.dev","key":"0123456789abcdef0123456789abcdef0123"})", c));
  CHECK(!parseConfig(R"({"url":"https://r.example.dev","key":"short"})", c));
  CHECK(!parseConfig("not json", c));

  CHECK(parseTime("1970-01-01T00:00:00Z") == 0);
  CHECK(parseTime("2026-12-09T07:30:00.000Z") == 1796801400);
  CHECK(parseTime("2000-02-29T12:00:00Z") == 951825600);
  CHECK(parseTime("nonsense") == 0 && parseTime(nullptr) == 0);

  CHECK(newer("100000000000000010", "100000000000000009") && newer("1000000000000000000", "999999999999999999"));
  CHECK(clean("a\x01" "b\x1b[31m\nc\x7f", 100) == "ab[31m\nc");
  CHECK(clean("ắắắ", 2) == "ắắ");

  std::vector<Message> held;
  std::string latest;
  const char* first = R"({"messages":[
    {"id":"100000000000000001","author":"Lan","isBot":false,"text":"một","createdAt":"2026-12-09T07:30:00Z"},
    {"id":"100000000000000002","author":"Bot","isBot":true,"text":"hai","createdAt":"2026-12-09T07:31:00Z"}],
    "latestId":"100000000000000002","serverTime":"2026-12-09T07:31:05Z"})";
  CHECK(merge(first, held, latest) == 2);
  CHECK(held.size() == 2 && held[1].bot && held[0].text == "một" && latest == "100000000000000002");
  CHECK(merge(first, held, latest) == 0);  // a repeat adds nothing
  CHECK(merge(R"({"messages":[],"latestId":"100000000000000002"})", held, latest) == 0);
  CHECK(merge(R"({"error":{"code":"RATE_LIMITED"}})", held, latest) == -1);
  for (int n = 0; n < 70; ++n) {
    char body[160];
    std::snprintf(body, sizeof(body), R"({"messages":[{"id":"2000000000000000%02d","author":"x","text":"t"}],"latestId":"2000000000000000%02d"})", n, n);
    CHECK(merge(body, held, latest) == 1);
  }
  CHECK(held.size() == kKeep && held.back().id == "200000000000000069" && latest == held.back().id);

  CHECK(errorCode(429, R"({"error":{"code":"RATE_LIMITED","message":"x"}})") == "RATE_LIMITED");
  CHECK(errorCode(0, "") == "NO_CONNECTION" && errorCode(500, "<html>") == "HTTP_500");
  CHECK(sendBody("Xin \"chào\"\n") == R"({"text":"Xin \"chào\"\n"})");
  std::puts("discord ok");
}
