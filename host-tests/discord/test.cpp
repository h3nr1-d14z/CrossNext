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

  CHECK(clean("\xF0\x9F\x99\x8B Needs 1\xEF\xB8\x8F\xE2\x83\xA3 ắ", 100) == " Needs 1 ắ");
  CHECK(clean("\xE2\x9C\x85 ok \xE2\x9A\xA0 \xE2\x8F\xB0 \xE2\x80\xA6", 20) == " ok   \xE2\x80\xA6");  // check, warning, alarm; ellipsis stays
  CHECK(clean("\na\n\n\nb\n", 10) == "a\nb\n");
  CHECK(clean("a\xE1\xBA", 10) == "a" && clean("\xFF" "b", 10) == "b");
  std::vector<Mention> seen;
  std::string top;
  Sweep sweep;
  const char* tagged = R"({"mentions":[
    {"id":"300000000000000001","channel":"chung","channelId":"555555555555555555","author":"Lan","text":"@Hieu xem PR","why":"mention","createdAt":"2026-12-10T01:00:00Z","parent":{"author":"Minh","text":"PR #12"}},
    {"id":"300000000000000002","channel":"chung","channelId":"bad","author":"Lan","text":"xong rồi","why":"reply","parent":{"author":"","text":""}},
    {"id":"300000000000000003","channel":"x","author":"Lan","text":"no parent","why":"mention","parent":null}],
    "latestId":"300000000000000003","scanned":{"read":40,"total":576}})";
  CHECK(mergeMentions(tagged, seen, top, sweep) == 3);
  CHECK(seen[0].hasParent && seen[0].parentAuthor == "Minh" && seen[0].parentText == "PR #12" && !seen[0].reply);
  CHECK(seen[0].at == 1796864400 && seen[0].channelId == "555555555555555555" && seen[1].channelId.empty());
  CHECK(seen[1].reply && seen[1].hasParent && seen[1].parentText.empty());
  CHECK(!seen[2].hasParent && top == "300000000000000003" && sweep.read == 40 && sweep.total == 576);
  CHECK(mergeMentions(tagged, seen, top, sweep) == 0);
  CHECK(mergeMentions(R"({"error":{"code":"RATE_LIMITED"}})", seen, top, sweep) == -1);
  CHECK(mergeMentions(R"({"mentions":[],"latestId":null})", seen, top, sweep) == 0 && sweep.total == 576);

  CHECK(errorCode(429, R"({"error":{"code":"RATE_LIMITED","message":"x"}})") == "RATE_LIMITED");
  CHECK(errorCode(0, "") == "NO_CONNECTION" && errorCode(500, "<html>") == "HTTP_500");
  CHECK(sendBody("Xin \"chào\"\n") == R"({"text":"Xin \"chào\"\n"})");
  CHECK(sendBody("hi", "555555555555555555", "300000000000000001") ==
        R"({"text":"hi","channelId":"555555555555555555","replyTo":"300000000000000001"})");
  CHECK(sendBody("hi", "x", "") == R"({"text":"hi"})");
  std::vector<Channel> list;
  CHECK(parseChannels(R"({"channels":[{"id":"111111111111111111","name":null,"home":true},
    {"id":"555555555555555555","name":"general","lastAt":"2026-12-10T01:00:00Z"},{"id":"nope","name":"x"}]})", list));
  CHECK(list.size() == 2 && list[0].home && list[0].name.empty() && list[1].name == "general" && list[1].at == 1796864400);
  CHECK(!parseChannels("<html>", list) && list.size() == 2);
  std::vector<std::string> people;
  CHECK(parsePeople(R"({"people":["Lan Anh","lan","Minh","h3nr1.d14z","",42]})", people));
  CHECK(people.size() == 4 && people[0] == "Lan Anh");
  CHECK(tagStart("hi @La") == 3 && tagStart("@") == 0 && tagStart("(@m") == 1);
  CHECK(tagStart("a@b") == std::string::npos && tagStart("@ x") == std::string::npos);
  CHECK(tagStart("@Lan Anh ơi bạn xem giúp mình cái này nhé") == std::string::npos);
  CHECK(tagStart("@La\nok") == std::string::npos);
  CHECK((suggestPeople(people, "la") == std::vector<std::string>{"Lan Anh", "lan"}));
  CHECK((suggestPeople(people, "an") == std::vector<std::string>{"Lan Anh"}));
  CHECK((suggestPeople(people, "d1") == std::vector<std::string>{"h3nr1.d14z"}));
  CHECK((suggestPeople(people, "", 2) == std::vector<std::string>{"Lan Anh", "lan"}));
  CHECK(suggestPeople(people, "zz").empty());
  Brief brief;
  CHECK(parseBrief(R"({"count":5,"mentions":[{"id":"300000000000000009","author":"Lan"},
    {"id":"300000000000000008","author":"Minh"},{"id":"300000000000000007","author":"Lan"},{"id":"bad","author":"x"}]})",
                   brief));
  CHECK(brief.count == 5 && brief.tags.size() == 3);
  CHECK(briefLine(brief, "") == "Discord: 5 tin · Lan, Minh");
  CHECK(briefLine(brief, "300000000000000006") == "Discord: 5 tin · Lan, Minh");
  CHECK(briefLine(brief, "300000000000000007") == "Discord: 2 tin · Lan, Minh");
  CHECK(briefLine(brief, "300000000000000008") == "Discord: Lan nhắc bạn");
  CHECK(briefLine(brief, "300000000000000009").empty());
  CHECK(briefLine(brief, "300000000000000010").empty());
  Brief none;
  CHECK(parseBrief(R"({"count":0,"mentions":[]})", none) && briefLine(none, "").empty());
  CHECK(!parseBrief(R"({"error":{"code":"RATE_LIMITED"}})", none));
  Brief odd;
  CHECK(parseBrief(R"({"count":3,"mentions":[]})", odd) && briefLine(odd, "") == "Discord: 3 tin nhắc bạn");
  std::puts("discord ok");
}
