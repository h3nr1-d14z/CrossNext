#pragma once
#include <ArduinoJson.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

// The reader's side of the Discord relay contract: GET and POST /v1/messages,
// a device key in /discord.json. Everything that comes back is shown, never acted on.
namespace discord {
constexpr const char* kConfig = "/discord.json";
constexpr size_t kKeep = 60;       // messages held in memory
constexpr size_t kMaxText = 500;   // as the relay promises
constexpr size_t kMaxSend = 1900;  // the relay's limit

struct Config {
  std::string url, key, title;
  int poll = 60;  // seconds between reads while the app is open
};

struct Message {
  std::string id, author, text;
  int64_t at = 0;  // unix seconds, 0 when unknown
  bool bot = false;
};

// A message anywhere in the server that tagged the user or answered them,
// with the message it answers when it is a reply.
struct Mention {
  std::string id, channel, channelId, author, text;
  std::string parentAuthor, parentText;  // both empty when it answers nothing
  bool reply = false;                    // answers the user, rather than a tag
  bool hasParent = false;
  int64_t at = 0;
};
constexpr size_t kKeepMentions = 100;

// A channel of the server the reader can open: home first, then the busiest.
struct Channel {
  std::string id, name;
  int64_t at = 0;  // its newest message, 0 when unknown
  bool home = false;
};
constexpr size_t kMaxChannels = 80;

struct Sweep {
  int read = 0, total = 0;  // channels the relay has looked at so far
};

inline bool idOk(const std::string& id) {
  if (id.size() < 17 || id.size() > 20) return false;
  for (const char c : id)
    if (c < '0' || c > '9') return false;
  return true;
}

// Ids are numbers too long for a double: compare as digit strings.
inline bool newer(const std::string& a, const std::string& b) {
  return a.size() != b.size() ? a.size() > b.size() : a > b;
}

inline bool parseConfig(const std::string& text, Config& out) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) return false;
  out.url = doc["url"] | "";
  out.key = doc["key"] | "";
  out.title = doc["title"] | "Discord";
  out.poll = doc["poll"] | 60;
  if (out.poll < 20) out.poll = 20;
  while (!out.url.empty() && out.url.back() == '/') out.url.pop_back();
  // Plain http only for a relay on this computer, as in a test.
  const bool local = out.url.rfind("http://127.0.0.1:", 0) == 0;
  return (out.url.rfind("https://", 0) == 0 || local) && out.key.size() >= 32;
}

// Unix seconds from "2026-12-09T07:30:00Z" or "...00.000Z".
inline int64_t parseTime(const char* text) {
  int y, mo, d, h, mi, s;
  if (!text || std::sscanf(text, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
  // Days from civil, so the device's time zone plays no part.
  y -= mo <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return days * 86400 + h * 3600 + mi * 60 + s;
}

// Keeps printable text and line breaks, and at most `max` code points. Emoji
// go: the reader's fonts have none (4-byte sequences, joiners, variation marks).
inline std::string clean(const char* text, size_t max) {
  std::string out;
  size_t points = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(text ? text : "");
  while (*p) {
    const size_t want = *p < 0x80 ? 1 : (*p & 0xe0) == 0xc0 ? 2 : (*p & 0xf0) == 0xe0 ? 3 : (*p & 0xf8) == 0xf0 ? 4 : 0;
    size_t len = want ? want : 1;
    for (size_t n = 1; n < len; ++n)
      if ((p[n] & 0xc0) != 0x80) len = n;  // a broken sequence is dropped whole
    const bool control =
        len != want || (len == 1 && ((*p < 0x20 && *p != '\n') || *p == 0x7f));
    const bool emoji = len == 4 || (len == 3 && ((p[0] == 0xef && p[1] == 0xb8 && p[2] == 0x8f) ||   // U+FE0F
                                                 (p[0] == 0xe2 && p[1] == 0x83 && p[2] == 0xa3) ||   // U+20E3
                                                 (p[0] == 0xe2 && p[1] == 0x80 && p[2] == 0x8d) ||  // U+200D
                                                 // U+2300-23FF, U+2600-27BF, U+2B00-2BFF: clocks, signs, dingbats
                                                 (p[0] == 0xe2 && ((p[1] >= 0x8c && p[1] <= 0x8f) ||
                                                                   (p[1] >= 0x98 && p[1] <= 0x9e) ||
                                                                   (p[1] >= 0xac && p[1] <= 0xaf)))));
    // One line break at a time: the list draws an empty line as a missing glyph.
    const bool blank = *p == '\n' && (out.empty() || out.back() == '\n');
    if (!control && !emoji && !blank) {
      if (++points > max) break;
      out.append(reinterpret_cast<const char*>(p), len);
    }
    p += len;
  }
  return out;
}

// Adds what a GET answered to `held`, oldest first, without repeats. Returns the
// number of new messages, or -1 when the answer is not the contract's shape.
inline int merge(const std::string& body, std::vector<Message>& held, std::string& latest) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["messages"].is<JsonArrayConst>()) return -1;
  int added = 0;
  for (JsonVariantConst m : doc["messages"].as<JsonArrayConst>()) {
    Message msg;
    msg.id = m["id"] | "";
    if (!idOk(msg.id) || (!held.empty() && !newer(msg.id, held.back().id))) continue;
    msg.author = clean(m["author"] | "?", 64);
    msg.text = clean(m["text"] | "", kMaxText);
    msg.at = parseTime(m["createdAt"] | "");
    msg.bot = m["isBot"] | false;
    held.push_back(std::move(msg));
    ++added;
  }
  if (held.size() > kKeep) held.erase(held.begin(), held.end() - kKeep);
  const std::string top = doc["latestId"] | "";
  if (idOk(top) && (latest.empty() || newer(top, latest))) latest = top;
  return added;
}

