#include "TienLenScreens.h"

#include <algorithm>
#include <cstdio>

#include "../cards/CardArt.h"
#include "../ui/CardPanels.h"

namespace tienlenui {
using namespace tienlen;
namespace {

constexpr const char* kTitle = "Tiến lên";
constexpr const char* kNames[kSeats] = {"Bạn", "Tèo", "Tủn", "Bờm"};
constexpr const char* kRanks[] = {"3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "Xì", "Heo"};

uint8_t face(const int card) {
  static constexpr cards::Suit suits[] = {cards::Suit::Spades, cards::Suit::Clubs, cards::Suit::Diamonds,
                                          cards::Suit::Hearts};
  return cards::faceUp(cards::makeCard(suits[card % 4], (rankOf(card) + 2) % cards::kRanks));
}

void text(toybox::Screen& s, fui::Rect r, const char* value, int font = 4, fui::TextAlign align = fui::TextAlign::Center,
          bool inverse = false) {
  pixelui::text(s.target(), r, value, font, inverse ? fui::Color::White : fui::Color::Black, align);
}

void describe(char* out, const size_t size, const Cards cards) {
  const Combo c = classify(cards);
  const char *top = kRanks[rankOf(c.top)], *low = cards ? kRanks[rankOf(lowest(cards))] : "";
  switch (c.kind) {
    case Kind::Single:
      std::snprintf(out, size, "%s", top);
      return;
    case Kind::Pair:
      std::snprintf(out, size, "Đôi %s", top);
      return;
    case Kind::Triple:
      std::snprintf(out, size, "Ba %s", top);
      return;
    case Kind::Quad:
      std::snprintf(out, size, "Tứ quý %s", top);
      return;
    case Kind::Straight:
      std::snprintf(out, size, "Sảnh %s-%s", low, top);
      return;
    case Kind::PairRun:
      std::snprintf(out, size, "%d đôi thông", c.size / 2);
      return;
    case Kind::None:
      out[0] = 0;
  }
}

// One row of cards across r, overlapping when they do not fit.
void row(toybox::Screen& s, const fui::Rect r, const Cards cards, const int width, const int height) {
  const int n = count(cards);
  if (!n) return;
  const int step = n == 1 ? 0 : std::min(width + 6, (r.width - width) / (n - 1));
  int x = r.x + (r.width - width - step * (n - 1)) / 2, left = n;
  for (Cards c = cards; c; c &= c - 1, x += step)
    cardart::drawCardFace(s, fui::makeRect(x, r.y, width, height), face(lowest(c)), height,
                          --left && step < width ? cardart::Fan::Sideways : cardart::Fan::None);
}

void seat(toybox::Screen& s, const fui::Rect r, const Game& g, const int n) {
  const bool holds = g.table && g.tableSeat == n;
  dashboard::frame(s, r, holds ? 4 : 2);
  text(s, fui::makeRect(r.x + 10, r.y + 4, r.width - 20, 34), kNames[n], 4, fui::TextAlign::Left);
  char label[40];
  std::snprintf(label, sizeof(label), "%d lá", count(g.hand[n]));
  text(s, fui::makeRect(r.x + 10, r.y + 4, r.width - 20, 34), label, 4, fui::TextAlign::Right);
  std::snprintf(label, sizeof(label), "%+d điểm", int(g.total[n]));
  text(s, fui::makeRect(r.x + 10, r.y + 38, r.width - 20, 28), label, 4, fui::TextAlign::Left);
  label[0] = 0;
  if (g.did[n] == Did::Passed) std::snprintf(label, sizeof(label), "Bỏ lượt");
  if (g.did[n] == Did::Played) describe(label, sizeof(label), g.last[n]);
  if (!label[0]) return;
  const auto strip = fui::makeRect(r.x + 8, r.bottom() - 40, r.width - 16, 32);
  if (holds) s.target().fill(strip, dashboard::ink);
  text(s, strip, label, 4, fui::TextAlign::Center, holds);
}

}  // namespace

void buildBoard(toybox::Screen& s, const Board& m) {
  const Game& g = *m.game;
  const auto b = cardpanel::begin(s, kTitle);
  const int seatW = (b.width - 16) / 3;
  for (int n = 1; n < kSeats; ++n) seat(s, fui::makeRect(b.x + (n - 1) * (seatW + 8), b.y, seatW, 112), g, n);

  constexpr int kButtons = 60, kCardW = 62, kCardH = 94, kLift = 14, kRowGap = kLift + 8;
  const auto buttons = fui::makeRect(b.x, b.bottom() - kButtons, b.width, kButtons);
  const int handTop = buttons.y - 16 - 2 * kCardH - kRowGap;
  const auto status = fui::makeRect(b.x, handTop - kLift - 44, b.width, 40);
  const auto table = fui::makeRect(b.x, b.y + 124, b.width, status.y - b.y - 132);

  // The table.
  char label[96], what[40];
  const bool mine = g.turn == 0;
  if (g.table) {
    describe(what, sizeof(what), g.table);
    if (m.chop)
      std::snprintf(label, sizeof(label), "%s CHẶT! %s, ăn %d điểm", kNames[g.tableSeat], what, m.chop);
    else
      std::snprintf(label, sizeof(label), "%s đánh: %s", kNames[g.tableSeat], what);
    constexpr int w = 80, h = 112;
    const int top = table.y + (table.height - h - 38) / 2;
    text(s, fui::makeRect(table.x, top - 6, table.width, 40), label, 1);
    row(s, fui::makeRect(table.x, top + 38, table.width, h), g.table, w, h);
  } else {
    text(s, table, g.needThree ? (mine ? "Bạn có 3 bích, ra bài trước" : "Ai có 3 bích ra bài trước")
                               : (mine ? "Không ai chặn. Bạn ra bài!" : "Vòng mới"),
         1);
  }

  // What the player is about to do.
  const bool ok = mine && legal(g, 0, m.picked);
  if (!mine)
    std::snprintf(label, sizeof(label), g.passed[0] ? "Bạn đã bỏ lượt" : "Chờ %s", kNames[g.turn]);
  else if (m.hintPass)
    std::snprintf(label, sizeof(label), "Nên bỏ lượt");
  else if (!m.picked)
    std::snprintf(label, sizeof(label), g.passed[0] ? "Bạn có 4 đôi thông: chặt không?" : "Đến lượt bạn");
  else {
    describe(what, sizeof(what), m.picked);
    std::snprintf(label, sizeof(label), "%s%s", what[0] ? what : "Bộ này không đánh được",
                  ok || !what[0] ? "" : g.needThree ? ": phải có 3 bích" : ": không chặn được");
  }
  text(s, status, label, 1, fui::TextAlign::Left);
  std::snprintf(label, sizeof(label), "%+d điểm", int(g.total[0]));
  text(s, status, label, 4, fui::TextAlign::Right);

  // Two rows, so every card shows whole and is a full target.
  const int held = count(g.hand[0]), first = held > 7 ? (held + 1) / 2 : held, pitch = b.width / 7;
  int n = 0;
  for (Cards c = g.hand[0]; c; c &= c - 1, ++n) {
    const int card = lowest(c), line = n >= first, inLine = line ? held - first : first, col = line ? n - first : n;
    const int x = b.x + (b.width - inLine * pitch) / 2 + col * pitch + (pitch - kCardW) / 2;
    const int y = handTop + line * (kCardH + kRowGap) + (held <= 7 ? (kCardH + kRowGap) / 2 : 0);
    const bool up = m.picked & cardBit(card);
    cardart::drawCardFace(s, fui::makeRect(x, y - (up ? kLift : 0), kCardW, kCardH), face(card), kCardH,
                          cardart::Fan::None, up ? cardart::Ink::Picked : cardart::Ink::Normal);
    dashboard::hit(s, fui::makeRect(x - (pitch - kCardW) / 2, y - kLift, pitch, kCardH + kLift), ActionCard, card);
  }

  if (!mine) return;
  const int w = (b.width - 20) / 3;
  if (g.table) dashboard::button(s, fui::makeRect(b.x, buttons.y, w, kButtons), "Bỏ lượt", ActionButton, Pass, false, nullptr, 1);
  dashboard::button(s, fui::makeRect(b.x + w + 10, buttons.y, w, kButtons), "Gợi ý", ActionButton, Hint, false, nullptr, 1);
  if (ok)
    dashboard::button(s, fui::makeRect(b.x + 2 * (w + 10), buttons.y, w, kButtons), "Đánh", ActionButton, Play, true, nullptr, 1);
}

void buildResult(toybox::Screen& s, const Game& g) {
  const auto b = cardpanel::begin(s, kTitle);
  static constexpr const char* white[] = {"", "tứ quý heo", "sảnh rồng", "5 đôi thông", "6 đôi"};
  char label[96];
  if (g.white != White::None)
    std::snprintf(label, sizeof(label), "%s tới trắng: %s!", kNames[g.winner], white[int(g.white)]);
  else
    std::snprintf(label, sizeof(label), g.winner ? "%s về nhất" : "%s về nhất!", kNames[g.winner]);
  text(s, fui::makeRect(b.x, b.y, b.width, 48), label, 1);
  const int height = (b.height - 48 - 84 - 24) / 4;
  for (int n = 0; n < kSeats; ++n) {
    const auto r = fui::makeRect(b.x, b.y + 56 + n * (height + 8), b.width, height);
    dashboard::frame(s, r, n == g.winner ? 4 : 2);
    text(s, fui::makeRect(r.x + 14, r.y + 6, 120, 34), kNames[n], 1, fui::TextAlign::Left);
    std::snprintf(label, sizeof(label), "%+d", int(g.delta[n]));
    text(s, fui::makeRect(r.x + 130, r.y + 6, 110, 34), label, 1);
    std::snprintf(label, sizeof(label), "Tổng %+d", int(g.total[n]));
    text(s, fui::makeRect(r.right() - 194, r.y + 6, 180, 34), label, 1, fui::TextAlign::Right);
    const auto cardsAt = fui::makeRect(r.x + 14, r.y + 44, r.width - 28, r.height - 52);
    if (g.hand[n])
      row(s, cardsAt, g.hand[n], 50, std::min(72, int(cardsAt.height)));
    else {
      char what[40];
      describe(what, sizeof(what), g.last[n]);
      std::snprintf(label, sizeof(label), "Hết bài, đánh cuối: %s", what);
      text(s, cardsAt, label, 4);
    }
  }
  const int w = (b.width - 12) / 2, y = b.bottom() - 60;
  dashboard::button(s, fui::makeRect(b.x, y, w, 60), "Nghỉ", ActionButton, ToMenu, false, nullptr, 1);
  dashboard::button(s, fui::makeRect(b.x + w + 12, y, w, 60), "Ván mới", ActionButton, NextHand, true, nullptr, 1);
}

void buildMenu(toybox::Screen& s, const Game& g, const bool playing, const bool expert, const bool askReset) {
  const auto b = cardpanel::begin(s, kTitle);
  row(s, fui::makeRect(b.x, b.y + 24, b.width, 122), Cards{15} << (kTwo * 4), cardart::kCardW, cardart::kCardH);
  char label[96];
  if (g.hands)
    std::snprintf(label, sizeof(label), "%d ván, nhất %d lần, %+d điểm", int(g.hands), int(g.wins), int(g.total[0]));
  else
    std::snprintf(label, sizeof(label), "Đếm lá, đánh với ba máy");
  text(s, fui::makeRect(b.x, b.y + 162, b.width, 40), label, 1);
  const char* labels[] = {playing ? "Chơi tiếp" : "Chơi", askReset ? "Chạm lần nữa để xoá điểm" : "Chơi lại từ đầu",
                          expert ? "Đối thủ: Cao thủ" : "Đối thủ: Thường", "Luật chơi"};
  static constexpr int ids[] = {Resume, Reset, Level, Rules};
  static constexpr gamepanel::Mark marks[] = {gamepanel::Mark::Play, gamepanel::Mark::Restart,
                                              gamepanel::Mark::Computer, gamepanel::Mark::Help};
  for (int n = 0, y = b.y + 226; n < 4; ++n) {
    if (n == 1 && !playing) continue;
    gamepanel::row(s, fui::makeRect(b.x, y, b.width, 84), labels[n], ActionButton, ids[n], marks[n], n == 0);
    y += 96;
  }
}

void buildRules(toybox::Screen& s) {
  const auto b = cardpanel::begin(s, "Luật chơi");
  static constexpr const char* parts[][2] = {
      {"Thứ tự", "3 nhỏ nhất, heo lớn nhất. Bích < chuồn < rô < cơ. Sảnh không có heo."},
      {"Ra bài", "Ván đầu ai có 3 bích đi trước, các ván sau ai về nhất đi trước. Bỏ lượt là nghỉ hết vòng."},
      {"Chặt", "3 đôi thông chặt 1 heo. Tứ quý chặt 1 heo, đôi heo, 3 đôi thông. 4 đôi thông chặt cả tứ quý, kể cả khi đã bỏ lượt."},
      {"Tính điểm", "Mỗi lá còn lại 1 điểm, cóng 26. Thối hoặc bị chặt: heo đen 3, heo đỏ 6, 3 đôi thông 6, tứ quý 8, 4 đôi thông 12. Chặt chồng thì người bị chặt cuối trả hết."},
      {"Tới trắng", "Tứ quý heo, sảnh rồng 3 đến xì, 5 đôi thông, 6 đôi: mỗi nhà trả 26."}};
  static constexpr int heights[] = {96, 122, 148, 174, 110};
  int y = b.y;
  for (int n = 0; n < 5; ++n) {
    text(s, fui::makeRect(b.x, y, b.width, 34), parts[n][0], 4, fui::TextAlign::Left);
    guideui::text(s, fui::makeRect(b.x, y + 32, b.width, heights[n] - 36), parts[n][1], 5);
    y += heights[n];
  }
}

}  // namespace tienlenui
