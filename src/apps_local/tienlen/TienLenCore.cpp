#include "TienLenCore.h"

#include <algorithm>
#include <cstring>

namespace tienlen {
namespace {

uint32_t next(uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  return state ^= state << 5;
}

bool bomb(const Combo& c) { return c.kind == Kind::Quad || c.kind == Kind::PairRun; }

// Four pairs in a row may come back in after passing.
bool holdsComeback(const Game& game, int seat) {
  if (!game.table) return false;
  const Combo table = classify(game.table);
  if (rankOf(table.top) != kTwo && !bomb(table)) return false;
  for (int start = 0; start + 3 <= kAce; ++start) {
    Cards run = 0;
    int pairs = 0;
    for (int r = start; r <= kAce && __builtin_popcount(inRank(game.hand[seat], r)) >= 2; ++r) {
      // The two highest, so a run of equal length is judged at its best.
      Cards rank = Cards(inRank(game.hand[seat], r)) << (r * 4);
      while (count(rank) > 2) rank &= rank - 1;
      run |= rank;
      if (++pairs >= 4 && beats(run, game.table)) return true;
    }
  }
  return false;
}

void settlePot(Game& game) {
  if (!game.pot) return;
  game.delta[game.potTo] += game.pot;
  game.delta[game.potFrom] -= game.pot;
  game.pot = 0;
}

// The most a loser is charged for what is left in hand beyond the card count.
int caught(Cards hand) {
  int owed = 0;
  Cards twos = hand & (Cards{15} << (kTwo * 4));
  if (twos) owed += penalty(twos);
  for (int r = 0; r <= kAce; ++r)
    if (inRank(hand, r) == 15) owed += penalty(Cards{15} << (r * 4));
  for (int r = 0; r <= kAce; ++r) {
    Cards run = 0;
    int start = r;
    while (r <= kAce && __builtin_popcount(inRank(hand, r)) >= 2) {
      const Cards rank = Cards(inRank(hand, r)) << (r * 4);
      const Cards low = rank & (~rank + 1), rest = rank ^ low;
      run |= low | (rest & (~rest + 1));
      ++r;
    }
    if (r - start >= 3) owed += penalty(run);
  }
  return owed;
}

void finish(Game& game, int winner) {
  settlePot(game);
  game.over = true;
  game.winner = uint8_t(winner);
  for (int s = 0; s < kSeats; ++s) {
    if (s == winner) continue;
    int owed = 2 * kHand;
    if (game.white == White::None) {
      const int left = count(game.hand[s]);
      owed = (left == kHand ? 2 * kHand : left) + caught(game.hand[s]);
    }
    game.delta[s] -= owed;
    game.delta[winner] += owed;
  }
  for (int s = 0; s < kSeats; ++s) game.total[s] += game.delta[s];
  ++game.hands;
  if (winner == 0) ++game.wins;
}

void advance(Game& game) {
  for (int n = 1; n <= kSeats; ++n) {
    const int s = (game.turn + n) % kSeats;
    if (s == game.tableSeat) {
      settlePot(game);
      game.table = 0;
      std::fill(game.passed, game.passed + kSeats, false);
      game.turn = uint8_t(s);
      return;
    }
    if (!game.passed[s] || holdsComeback(game, s)) {
      game.turn = uint8_t(s);
      return;
    }
  }
}

}  // namespace

Combo classify(const Cards cards) {
  const int n = count(cards);
  if (n == 0 || n > kHand || (cards >> kDeck)) return {};
  const int lo = rankOf(lowest(cards)), top = highest(cards), hi = rankOf(top);
  Combo c{Kind::None, uint8_t(n), uint8_t(top)};
  if (lo == hi) {
    c.kind = n == 1 ? Kind::Single : n == 2 ? Kind::Pair : n == 3 ? Kind::Triple : Kind::Quad;
    return c;
  }
  if (hi == kTwo) return {};
  const int ranks = hi - lo + 1;
  int each = ranks >= 3 && n == ranks ? 1 : ranks >= 3 && n == ranks * 2 ? 2 : 0;
  for (int r = lo; each && r <= hi; ++r)
    if (__builtin_popcount(inRank(cards, r)) != each) each = 0;
  if (!each) return {};
  c.kind = each == 1 ? Kind::Straight : Kind::PairRun;
  return c;
}

bool chops(const Cards play, const Cards table) {
  const Combo p = classify(play), t = classify(table);
  if (!bomb(p)) return false;
  if (p.kind == t.kind && p.size == t.size) return p.top > t.top;
  const bool four = p.kind == Kind::PairRun && p.size >= 8;
  if (rankOf(t.top) == kTwo) return t.kind == Kind::Single || (t.kind == Kind::Pair && (p.kind == Kind::Quad || four));
  if (t.kind == Kind::PairRun) return p.kind == Kind::Quad ? t.size == 6 : p.size > t.size;
  return t.kind == Kind::Quad && four;
}

bool beats(const Cards play, const Cards table) {
  const Combo p = classify(play), t = classify(table);
  if (p.kind == Kind::None) return false;
  if (!table) return true;
  return (p.kind == t.kind && p.size == t.size && p.top > t.top) || chops(play, table);
}

int penalty(const Cards cards) {
  const Combo c = classify(cards);
  if (rankOf(c.top) == kTwo) {
    const int suits = inRank(cards, kTwo);
    return 3 * __builtin_popcount(suits & 3) + 6 * __builtin_popcount(suits >> 2);
  }
  if (c.kind == Kind::Quad) return 8;
  return c.kind == Kind::PairRun ? (c.size >= 8 ? 12 : 6) : 0;
}

White whiteWin(const Cards hand) {
  if (inRank(hand, kTwo) == 15) return White::FourTwos;
  int ranks = 0, pairs = 0, run = 0, best = 0;
  for (int r = 0; r <= kTwo; ++r) {
    const int n = __builtin_popcount(inRank(hand, r));
    if (r <= kAce && n) ++ranks;
    pairs += n / 2;
    run = r <= kAce && n >= 2 ? run + 1 : 0;
    best = std::max(best, run);
  }
  if (ranks == 12) return White::Dragon;
  if (best >= 5) return White::FivePairRun;
  return pairs >= 6 ? White::SixPairs : White::None;
}

void newSession(Game& game, const uint32_t seed) {
  std::memset(&game, 0, sizeof(game));
  game.needThree = true;
  deal(game, seed);
}

void deal(Game& game, uint32_t seed) {
  const bool first = game.needThree || game.hands == 0;
  const uint8_t leader = game.winner;
  if (!seed) seed = 1;
  for (int n = 0; n < 8; ++n) next(seed);
  uint8_t deck[kDeck];
  for (int n = 0; n < kDeck; ++n) deck[n] = uint8_t(n);
  for (int n = kDeck - 1; n > 0; --n) std::swap(deck[n], deck[next(seed) % uint32_t(n + 1)]);
  for (int s = 0; s < kSeats; ++s) {
    game.hand[s] = game.last[s] = 0;
    game.delta[s] = 0;
    game.did[s] = Did::Nothing;
    game.passed[s] = false;
    for (int n = 0; n < kHand; ++n) game.hand[s] |= cardBit(deck[s * kHand + n]);
  }
  game.gone = game.table = 0;
  game.pot = 0;
  game.over = false;
  game.white = White::None;
  game.needThree = first;
  game.turn = leader;
  for (int s = 0; first && s < kSeats; ++s)
    if (game.hand[s] & 1) game.turn = uint8_t(s);
  game.tableSeat = game.turn;
  for (int n = 0; n < kSeats; ++n) {
    const int s = (game.turn + n) % kSeats;
    game.white = whiteWin(game.hand[s]);
    if (game.white == White::None) continue;
    game.needThree = false;
    finish(game, s);
    return;
  }
}

bool legal(const Game& game, const int seat, const Cards cards) {
  if (game.over || !cards || (cards & ~game.hand[seat]) || !beats(cards, game.table)) return false;
  if (game.needThree && !(cards & 1)) return false;
  // Back in after passing: only with four pairs in a row.
  const Combo c = classify(cards);
  return !game.passed[seat] || (c.kind == Kind::PairRun && c.size >= 8);
}

bool play(Game& game, const Cards cards) {
  const int seat = game.turn;
  if (!legal(game, seat, cards)) return false;
  if (!game.table) {
    for (int s = 0; s < kSeats; ++s) {
      game.did[s] = Did::Nothing;
      game.last[s] = 0;
    }
  } else if (chops(cards, game.table)) {
    game.pot += penalty(game.table);
    game.potFrom = game.tableSeat;
    game.potTo = uint8_t(seat);
  }
  game.needThree = false;
  game.hand[seat] &= ~cards;
  game.gone |= cards;
  game.table = game.last[seat] = cards;
  game.tableSeat = uint8_t(seat);
  game.did[seat] = Did::Played;
  game.passed[seat] = false;
  if (!game.hand[seat])
    finish(game, seat);
  else
    advance(game);
  return true;
}

bool pass(Game& game) {
  if (game.over || !game.table) return false;
  game.passed[game.turn] = true;
  game.did[game.turn] = Did::Passed;
  advance(game);
  return true;
}

bool valid(const Game& game) {
  if (game.turn >= kSeats || game.tableSeat >= kSeats || game.winner >= kSeats || game.potFrom >= kSeats ||
      game.potTo >= kSeats || game.white > White::SixPairs || game.hands < 0 || game.wins < 0 ||
      game.wins > game.hands)
    return false;
  Cards all = game.gone;
  int cards = count(game.gone), sum = 0;
  for (int s = 0; s < kSeats; ++s) {
    if (count(game.hand[s]) > kHand || game.did[s] > Did::Passed || (game.last[s] & ~game.gone)) return false;
    if (!game.over && !game.hand[s]) return false;
    all |= game.hand[s];
    cards += count(game.hand[s]);
    sum += game.total[s];
  }
  if (cards != kDeck || all != cardBit(kDeck) - 1 || sum != 0 || (game.table & ~game.gone)) return false;
  return !game.table || classify(game.table).kind != Kind::None;
}

// ---- The opponents ---------------------------------------------------------
//
// A hand is worth how many turns it still needs. plan() splits it into the
// cheapest set of plays, where a play nobody is likely to beat costs little
// because it brings the lead back. Each legal move is then judged by what it
// leaves behind.
namespace {

struct Planner {
  uint8_t n[12];
  int best;
  int budget;

