#include <chrono>
#include <cstdio>
#include <cstring>

#include "../../src/apps_local/tienlen/TienLenCore.h"
using namespace tienlen;

static int failures = 0;
#define CHECK(x) \
  if (!(x)) { ++failures; std::printf("line %d: %s\n", __LINE__, #x); }

// "3s 10h 2d": s c d h from low to high.
static Cards C(const char* text) {
  Cards out = 0;
  while (*text) {
    if (*text == ' ') { ++text; continue; }
    const char* ranks = "3456789TJQKA2";
    const int r = int(std::strchr(ranks, text[0]) - ranks), s = int(std::strchr("scdh", text[1]) - "scdh");
    out |= cardBit(r * 4 + s);
    text += 2;
  }
  return out;
}

// Plays the lowest single or the first thing that beats the table.
static Cards naive(const Game& g) {
  const Cards h = g.hand[g.turn];
  for (Cards c = h; c; c &= c - 1) if (legal(g, g.turn, c & (~c + 1))) return c & (~c + 1);
  for (int r = 0; r < 13; ++r)
    for (int m = 1; m < 16; ++m) {
      const Cards p = Cards(m) << (r * 4);
      if (!(p & ~h) && legal(g, g.turn, p)) return p;
    }
  return 0;
}

int main() {
  CHECK(classify(C("3s3h")).kind == Kind::Pair);
  CHECK(classify(C("3s4h")).kind == Kind::None);
  CHECK(classify(C("3s4h5d")).kind == Kind::Straight);
  CHECK(classify(C("QsKhAd")).kind == Kind::Straight);
  CHECK(classify(C("KsAh2d")).kind == Kind::None);
  CHECK(classify(C("As2h3d")).kind == Kind::None);
  CHECK(classify(C("3s3c4s4c5s5c")).kind == Kind::PairRun);
  CHECK(classify(C("3s3c4s4c")).kind == Kind::None);
  CHECK(classify(C("KsKcAsAc2s2c")).kind == Kind::None);
  CHECK(classify(C("3s3c3d4s5s5c")).kind == Kind::None);
  CHECK(beats(C("8h"), C("8d")) && !beats(C("8s"), C("8d")));
  CHECK(beats(C("8s8h"), C("8c8d")) && !beats(C("8c8d"), C("8s8h")));
  CHECK(beats(C("4s5s6h"), C("4h5h6s")) && !beats(C("4s5s6s7s"), C("3s4d5d")));
  const Cards run3 = C("3s3c4s4c5s5c"), run3b = C("4d4h5d5h6s6c"), run4 = C("6s6c7s7c8s8c9s9c"), quad = C("7s7c7d7h");
  CHECK(beats(run3, C("2h")) && !beats(run3, C("2s2h")) && !beats(run3, C("Ah")));
  CHECK(beats(run3b, run3) && !beats(run3, run3b));
  CHECK(beats(quad, C("2h")) && beats(quad, C("2s2h")) && beats(quad, run3) && !beats(quad, run4) && !beats(quad, C("AsAh")));
  CHECK(beats(C("8s8c8d8h"), quad) && !beats(quad, C("8s8c8d8h")));
  CHECK(beats(run4, quad) && beats(run4, C("2s2h")) && beats(run4, run3) && !beats(run4, C("2s2c2h")));
  CHECK(penalty(C("2s2h")) == 9 && penalty(C("2d")) == 6 && penalty(C("Ah")) == 0);
  CHECK(whiteWin(C("3s4s5s6s7s8s9sTsJsQsKsAsAh")) == White::Dragon);
  CHECK(whiteWin(C("2s2c2d2h3s4s5s6s8s9sTsJsQs")) == White::FourTwos);
  CHECK(whiteWin(C("3s3c4s4c5s5c6s6c7s7cTsJsQs")) == White::FivePairRun);
  CHECK(whiteWin(C("3s3c5s5c7s7c9s9cJsJcKsKcAs")) == White::SixPairs);

  // A chop over a chop: the last one caught pays for both.
  Game g{};
  g.hand[0] = C("2h9s3h"); g.hand[1] = run3 | C("Ks"); g.hand[2] = quad | C("Kc"); g.hand[3] = C("Kd4d");
  CHECK(play(g, C("2h")) && play(g, run3) && play(g, quad));
  CHECK(g.pot == 12 && g.potFrom == 1 && g.potTo == 2);
  CHECK(pass(g) && pass(g) && pass(g));
  CHECK(g.turn == 2 && !g.table && g.delta[2] == 12 && g.delta[1] == -12 && !pass(g));
  // Four pairs in a row come back in after passing; nothing else does.
  g = Game{};
  g.hand[0] = run4 | C("3s"); g.hand[1] = C("2s3c"); g.hand[2] = C("3d4d"); g.hand[3] = C("2h3h"); g.turn = 3;
  g.table = C("Ts"); g.tableSeat = 2; g.hand[3] |= C("Js");
  CHECK(play(g, C("Js")) && pass(g) && play(g, C("2s")) && pass(g) && play(g, C("2h")));
  CHECK(g.turn == 0 && g.passed[0] && !legal(g, 0, C("3s")) && play(g, run4));
  CHECK(g.pot == 6 && g.potFrom == 3);

  // Strength and soundness: the opponent in one rotating seat against three naive ones.
  int wins = 0, hands = 0, white = 0; long points = 0, turns = 0; double worst = 0, spent = 0;
  for (uint32_t seed = 1; seed <= 4000; ++seed) {
    newSession(g, seed * 2654435761u);
    const int smart = int(seed % 4);
    CHECK(valid(g));
    int guard = 0;
    while (!g.over && ++guard < 500) {
      Cards m;
      if (g.turn == smart) {
        const auto t = std::chrono::steady_clock::now();
        m = decide(g);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
        spent += us; ++turns; if (us > worst) worst = us;
      } else m = naive(g);
      if (!(m ? play(g, m) : pass(g))) { CHECK(false); break; }
      if (!g.over) CHECK(valid(g));
    }
    CHECK(g.over);
    int sum = 0; for (int s = 0; s < 4; ++s) sum += g.delta[s];
    CHECK(sum == 0);
    if (g.white != White::None) { ++white; continue; }
    ++hands; wins += g.winner == smart; points += g.delta[smart];
  }
  std::printf("against naive: won %.1f%% of %d, %.1f points a hand; %d white wins; decide %.0f us mean, %.0f us worst\n",
              100.0 * wins / hands, hands, double(points) / hands, white, spent / turns, worst);
  CHECK(wins * 100 > hands * 45);

  // Four opponents together: twos still in hand at the end should be uncommon.
  long caughtTwos = 0, left = 0, chopsSeen = 0, moves = 0;
  for (uint32_t seed = 1; seed <= 2000; ++seed) {
    newSession(g, seed * 40503u);
    while (!g.over) {
      const Cards m = decide(g); ++moves;
      if (m && g.table && chops(m, g.table)) ++chopsSeen;
      if (!(m ? play(g, m) : pass(g))) { CHECK(false); break; }
    }
    for (int s = 0; s < 4; ++s) { caughtTwos += __builtin_popcount(inRank(g.hand[s], kTwo)); left += count(g.hand[s]); }
  }
  std::printf("self play: %.1f turns, %.2f twos caught, %.1f cards left, %.3f chops a hand\n", moves / 2000.0, caughtTwos / 2000.0, left / 2000.0, chopsSeen / 2000.0);

  // The stronger opponent against three ordinary ones.
  for (int rounds : {24}) {
    long gained = 0; int won = 0; double time = 0, slow = 0; long asked = 0;
    for (uint32_t seed = 1; seed <= 400; ++seed) {
      newSession(g, seed * 7919u);
      const int strong = int(seed % 4);
      while (!g.over) {
        Cards m;
        if (g.turn == strong) {
          const auto t = std::chrono::steady_clock::now();
          m = ponder(g, seed + count(g.gone), rounds, [] { return true; });
          const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count();
          time += us; ++asked; if (us > slow) slow = us;
        } else m = decide(g);
        if (!(m ? play(g, m) : pass(g))) { CHECK(false); break; }
      }
      gained += g.delta[strong]; won += g.winner == strong;
    }
    std::printf("ponder %d: won %.1f%%, %.1f points a hand, %.0f us mean, %.0f us worst\n", rounds, won / 4.0, gained / 400.0, time / asked, slow);
    CHECK(gained > 0);
  }
  std::printf("%d failures\n", failures);
  return failures != 0;
}
