#pragma once
// What can be followed, where its price comes from and how it is written.
// No device code: host-tests/prices runs it on a laptop.
//
// An id is a source letter and that source's code: c: coin against the dollar
// (Binance), g: gold (vang.today), s: Vietnamese stock or index (VNDirect),
// y: Yahoo Finance.
#include <ArduinoJson.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace prices {
constexpr size_t kMaxPicked = 4;
constexpr size_t kHistory = 8;  // days, today included

struct Known {
  const char* id;
  const char* app;    // in the app, English
  const char* sleep;  // on the sleep screen, Vietnamese
};
inline constexpr Known kKnown[] = {
    {"c:BTC", "Bitcoin", "Bitcoin"},          {"g:SJL1L10", "SJC gold bar", "Vàng SJC"},
    {"g:SJ9999", "SJC gold ring", "Nhẫn SJC"}, {"g:XAUUSD", "World gold", "Vàng TG"},
    {"y:SI=F", "Silver", "Bạc"},              {"c:ETH", "Ethereum", "Ethereum"},
    {"c:SOL", "Solana", "Solana"},            {"c:BNB", "BNB", "BNB"},
    {"y:VND=X", "US dollar in dong", "USD"},  {"s:VNINDEX", "VN-Index", "VN-Index"},
    {"s:VN30", "VN30", "VN30"},
};

inline std::string nameOf(const std::string& id, bool sleep) {
  for (const auto& k : kKnown)
    if (id == k.id) return sleep ? k.sleep : k.app;
  return id.substr(std::min<size_t>(2, id.size()));
}

// What was typed, as an id. Empty when it cannot be a code.
inline std::string customId(char source, const std::string& typed) {
  std::string code;
  for (const char c : typed) {
    if (c == ' ') continue;
    if (c >= 'a' && c <= 'z')
      code += char(c - 32);
    else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
      code += c;
    else
      return {};
  }
  return code.empty() || code.size() > 10 ? std::string{} : std::string{source, ':'} + code;
}

inline std::string urlOf(const std::string& id, int64_t now) {
  if (id.size() < 3) return {};
  const std::string code = id.substr(2), days = std::to_string(kHistory);
  switch (id[0]) {
    case 'c':
      // Plain http skips a TLS handshake, and nothing here is secret.
      return "http://data-api.binance.vision/api/v3/klines?symbol=" + code + "USDT&interval=1d&limit=" + days;
    case 'g':
      return "https://www.vang.today/api/prices?type=" + code + "&days=" + days;
    case 's':
      // Three weeks: the market closes for days around Tet.
      return "https://dchart-api.vndirect.com.vn/dchart/history?resolution=D&symbol=" + code +
             "&from=" + std::to_string(now - 21 * 86400) + "&to=" + std::to_string(now);
    case 'y':
      return "https://query1.finance.yahoo.com/v8/finance/chart/" + code + "?interval=1d&range=" + days + "d";
  }
  return {};
}

// Daily prices, oldest first; the last one is the price now. Empty on a bad reply.
inline std::vector<double> parse(const std::string& id, const std::string& body) {
  std::vector<double> out;
  JsonDocument doc;
  if (id.size() < 3 || deserializeJson(doc, body)) return out;
  const std::string code = id.substr(2);
  const auto add = [&out](double v) {
    if (std::isfinite(v) && v > 0) out.push_back(v);
  };
  if (id[0] == 'c') {
    for (JsonVariantConst day : doc.as<JsonArrayConst>()) add(std::atof(day[4] | "0"));
  } else if (id[0] == 'g') {
    // The price a shop sells at.
    for (JsonVariantConst day : doc["history"].as<JsonArrayConst>()) add(day["prices"][code]["sell"] | 0.0);
    std::reverse(out.begin(), out.end());
  } else if (id[0] == 's') {
    for (JsonVariantConst v : doc["c"].as<JsonArrayConst>()) add(v | 0.0);
  } else if (id[0] == 'y') {
    const auto result = doc["chart"]["result"][0];
    for (JsonVariantConst v : result["indicators"]["quote"][0]["close"].as<JsonArrayConst>()) add(v | 0.0);
  }
  if (out.size() > kHistory) out.erase(out.begin(), out.end() - kHistory);
  return out;
}

// Vietnamese style: 47.701 and 47,85.
inline std::string number(double v, int decimals) {
  char raw[40];
  std::snprintf(raw, sizeof(raw), "%.*f", decimals, v);
  std::string text = raw;
  const size_t dot = text.find('.');
  const size_t whole = dot == std::string::npos ? text.size() : dot;
  if (dot != std::string::npos) text[dot] = ',';
  for (size_t n = whole; n > 3;) text.insert(n -= 3, ".");
  return text;
}

inline std::string priceText(const std::string& id, double v) {
  if (v >= 1e6) {
    std::string text = number(v / 1e6, 2);  // million dong
    while (text.back() == '0') text.pop_back();
    if (text.back() == ',') text.pop_back();
    return text + " tr";
  }
  const bool dollars = id[0] == 'c' || id == "g:XAUUSD" || (id[0] == 'y' && id != "y:VND=X");
  return (dollars ? "$" : "") + number(v, v >= 1000 ? 0 : v >= 1 ? 2 : v >= 0.01 ? 4 : 8);
}

// Since the day before: "+2,2%", or empty with nothing to compare to.
inline std::string changeText(const std::vector<double>& days) {
  if (days.size() < 2) return {};
  const double percent = (days.back() / days[days.size() - 2] - 1) * 100;
  const std::string size = number(std::fabs(percent), 1);
  return size == "0,0" ? size + "%" : (percent < 0 ? "-" : "+") + size + "%";
}
}  // namespace prices