// Adds what GET /v1/mentions answered, oldest first, without repeats. Returns
// the number of new mentions, or -1 when the answer is not the contract's shape.
inline int mergeMentions(const std::string& body, std::vector<Mention>& held, std::string& latest, Sweep& sweep) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["mentions"].is<JsonArrayConst>()) return -1;
  int added = 0;
  for (JsonVariantConst m : doc["mentions"].as<JsonArrayConst>()) {
    Mention one;
    one.id = m["id"] | "";
    if (!idOk(one.id) || (!held.empty() && !newer(one.id, held.back().id))) continue;
    one.channel = clean(m["channel"] | "", 64);
    one.channelId = m["channelId"] | "";
    if (!idOk(one.channelId)) one.channelId.clear();
    one.author = clean(m["author"] | "?", 64);
    one.text = clean(m["text"] | "", kMaxText);
    one.reply = std::string(m["why"] | "") == "reply";
    one.at = parseTime(m["createdAt"] | "");
    if (m["parent"].is<JsonObjectConst>()) {
      one.hasParent = true;
      one.parentAuthor = clean(m["parent"]["author"] | "", 64);
      one.parentText = clean(m["parent"]["text"] | "", kMaxText);
    }
    held.push_back(std::move(one));
    ++added;
  }
  if (held.size() > kKeepMentions) held.erase(held.begin(), held.end() - kKeepMentions);
  const std::string top = doc["latestId"] | "";
  if (idOk(top) && (latest.empty() || newer(top, latest))) latest = top;
  sweep.read = doc["scanned"]["read"] | sweep.read;
  sweep.total = doc["scanned"]["total"] | sweep.total;
  return added;
}

// Fills `out` from GET /v1/channels; false when the body is not that.
inline bool parseChannels(const std::string& body, std::vector<Channel>& out) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["channels"].is<JsonArrayConst>()) return false;
  out.clear();
  for (JsonVariantConst c : doc["channels"].as<JsonArrayConst>()) {
    Channel one;
    one.id = c["id"] | "";
    if (!idOk(one.id) || out.size() >= kMaxChannels) continue;
    one.name = clean(c["name"] | "", 48);
    one.home = c["home"] | false;
    one.at = parseTime(c["lastAt"] | "");
    out.push_back(std::move(one));
  }
  return true;
}

// People to tag, newest first, from GET /v1/people.
constexpr size_t kMaxPeople = 300;
inline bool parsePeople(const std::string& body, std::vector<std::string>& out) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["people"].is<JsonArrayConst>()) return false;
  out.clear();
  for (JsonVariantConst p : doc["people"].as<JsonArrayConst>()) {
    std::string name = clean(p | "", 48);
    if (!name.empty() && out.size() < kMaxPeople) out.push_back(std::move(name));
  }
  return true;
}

// The "@na" being typed at the end of `before`: where its "@" is, or npos.
// The "@" starts the text or follows a space, so "a@b.com" is no tag; a name
// may hold spaces ("@Lan A"), up to 32 bytes after the "@".
inline size_t tagStart(const std::string& before) {
  const size_t at = before.rfind('@');
  if (at == std::string::npos || before.size() - at > 33) return std::string::npos;
  if (at > 0 && before[at - 1] != ' ' && before[at - 1] != '\n' && before[at - 1] != '(') return std::string::npos;
  if (before.find('\n', at) != std::string::npos) return std::string::npos;
  if (before.size() - at > 1 && before[at + 1] == ' ') return std::string::npos;
  return at;
}

