#pragma once
// One Game Boy (Peanut-GB, MIT) behind a small C interface. No sound, no link cable.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GBC_WIDTH = 160, GBC_HEIGHT = 144 };
enum { GBC_A = 1, GBC_B = 2, GBC_SELECT = 4, GBC_START = 8, GBC_RIGHT = 16, GBC_LEFT = 32, GBC_UP = 64, GBC_DOWN = 128 };

typedef struct GbCart {
  const uint8_t* rom;
  size_t romSize;
  uint8_t* ram;
  size_t ramSize;
  uint8_t* pixels;  // GBC_WIDTH * GBC_HEIGHT shades, 0 white to 3 black
} GbCart;

// False when the file is not a whole Game Boy cartridge this can run. ramSize is
// how much cartridge memory it needs.
bool gbc_check(const uint8_t* rom, size_t romSize, size_t* ramSize);
size_t gbc_size(void);  // bytes of one machine, which is also the size of its saved state
bool gbc_start(void* machine, GbCart* cart);
// After reading a saved state over a started machine: puts this run's pointers back.
void gbc_restore(void* machine, GbCart* cart, const void* state);
// One frame, 16.74 ms. False when the game crashed.
bool gbc_frame(void* machine, uint8_t pressed);

#ifdef __cplusplus
}
#endif
