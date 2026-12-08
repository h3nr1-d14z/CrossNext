#include "../../src/apps_local/prices/PriceCore.h"

#undef NDEBUG
#include <cassert>
#include <ctime>
#include <fstream>
#include <sstream>

// With an id and a saved reply: prints what it reads as. With an id: its address.
int main(int argc, char** argv) {
  using namespace prices;
  if (argc == 3) {
    std::ifstream in(argv[2]);
    std::stringstream body;
    body << in.rdbuf();
    const auto days = parse(argv[1], body.str());
    std::printf("%-10s %-14s %zu days  %s  %s\n", argv[1], nameOf(argv[1], true).c_str(), days.size(),
                days.empty() ? "-" : priceText(argv[1], days.back()).c_str(), changeText(days).c_str());
    return days.empty();
  }
  if (argc == 2) return std::puts(urlOf(argv[1], std::time(nullptr)).c_str()) < 0;

  assert(number(47701.08, 0) == "47.701" && number(999, 0) == "999" && number(1234567, 0) == "1.234.567");
  assert(priceText("g:SJL1L10", 136500000) == "136,5 tr" && priceText("g:SJL1L10", 136000000) == "136 tr");
  assert(priceText("g:SJL1L10", 100000000) == "100 tr");
  assert(priceText("c:BTC", 47701.08) == "$47.701" && priceText("s:FPT", 47.85) == "47,85");
  assert(priceText("y:VND=X", 26040) == "26.040" && priceText("c:SHIB", 0.0000123) == "$0,00001230");
  assert(changeText({100, 102.2}) == "+2,2%" && changeText({100, 99}) == "-1,0%" && changeText({100, 99.99}) == "0,0%");
  assert(changeText({100}).empty());
  assert(customId('s', " hpg ") == "s:HPG" && customId('s', "a&b").empty() && customId('c', "").empty());
  assert(nameOf("s:HPG", true) == "HPG" && nameOf("g:SJL1L10", true) == "Vàng SJC");

  assert((parse("c:BTC", R"([[1,"1","2","0","1.5","9"],[2,"1","2","0","2.5","9"]])") == std::vector<double>{1.5, 2.5}));
  assert((parse("g:X", R"({"history":[{"prices":{"X":{"sell":3}}},{"prices":{"X":{"sell":2}}}]})") ==
          std::vector<double>{2, 3}));
  assert((parse("s:X", R"({"t":[1,2],"c":[4.5, 5]})") == std::vector<double>{4.5, 5}));
  assert((parse("y:X", R"({"chart":{"result":[{"indicators":{"quote":[{"close":[7,null,8]}]}}]}})") ==
          std::vector<double>{7, 8}));
  assert(parse("c:BTC", R"({"code":-1121,"msg":"Invalid symbol."})").empty() && parse("g:X", "<html>").empty());
  std::puts("prices: ok");
}