  static int groupCost(Kind kind, int size, int top) {
    switch (kind) {
      case Kind::Single:
        return 104 - top * 3 - (top == kAce ? 25 : 0);
      case Kind::Pair:
        return 100 - top * 5;
      case Kind::Triple:
        return 84 - top * 6;
      case Kind::Straight:
        return std::max(15, 110 - size * 10 - top * 3);
      default:
        return 15;
    }
  }

  void search(int from, int cost) {
    if (cost >= best || --budget < 0) return;
    while (from < 12 && !n[from]) ++from;
    if (from == 12) {
      best = cost;
      return;
    }
    // Longest runs first: a good answer early cuts the rest of the search.
    int reach = from;
    while (reach < 12 && n[reach] >= 2) ++reach;
    for (int end = reach; end - from >= 3; --end) {
      for (int r = from; r < end; ++r) n[r] -= 2;
      search(from, cost + groupCost(Kind::PairRun, (end - from) * 2, end - 1));
      for (int r = from; r < end; ++r) n[r] += 2;
    }
    reach = from;
    while (reach < 12 && n[reach]) ++reach;
    for (int end = reach; end - from >= 3; --end) {
      for (int r = from; r < end; ++r) --n[r];
      search(from, cost + groupCost(Kind::Straight, end - from, end - 1));
      for (int r = from; r < end; ++r) ++n[r];
    }
    static constexpr Kind same[] = {Kind::None, Kind::Single, Kind::Pair, Kind::Triple, Kind::Quad};
    for (int take = n[from]; take >= 1; --take) {
      n[from] = uint8_t(n[from] - take);
      search(from, cost + groupCost(same[take], take, from));
      n[from] = uint8_t(n[from] + take);
    }
  }
};

int plan(const Cards hand) {
  Planner p;
  for (int r = 0; r < 12; ++r) p.n[r] = uint8_t(__builtin_popcount(inRank(hand, r)));
  p.best = 100000;
  p.budget = 4000;
  p.search(0, 0);
  return p.best + 30 * __builtin_popcount(inRank(hand, kTwo));
}

// Could cards this seat has not seen beat the play? Bombs are left out: they
// are rare, and fearing them would keep every two in hand.
bool beatable(const Cards play, const Cards unseen, const int most) {
  const Combo c = classify(play);
  if (c.size > most) return false;
  const int top = rankOf(c.top);
  switch (c.kind) {
    case Kind::Single:
      return (unseen >> c.top) != 0;
    case Kind::Pair:
    case Kind::Triple:
    case Kind::Quad:
      for (int r = top; r <= kTwo; ++r) {
        const Cards rank = Cards(inRank(unseen, r)) << (r * 4);
        if (count(rank) >= c.size && highest(rank) > c.top) return true;
      }
      return false;
    default: {
      const int each = c.kind == Kind::PairRun ? 2 : 1, ranks = c.size / each;
      for (int end = top; end <= kAce; ++end) {
        bool run = true;
        for (int r = end - ranks + 1; r <= end; ++r) run = run && __builtin_popcount(inRank(unseen, r)) >= each;
        if (run && highest(Cards(inRank(unseen, end)) << (end * 4)) > c.top) return true;
      }
      return false;
    }
  }
}

template <typename Visit>
void subsets(const Cards rank, const int size, Visit&& visit) {
  for (Cards a = rank; a; a &= a - 1) {
    const Cards one = a & (~a + 1);
    if (size == 1) {
      visit(one);
      continue;
    }
    for (Cards b = a & (a - 1); b; b &= b - 1) visit(one | (b & (~b + 1)));
  }
}

template <typename Visit>
void moves(const Cards hand, Visit&& visit) {
  for (int r = 0; r <= kTwo; ++r) {
    const Cards rank = Cards(inRank(hand, r)) << (r * 4);
    if (!rank) continue;
    subsets(rank, 1, visit);
    subsets(rank, 2, visit);
    if (count(rank) == 3) visit(rank);
    if (count(rank) == 4) {
      visit(rank);
      subsets(rank, 1, [&](Cards one) { visit(rank ^ one); });
    }
  }
  // Only the top of a run decides who wins, so the rest uses the lowest suits.
  for (int each = 1; each <= 2; ++each)
    for (int start = 0; start + 2 <= kAce; ++start) {
      Cards run = 0;
      for (int r = start; r <= kAce; ++r) {
        const Cards rank = Cards(inRank(hand, r)) << (r * 4);
        if (count(rank) < each) break;
        if (r - start >= 2) subsets(rank, each, [&](Cards top) { visit(run | top); });
        const Cards low = rank & (~rank + 1), rest = rank ^ low;
        run |= each == 1 ? low : low | (rest & (~rest + 1));
      }
    }
}

}  // namespace

namespace {

constexpr int kShort = 6;
struct Choices {
  Cards move[kShort];
  int score[kShort];
  int count = 0;
  int room = 1;
  void add(const Cards m, const int s) {
    int at = count;
    while (at > 0 && score[at - 1] < s) --at;
    if (at >= room) return;
    if (count < room) ++count;
    for (int n = count - 1; n > at; --n) {
      move[n] = move[n - 1];
      score[n] = score[n - 1];
    }
    move[at] = m;
    score[at] = s;
  }
};

// Best first. A pass is move 0.
void judge(const Game& game, Choices& out) {
  const int seat = game.turn;
  const Cards hand = game.hand[seat];
  const Cards unseen = (cardBit(kDeck) - 1) & ~(hand | game.gone);
  int least = kHand, most = 0;  // cards held by the others
  for (int s = 0; s < kSeats; ++s) {
    if (s == seat) continue;
    least = std::min(least, count(game.hand[s]));
    most = std::max(most, count(game.hand[s]));
  }
  const bool leading = !game.table;
  const int now = plan(hand);
  // Passing scores 0; a play must gain more than it spends to be worth it.
  if (!leading) out.add(0, 0);
  moves(hand, [&](const Cards move) {
    if (!legal(game, seat, move)) return;
    const Cards rest = hand & ~move;
    const Combo c = classify(move);
    const int top = rankOf(c.top);
    int score;
    if (!rest) {
      score = 900000;
    } else {
      score = now - plan(rest);
      const bool safe = !beatable(move, unseen, most);
      if (safe && classify(rest).kind != Kind::None) score += 100000;
      if (safe) score += least <= 3 ? 80 : 15;
      if (leading) {
        // Low cards first, and more of them at a time.
        score += c.size * 6 - top * 8;
        if (top == kTwo || c.kind == Kind::Quad || c.kind == Kind::PairRun) score -= safe && count(rest) <= 4 ? 0 : 90;
        // Somebody is about to go out on a play this size.
        if (least == 1 && c.size == 1) score -= 300 - c.top * 4;
        if (least == 2 && c.size == 2) score -= 80 - top * 4;
      } else {
        score -= top >= kAce && c.size <= 2 ? 25 : 10;
        if (chops(move, game.table)) score += 60 + penalty(game.table) * 10;
        if (least <= 5) score += (6 - least) * 18;
        if (least == 1 && c.size == 1) score += 60 + c.top * 4;
        score -= c.top & 3;  // the lowest suit that does the job
      }
      // A two still in hand at the end is paid for.
      if (top == kTwo && least <= 4) score += 40;
    }
    out.add(move, score);
  });
}

}  // namespace

Cards decide(const Game& game) {
  Choices choices;
  judge(game, choices);
  return choices.count ? choices.move[0] : 0;
}

Cards ponder(const Game& game, uint32_t seed, const int rounds, bool (*more)()) {
  Choices choices;
  choices.room = kShort;
  judge(game, choices);
  if (choices.count < 2 || choices.score[0] >= 100000) return choices.count ? choices.move[0] : 0;
  if (!seed) seed = 1;
  const int seat = game.turn;
  int32_t sum[kShort] = {};
  uint8_t pool[kDeck];
  int size = 0;
  for (int s = 0; s < kSeats; ++s)
    for (Cards c = s == seat ? 0 : game.hand[s]; c; c &= c - 1) pool[size++] = uint8_t(lowest(c));
  std::sort(pool, pool + size);  // which seat held what must not matter
  for (int n = 0; n < rounds && more(); ++n) {
    for (int i = size - 1; i > 0; --i) std::swap(pool[i], pool[next(seed) % uint32_t(i + 1)]);
    Game deal = game;
    int at = 0;
    for (int s = 0; s < kSeats; ++s) {
      if (s == seat) continue;
      const int held = count(game.hand[s]);
      deal.hand[s] = 0;
      for (int i = 0; i < held; ++i) deal.hand[s] |= cardBit(pool[at++]);
    }
    for (int m = 0; m < choices.count; ++m) {
      Game trial = deal;
      Cards move = choices.move[m];
      for (int turn = 0; turn < 300; ++turn) {
        if (!(move ? play(trial, move) : pass(trial)) || trial.over) break;
        move = decide(trial);
      }
      sum[m] += trial.delta[seat];
    }
  }
  return choices.move[std::max_element(sum, sum + choices.count) - sum];
}

}  // namespace tienlen
