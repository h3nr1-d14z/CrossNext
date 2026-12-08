#pragma once
#include <cstdint>

#include "GameBoyCore.h"

// Geometry of the upright play screen: the picture at three times its size on
// top, the pad under it.
namespace gameboy {
constexpr int kScale = 3;
constexpr int kPicture = GBC_HEIGHT * kScale;  // 432, a whole number of bytes along the panel

struct Box {
  int x, y, w, h;
  bool has(int px, int py, int slack = 0) const {
    return px >= x - slack && px < x + w + slack && py >= y - slack && py < y + h + slack;
  }
};
constexpr Box kMenu{12, 448, 140, 52}, kSelect{170, 448, 140, 52}, kStart{328, 448, 140, 52};
constexpr Box kPad{12, 524, 252, 252};  // a cross of three 84 px cells
constexpr Box kB{276, 648, 92, 92}, kA{376, 560, 92, 92};

// The Game Boy button under a finger, 0 for none.
inline uint8_t buttonAt(const int x, const int y) {
  if (kSelect.has(x, y, 6)) return GBC_SELECT;
  if (kStart.has(x, y, 6)) return GBC_START;
  if (kPad.has(x, y, 10)) {
    const int dx = x - (kPad.x + kPad.w / 2), dy = y - (kPad.y + kPad.h / 2);
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax < 18 && ay < 18) return 0;
    if (ax > ay) return dx < 0 ? GBC_LEFT : GBC_RIGHT;
    return dy < 0 ? GBC_UP : GBC_DOWN;
  }
  // Everything right of the cross belongs to the nearer of the two.
  if (x > kPad.x + kPad.w + 10 && y > 512) {
    const auto away = [&](const Box& b) {
      const int dx = x - (b.x + b.w / 2), dy = y - (b.y + b.h / 2);
      return dx * dx + dy * dy;
    };
    return away(kA) < away(kB) ? GBC_A : GBC_B;
  }
  return 0;
}

// Draws the picture into the top of a portrait frame: a panel row is one column
// of the upright screen, right to left, and a set bit is white. The two grays
// are dot patterns that stay put, so a still area never repaints.
inline void drawPicture(const uint8_t* shades, uint8_t* frame, const int rowBytes, const int panelRows) {
  // [column within the pixel][shade], three bits down the screen.
  static constexpr uint8_t dots[kScale][4] = {{7, 3, 4, 0}, {7, 5, 2, 0}, {7, 6, 1, 0}};
  for (int x = 0; x < GBC_WIDTH * kScale; ++x) {
    uint8_t* out = frame + (panelRows - 1 - x) * rowBytes;
    const uint8_t* in = shades + x / kScale;
    const uint8_t* dot = dots[x % kScale];
    for (int y = 0; y < GBC_HEIGHT; y += 8) {
      uint32_t bits = 0;
      for (int n = 0; n < 8; ++n, in += GBC_WIDTH) bits = bits << 3 | dot[*in & 3];
      *out++ = uint8_t(bits >> 16);
      *out++ = uint8_t(bits >> 8);
      *out++ = uint8_t(bits);
    }
  }
}
}  // namespace gameboy
