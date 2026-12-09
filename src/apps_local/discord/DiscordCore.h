#pragma once
#include <ArduinoJson.h>

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

// The reader's side of the Discord relay contract: GET and POST /v1/messages,
// a device key in /discord.json. Everything that comes back is shown, never acted on.
namespace discord {
constexpr const char* kConfig = "/discord.json";
constexpr size_t kKeep = 40;       // messages held in memory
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

// Keeps printable text and line breaks, and at most `max` code points.
inline std::string clean(const char* text, size_t max) {
  std::string out;
  size_t points = 0;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text ? text : ""); *p; ++p) {
    if ((*p < 0x20 && *p != '\n') || *p == 0x7f) continue;
    if ((*p & 0xc0) != 0x80 && ++points > max) break;
    out += static_cast<char>(*p);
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

inline std::string sendBody(const std::string& text) {
  JsonDocument doc;
  doc["text"] = text;
  std::string out;
  serializeJson(doc, out);
  return out;
}
}  // namespace discord
