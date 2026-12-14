// RTG picture output on a CPU core of its own. It follows the display (60 Hz)
// and is independent of the chipset's frame rate (PAL 50 Hz).
#pragma once
#include <stdint.h>

struct RtgFrame {
    const uint8_t *src;
    int width, height;
    int bytes_per_row, bytes_per_pixel;  // 1 palette, 2 RGB565 big endian, 4 RGBA
    uint32_t clut[256];                  // RGB565
};

// Conversion to RGB565, line by line.
void rtg_convert(const RtgFrame &f, uint8_t *dst, int pitch);

// Sets what the output thread shows from now on. False if the screen is too big.
bool vita_rtg_show(const RtgFrame &f);
void vita_rtg_stop(void);  // returns when the thread no longer reads Amiga memory
extern volatile uint32_t vita_rtg_vblanks;
