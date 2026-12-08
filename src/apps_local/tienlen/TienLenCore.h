#pragma once

// Tiến lên miền Nam, đếm lá: the rules and the opponents. Freestanding C++17,
// tested by host-tests/tienlen/run.sh.

#include <cstdint>

namespace tienlen {

// A card is rank * 4 + suit: rank 0 is the three, 11 the ace, 12 the two (heo);
// suits climb spades, clubs, diamonds, hearts. So a higher number is a higher
// card, and a hand or a play is a set of bits.
using Cards = uint64_t;
constexpr int kSeats = 4, kHand = 13, kDeck = 52, kAce = 11, kTwo = 12;
constexpr Cards cardBit(int card) { return Cards{1} << card; }
constexpr int rankOf(int card) { return card / 4; }
inline int count(Cards c) { return __builtin_popcountll(c); }
inline int lowest(Cards c) { return __builtin_ctzll(c); }
inline int highest(Cards c) { return 63 - __builtin_clzll(c); }
inline int inRank(Cards c, int rank) { return int(c >> (rank * 4)) & 15; }

enum class Kind : uint8_t { None, Single, Pair, Triple, Quad, Straight, PairRun };
struct Combo {
  Kind kind = Kind::None;
  uint8_t size = 0;  // cards
  uint8_t top = 0;   // highest card
};
Combo classify(Cards cards);
bool beats(Cards play, Cards table);
// A play that punishes what it beats: a bomb over twos or over another bomb.
bool chops(Cards play, Cards table);
// What a two or a bomb costs the player caught with it or chopped on it.
int penalty(Cards cards);

enum class White : uint8_t { None, FourTwos, Dragon, FivePairRun, SixPairs };
White whiteWin(Cards hand);

enum class Did : uint8_t { Nothing, Played, Passed };

// Plain data: it is also the save file.
struct Game {
  Cards hand[kSeats];
  Cards gone;   // every card played this hand
  Cards table;  // the play to beat, 0 when leading
  Cards last[kSeats];
  int32_t total[kSeats];
  int32_t delta[kSeats];  // this hand
  int32_t pot;            // running chop, paid when the round ends
  int32_t hands;
  int32_t wins;  // the player's
  uint8_t turn, tableSeat, potFrom, potTo, winner;
  White white;
  Did did[kSeats];
  bool passed[kSeats];
  bool over;
  bool needThree;  // the session's first lead holds the three of spades
};

void newSession(Game& game, uint32_t seed);
void deal(Game& game, uint32_t seed);  // the last winner leads
bool legal(const Game& game, int seat, Cards play);
bool play(Game& game, Cards cards);  // by the seat on turn
bool pass(Game& game);               // refused when leading
bool valid(const Game& game);        // a loaded save makes sense

// What the seat on turn would do, using only what that seat can see.
// 0 is a pass.
Cards decide(const Game& game);

// The stronger opponent: takes decide()'s best few moves and plays each out
// against random deals of the cards it cannot see. more() is asked before every
// round of deals, so the caller sets the time limit.
Cards ponder(const Game& game, uint32_t seed, int rounds, bool (*more)());

}  // namespace tienlen
