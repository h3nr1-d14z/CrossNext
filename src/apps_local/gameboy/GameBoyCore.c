#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2")
#endif
#include "GameBoyCore.h"

#include <setjmp.h>

#define ENABLE_SOUND 0
#define PEANUT_GB_12_COLOUR 0
#include "peanut_gb.h"

static jmp_buf crashed;

static GbCart* cartOf(struct gb_s* gb) { return (GbCart*)gb->direct.priv; }
static uint8_t romRead(struct gb_s* gb, const uint_fast32_t at) {
  const GbCart* c = cartOf(gb);
  return at < c->romSize ? c->rom[at] : 0xFF;
}
static uint8_t ramRead(struct gb_s* gb, const uint_fast32_t at) {
  const GbCart* c = cartOf(gb);
  return at < c->ramSize ? c->ram[at] : 0xFF;
}
static void ramWrite(struct gb_s* gb, const uint_fast32_t at, const uint8_t value) {
  GbCart* c = cartOf(gb);
  if (at < c->ramSize) c->ram[at] = value;
}
// Peanut-GB must not be returned to after an error.
static void onError(struct gb_s* gb, const enum gb_error_e error, const uint16_t at) {
  (void)gb, (void)error, (void)at;
  longjmp(crashed, 1);
}
static void drawLine(struct gb_s* gb, const uint8_t* pixels, const uint_fast8_t line) {
  if (line >= GBC_HEIGHT) return;
  uint8_t* out = cartOf(gb)->pixels + line * GBC_WIDTH;
  for (int x = 0; x < GBC_WIDTH; ++x) out[x] = pixels[x] & 3;
}

bool gbc_check(const uint8_t* rom, const size_t romSize, size_t* ramSize) {
  static const uint32_t sizes[] = {0, 0x2000, 0x2000, 0x8000, 0x20000, 0x10000};
  if (romSize < 0x8000 || rom[0x148] > 8 || rom[0x149] > 5 || romSize < ((size_t)0x8000 << rom[0x148])) return false;
  if (rom[0x143] == 0xC0) return false;  // Game Boy Color only
  *ramSize = rom[0x147] == 5 || rom[0x147] == 6 ? 0x200 : sizes[rom[0x149]];
  return true;
}

size_t gbc_size(void) { return sizeof(struct gb_s); }

bool gbc_start(void* machine, GbCart* cart) {
  struct gb_s* gb = (struct gb_s*)machine;
  memset(gb, 0, sizeof(*gb));
  if (setjmp(crashed)) return false;
  if (gb_init(gb, romRead, ramRead, ramWrite, onError, cart) != GB_INIT_NO_ERROR) return false;
  gb_init_lcd(gb, drawLine);
  return true;
}

void gbc_restore(void* machine, GbCart* cart, const void* state) {
  struct gb_s* gb = (struct gb_s*)machine;
  memcpy(gb, state, sizeof(*gb));
  gb->gb_rom_read = romRead;
  gb->gb_cart_ram_read = ramRead;
  gb->gb_cart_ram_write = ramWrite;
  gb->gb_error = onError;
  gb->gb_serial_tx = NULL;
  gb->gb_serial_rx = NULL;
  gb->gb_bootrom_read = NULL;
  gb->display.lcd_draw_line = drawLine;
  gb->direct.priv = cart;
}

bool gbc_frame(void* machine, const uint8_t pressed) {
  struct gb_s* gb = (struct gb_s*)machine;
  if (setjmp(crashed)) return false;
  gb->direct.joypad = (uint8_t)~pressed;
  gb_run_frame(gb);
  return true;
}