inline char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline bool startsWithFold(const std::string& s, size_t from, const std::string& prefix) {
  if (s.size() - from < prefix.size()) return false;
  for (size_t i = 0; i < prefix.size(); i++)
    if (lowerAscii(s[from + i]) != lowerAscii(prefix[i])) return false;
  return true;
}

// Up to `most` names for what follows the "@": names that start with it
// first, then names with a later word that does; each group newest first.
inline std::vector<std::string> suggestPeople(const std::vector<std::string>& people, const std::string& typed,
                                              size_t most = 3) {
  std::vector<std::string> first, later;
  for (const auto& name : people) {
    if (startsWithFold(name, 0, typed)) {
      if (first.size() < most) first.push_back(name);
      continue;
    }
    for (size_t i = 1; i < name.size() && later.size() < most; i++)
      if ((name[i - 1] == ' ' || name[i - 1] == '.' || name[i - 1] == '_') && startsWithFold(name, i, typed)) {
        later.push_back(name);
        break;
      }
    if (first.size() >= most) break;
  }
  for (auto& name : later)
    if (first.size() < most) first.push_back(std::move(name));
  return first;
}

// The relay's stable error code, or a stand-in from the HTTP status.
inline std::string errorCode(int status, const std::string& body) {
  JsonDocument doc;
  if (!deserializeJson(doc, body)) {
    const char* code = doc["error"]["code"] | "";
    if (*code) return clean(code, 32);
  }
  if (status <= 0) return "NO_CONNECTION";
  char text[24];
  std::snprintf(text, sizeof(text), "HTTP_%d", status);
  return text;
}

// Empty `channelId` is the home channel; `replyTo` makes it a reply.
inline std::string sendBody(const std::string& text, const std::string& channelId = {},
                            const std::string& replyTo = {}) {
  JsonDocument doc;
  doc["text"] = text;
  if (idOk(channelId)) doc["channelId"] = channelId;
  if (idOk(replyTo)) doc["replyTo"] = replyTo;
  std::string out;
  serializeJson(doc, out);
  return out;
}

// What GET /v1/mentions/brief answered: who tagged the user lately, newest
// first, and how many there were in all since the id it was asked after.
struct Brief {
  struct Tag {
    std::string id, author;
  };
  int count = 0;
  std::vector<Tag> tags;  // at most kBriefTags
};
constexpr size_t kBriefTags = 20;

inline bool parseBrief(const std::string& body, Brief& out) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["mentions"].is<JsonArrayConst>()) return false;
  Brief brief;
  brief.count = doc["count"] | 0;
  for (JsonVariantConst m : doc["mentions"].as<JsonArrayConst>()) {
    if (brief.tags.size() == kBriefTags) break;
    Brief::Tag tag{m["id"] | "", clean(m["author"] | "?", 32)};
    if (idOk(tag.id)) brief.tags.push_back(std::move(tag));
  }
  if (brief.count < int(brief.tags.size())) brief.count = int(brief.tags.size());
  out = std::move(brief);
  return true;
}

// The sleep screen's line about tags the app has not shown yet, "" for none.
// `seen` is the newest mention the app has shown; the brief may be older than
// that, so only tags after it count.
inline std::string briefLine(const Brief& brief, const std::string& seen) {
  int fresh = 0;
  std::vector<std::string> names;
  for (const auto& tag : brief.tags) {
    if (!seen.empty() && !newer(tag.id, seen)) break;  // newest first
    ++fresh;
    if (names.size() < 2 && std::find(names.begin(), names.end(), tag.author) == names.end())
      names.push_back(tag.author);
  }
  // Past the ids it holds, the brief's own count is all there is to go on.
  if (fresh == int(brief.tags.size())) fresh = brief.count;
  if (fresh <= 0) return {};
  if (fresh == 1 && !names.empty()) return "Discord: " + names[0] + " nhắc bạn";
  // Short: a full row is about 36 letters, and the names are what matter.
  std::string line = "Discord: " + std::to_string(fresh) + " tin";
  if (names.empty()) line += " nhắc bạn";
  for (size_t n = 0; n < names.size(); ++n) line += (n ? ", " : " · ") + names[n];
  return line;
}
}  // namespace discord
