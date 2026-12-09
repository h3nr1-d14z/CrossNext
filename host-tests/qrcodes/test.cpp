#include "../../src/apps_local/qrcodes/QrCore.h"

#include <cstdlib>

using namespace qrcodes;
#define CHECK(x) \
  if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); }

static Entry one(const char* line) {
  Entry e;
  CHECK(parseLine(line, e));
  return e;
}

int main(int argc, char** argv) {
  if (argc == 3) return std::puts(vietQr(findBank(argv[1])->bin, argv[2]).c_str()) < 0;
  CHECK(crc("123456789") == "29B1");
  // The example in NAPAS's VietQR specification.
  CHECK(vietQr("970403", "0011012345678") ==
        "00020101021138570010A00000072701270006970403011300110123456780208QRIBFTTA53037045802VN63049E6F");
  for (const auto& bank : kBanks) {
    CHECK(findBank(bank.name) == &bank && findBank(bank.code) == &bank && findBank(bank.bin) == &bank);
    const std::string code = vietQr(bank.bin, "0123456789");
    CHECK(!damaged(code) && damaged(code.substr(1 + 6).insert(0, "000201")));
  }
  auto e = one("mb bank 0123456789 Chi tiêu\r");
  CHECK(e.title == "MB Bank" && e.detail == "0123456789" && e.note == "Chi tiêu");
  CHECK(e.payload == vietQr("970422", "0123456789"));
  CHECK(one("Viet Capital Bank 99").payload == vietQr("970454", "99"));
  CHECK(one("MB 0123").payload == vietQr("970422", "0123"));
  CHECK(one("VCB 0123 456 789").payload.empty());
  CHECK(one("VCB 0123.456").payload.empty());
  CHECK(one("VCB").payload.empty() && one("VCB ").payload.empty());
  CHECK(one("Nowhere 123").payload.empty());
  e = one("Wi-Fi nhà = WIFI:T:WPA;S:a = b;P:c;;");
  CHECK(e.title == "Wi-Fi nhà" && e.payload == "WIFI:T:WPA;S:a = b;P:c;;");
  CHECK(e.detail == "Password: c");
  CHECK(wifiQr("Nhà", "") == "WIFI:T:nopass;S:Nhà;;");
  CHECK(wifiQr("a;b", "p\\:\",x") == "WIFI:T:WPA;S:a\\;b;P:p\\\\\\:\\\"\\,x;;");
  e = one(wifiLine("Cafe = 2", "pa;ss:wd\\").c_str());
  CHECK(e.title == "Wi-Fi Cafe - 2" && e.payload == wifiQr("Cafe = 2", "pa;ss:wd\\"));
  CHECK(e.detail == "Password: pa;ss:wd\\");
  std::string name;
  CHECK(wifiField(e.payload, 'S', name) && name == "Cafe = 2");
  CHECK(one(wifiLine("#home", "").c_str()).detail == "No password");
  CHECK(one("Web = https://x.y").detail.empty());
  CHECK(one(("MoMo = " + vietQr("970454", "1")).c_str()).payload == vietQr("970454", "1"));
  CHECK(one(("MoMo = " + vietQr("970454", "1") + "0").c_str()).payload.empty());
  const auto all = parse(splitLines("\xEF\xBB\xBF# note\r\n\r\nVCB 1\r\nMB 2"));
  CHECK(all.size() == 2 && all[0].line == 2 && all[0].detail == "1" && all[1].line == 3);
  CHECK(versionFor(std::string(90, 'A')) == 4 && versionFor(std::string(91, 'A')) == 5);
  CHECK(versionFor(std::string(62, 'a')) == 4 && versionFor(std::string(63, 'a')) == 5);
  CHECK(versionFor(std::string(34, '1')) == 1 && versionFor(std::string(35, '1')) == 2);
  CHECK(versionFor(std::string(666, 'a')) == 20 && versionFor(std::string(667, 'a')) == 0);
  std::puts("qrcodes ok");
}
