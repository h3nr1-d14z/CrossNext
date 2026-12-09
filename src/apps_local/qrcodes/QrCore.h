#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// /qr.txt on the card, one code a line:
//   MB 0123456789 Note        a bank account, turned into a VietQR code
//   Home Wi-Fi = WIFI:...     any other code: its name, then what it holds
// Lines that start with # are left alone.
namespace qrcodes {
struct Bank {
  const char *bin, *name, *code;
};
// Banks that take transfers by VietQR (api.vietqr.io/v2/banks, December 2026).
inline constexpr Bank kBanks[] = {
    {"970436", "Vietcombank", "VCB"},
    {"970422", "MB Bank", "MB"},
    {"970407", "Techcombank", "TCB"},
    {"970418", "BIDV", "BIDV"},
    {"970415", "VietinBank", "ICB"},
    {"970405", "Agribank", "VBA"},
    {"970416", "ACB", "ACB"},
    {"970432", "VPBank", "VPB"},
    {"970423", "TPBank", "TPB"},
    {"970403", "Sacombank", "STB"},
    {"970441", "VIB", "VIB"},
    {"970437", "HDBank", "HDB"},
    {"970443", "SHB", "SHB"},
    {"970426", "MSB", "MSB"},
    {"970448", "OCB", "OCB"},
    {"970440", "SeABank", "SEAB"},
    {"970449", "LPBank", "LPB"},
    {"970431", "Eximbank", "EIB"},
    {"546034", "CAKE", "CAKE"},
    {"963388", "Timo", "TIMO"},
    {"546035", "Ubank", "UBANK"},
    {"970425", "ABBANK", "ABB"},
    {"970409", "Bac A Bank", "BAB"},
    {"970438", "BaoViet Bank", "BVB"},
    {"970444", "CBBank", "CBB"},
    {"422589", "CIMB", "CIMB"},
    {"970446", "Co-opBank", "COOP"},
    {"970434", "Indovina Bank", "IVB"},
    {"668888", "KBank", "KBANK"},
    {"970452", "KienlongBank", "KLB"},
    {"970414", "MBV", "MBV"},
    {"970428", "Nam A Bank", "NAB"},
    {"970419", "NCB", "NCB"},
    {"970430", "PGBank", "PGB"},
    {"970412", "PVcomBank", "PVCB"},
    {"970400", "SaigonBank", "SGICB"},
    {"970429", "SCB", "SCB"},
    {"970424", "Shinhan Bank", "SHBVN"},
    {"970427", "VietABank", "VAB"},
    {"970433", "VietBank", "VIETBANK"},
    {"970454", "Viet Capital Bank", "BVBANK"},
    {"970457", "Woori Bank", "WOORI"},
};
inline constexpr int kBankCount = sizeof(kBanks) / sizeof(kBanks[0]);

struct Entry {
  size_t line = 0;  // in the file
  std::string title, detail, note;
  std::string payload;  // empty when the line cannot be used: detail says why
};

// Letters and digits only, upper case: "MB Bank" and "mbbank" are the same.
inline std::string plain(const std::string& text) {
  std::string out;
  for (const unsigned char c : text)
    if (c < 128 && std::isalnum(c)) out += static_cast<char>(std::toupper(c));
  return out;
}

inline const Bank* findBank(const std::string& text) {
  const std::string key = plain(text);
  if (key.empty()) return nullptr;
  for (const auto& bank : kBanks)
    if (key == bank.bin || key == bank.code || key == plain(bank.name)) return &bank;
  return nullptr;
}

inline bool validAccount(const std::string& text) {
  if (text.empty() || text.size() > 19) return false;
  for (const unsigned char c : text)
    if (c >= 128 || !std::isalnum(c)) return false;
  return true;
}

inline std::string field(const char* id, const std::string& value) {
  char head[8];
  std::snprintf(head, sizeof(head), "%.2s%02u", id, static_cast<unsigned>(value.size() % 100));
  return head + value;
}

inline std::string crc(const std::string& text) {
  uint16_t sum = 0xFFFF;
  for (const unsigned char c : text) {
    sum ^= static_cast<uint16_t>(c << 8);
    for (int bit = 0; bit < 8; ++bit) sum = static_cast<uint16_t>(sum & 0x8000 ? (sum << 1) ^ 0x1021 : sum << 1);
  }
  char out[5];
  std::snprintf(out, sizeof(out), "%04X", sum);
  return out;
}

// NAPAS VietQR: a transfer to an account, the payer types the amount.
inline std::string vietQr(const char* bin, const std::string& account) {
  const std::string to = field("00", bin) + field("01", account);
  std::string out = field("00", "01") + field("01", "11") +
                    field("38", field("00", "A000000727") + field("01", to) + field("02", "QRIBFTTA")) +
                    field("53", "704") + field("58", "VN") + "6304";
  return out + crc(out);
}

// A payment code that lost a character on the way must not be shown.
inline bool damaged(const std::string& payload) {
  if (payload.compare(0, 6, "000201") != 0) return false;
  if (payload.size() < 14) return true;
  const size_t body = payload.size() - 4;
  if (payload.compare(body - 4, 4, "6304") != 0) return true;
  std::string sum = payload.substr(body);
  for (auto& c : sum) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return sum != crc(payload.substr(0, body));
}

inline std::string trim(const std::string& text) {
  const size_t from = text.find_first_not_of(" \t\r");
  return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

inline std::vector<std::string> splitLines(const std::string& text) {
  std::vector<std::string> lines;
  for (size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    lines.push_back(text.substr(at, end - at));
    if (!lines.back().empty() && lines.back().back() == '\r') lines.back().pop_back();
    at = end + 1;
  }
  return lines;
}

// A code that joins a Wi-Fi network: WPA, or open when there is no password.
inline std::string wifiEscape(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
    out += c;
  }
  return out;
}

inline std::string wifiQr(const std::string& name, const std::string& password) {
  if (password.empty()) return "WIFI:T:nopass;S:" + wifiEscape(name) + ";;";
  return "WIFI:T:WPA;S:" + wifiEscape(name) + ";P:" + wifiEscape(password) + ";;";
}

// How the network is saved in /qr.txt; '=' would move where the label ends.
inline std::string wifiLine(const std::string& name, const std::string& password) {
  std::string title = "Wi-Fi " + name;
  std::replace(title.begin(), title.end(), '=', '-');
  return title + " = " + wifiQr(name, password);
}

// One field of a Wi-Fi code, unescaped: shown under it for guests who type.
inline bool wifiField(const std::string& payload, const char key, std::string& out) {
  if (payload.compare(0, 5, "WIFI:") != 0) return false;
  size_t at = 5;
  while (at < payload.size()) {
    const char name = payload[at];
    const bool wanted = at + 1 < payload.size() && payload[at + 1] == ':' && name == key;
    std::string value;
    at += 2;
    for (; at < payload.size() && payload[at] != ';'; ++at) {
      if (payload[at] == '\\' && at + 1 < payload.size()) ++at;
      value += payload[at];
    }
    ++at;
    if (wanted) {
      out = value;
      return true;
    }
  }
  return false;
}

inline bool parseLine(const std::string& raw, Entry& out) {
  const std::string line = trim(raw);
  if (line.empty() || line[0] == '#') return false;
  out = {};
  const size_t equals = line.find(" = ");
  if (equals != std::string::npos) {
    out.title = trim(line.substr(0, equals));
    out.payload = trim(line.substr(equals + 3));
    if (damaged(out.payload)) {
      out.payload.clear();
      out.detail = "This payment code is damaged";
    } else if (std::string type, password; wifiField(out.payload, 'T', type)) {
      out.detail = type == "nopass" ? "No password"
                   : wifiField(out.payload, 'P', password) ? "Password: " + password
                                                           : "";
    }
    return true;
  }
  // A bank name may be up to three words; the longest match wins.
  const Bank* bank = nullptr;
  size_t rest = 0, at = 0;
  for (int word = 0; word < 3 && at != std::string::npos; ++word) {
    at = line.find_first_of(" \t", at);
    if (at == std::string::npos) break;
    if (const Bank* match = findBank(line.substr(0, at))) {
      bank = match;
      rest = at;
    }
    at = line.find_first_not_of(" \t", at);
  }
  if (!bank) {
    out.title = line;
    out.detail = "Bank not recognised";
    return true;
  }
  const std::string tail = trim(line.substr(rest));
  const size_t gap = tail.find_first_of(" \t");
  const std::string account = tail.substr(0, gap);
  out.title = bank->name;
  if (!validAccount(account)) {
    out.detail = "Check the account number: " + account;
    return true;
  }
  out.detail = account;
  if (gap != std::string::npos) out.note = trim(tail.substr(gap));
  // A number typed with spaces would lose its end and pay someone else.
  if (!out.note.empty() && std::isdigit(static_cast<unsigned char>(out.note[0]))) {
    out.detail = "Write the number without spaces";
    out.note.clear();
    return true;
  }
  out.payload = vietQr(bank->bin, account);
  return true;
}

inline std::vector<Entry> parse(const std::vector<std::string>& lines) {
  std::vector<Entry> out;
  Entry entry;
  for (size_t n = 0; n < lines.size(); ++n)
    if (parseLine(lines[n], entry)) {
      entry.line = n;
      out.push_back(entry);
    }
  return out;
}

// The smallest QR version, at medium error correction, that holds the text; 0 for none.
inline int versionFor(const std::string& text) {
  static constexpr uint16_t words[] = {16,  28,  44,  64,  86,  108, 124, 154, 182, 216,
                                       254, 290, 334, 365, 415, 453, 507, 563, 627, 669};
  bool digits = true, letters = true;
  for (const char c : text) {
    const bool digit = c >= '0' && c <= '9';
    digits = digits && digit;
    letters = letters && (digit || (c >= 'A' && c <= 'Z') || (c && std::string(" $%*+-./:").find(c) != std::string::npos));
  }
  const size_t n = text.size();
  for (int version = 1; version <= 20; ++version) {
    const bool small = version < 10;
    const size_t bits = digits    ? 4 + (small ? 10 : 12) + n / 3 * 10 + (n % 3 ? n % 3 * 3 + 1 : 0)
                        : letters ? 4 + (small ? 9 : 11) + n / 2 * 11 + n % 2 * 6
                                  : 4 + (small ? 8 : 16) + n * 8;
    if (bits <= words[version - 1] * 8u) return version;
  }
  return 0;
}
}  // namespace qrcodes
