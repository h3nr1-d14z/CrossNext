#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace xtcview {
struct View {
  int x = 0, y = 0, width = 0, height = 0;
  int sourceWidth = 0, sourceHeight = 0;
  int sourceX(int dx) const { return width > 1 ? int(int64_t(dx) * (sourceWidth - 1) / (width - 1)) : 0; }
  int sourceY(int dy) const { return height > 1 ? int(int64_t(dy) * (sourceHeight - 1) / (height - 1)) : 0; }
};
// Preserve the complete page and leave the status overlay outside its viewport.
inline View fit(int sourceWidth, int sourceHeight, int screenWidth, int screenHeight, int top, int right, int bottom,
                int left) {
  View view;
  const int width = screenWidth - left - right, height = screenHeight - top - bottom;
  if (sourceWidth <= 0 || sourceHeight <= 0 || width <= 0 || height <= 0) return view;
  view.sourceWidth = sourceWidth;
  view.sourceHeight = sourceHeight;
  view.width = std::min(width, sourceWidth);
  view.height = std::min(height, sourceHeight);
  if (int64_t(view.width) * sourceHeight > int64_t(view.height) * sourceWidth)
    view.width = std::max(1, int(int64_t(view.height) * sourceWidth / sourceHeight));
  else
    view.height = std::max(1, int(int64_t(view.width) * sourceHeight / sourceWidth));
  view.x = left + (width - view.width) / 2;
  view.y = top + (height - view.height) / 2;
  return view;
}
// XTC uses row-major inverted bits; XTCH stores two reversed column-major planes.
inline uint8_t pixel(const uint8_t* data, int width, int height, int depth, int x, int y) {
  if (depth == 2) {
    const size_t columnBytes = (size_t(height) + 7) / 8;
    const size_t offset = size_t(width - 1 - x) * columnBytes + y / 8;
    const unsigned shift = 7 - y % 8;
    return ((data[offset] >> shift) & 1) * 2 + ((data[size_t(width) * columnBytes + offset] >> shift) & 1);
  }
  return !((data[size_t(y) * ((size_t(width) + 7) / 8) + x / 8] >> (7 - x % 8)) & 1);
}

// One framebuffer pass of a 2-bit page. Pixel values: 0 white, 1 dark, 2 light, 3 black.
enum class GrayPass {
  Base,  // clear (black) every non-white pixel
  Lsb,   // set dark gray
  Msb    // set dark and light gray
};
// An XTCH column and a portrait framebuffer row hold the same pixels in the same
// bit order, so an unscaled page is copied a byte at a time. The result matches
// drawing each pixel() through GfxRenderer::drawPixel in Portrait. Returns false,
// touching nothing, when the page does not lie entirely inside the panel.
inline bool blitGrayPortrait(const uint8_t* data, int width, int height, int left, int top, uint8_t* frame,
                             int strideBytes, int panelRows, GrayPass pass) {
  if (!data || !frame || width <= 0 || height <= 0 || left < 0 || top < 0 || left + width > panelRows ||
      top + height > strideBytes * 8)
    return false;
  const int columnBytes = (height + 7) / 8, shift = top % 8;
  const uint8_t lastMask = height % 8 ? uint8_t(0xFF << (8 - height % 8)) : uint8_t(0xFF);
  const uint8_t* high = data;
  const uint8_t* low = data + size_t(width) * columnBytes;
  for (int column = 0; column < width; ++column, high += columnBytes, low += columnBytes) {
    // Stored columns run right to left, as do portrait framebuffer rows.
    uint8_t* row = frame + size_t(panelRows - left - width + column) * strideBytes + top / 8;
    for (int n = 0; n < columnBytes; ++n) {
      const uint8_t a = high[n], b = low[n];
      uint8_t bits = pass == GrayPass::Base ? a | b : pass == GrayPass::Lsb ? uint8_t(~a & b) : a ^ b;
      if (n == columnBytes - 1) bits &= lastMask;
      const uint8_t first = bits >> shift, spill = shift ? uint8_t(bits << (8 - shift)) : 0;
      if (pass == GrayPass::Base) {
        row[n] &= ~first;
        if (spill) row[n + 1] &= ~spill;
      } else {
        row[n] |= first;
        if (spill) row[n + 1] |= spill;
      }
    }
  }
  return true;
}
}  // namespace xtcview
