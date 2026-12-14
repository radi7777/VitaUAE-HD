// How much sound is kept in reserve. Less means that the sound comes sooner,
// more means that the emulator may stall for longer without a crackle. So the
// reserve grows when the sound broke off, and shrinks while some of it is
// never needed. All numbers are samples at 44.1 kHz (44 = 1 ms).
#pragma once
#include <stdint.h>

struct SoundReserve {
    enum { LEAST = 768, START = 1280, MOST = 3072, GROW = 512, SHRINK = 256, SPARE = 256 };
    enum { SETTLE = 8, WATCH = 500 };  // frames

    volatile uint32_t limit = START;

    // The sound is interrupted on purpose, e.g. by the menu.
    void interrupted() { steady = 0; }

    // Call after each frame of the Amiga.
    //   sounding  it delivered samples
    //   breaks    how often the sound broke off so far
    //   left      the least that was left in the buffer during the frame
    //   full      the emulator had to wait because the buffer was full
    void frame(bool sounding, uint32_t breaks, uint32_t left, bool full) {
        const bool broke = breaks != seen;
        seen = breaks;
        if (!sounding) steady = 0;
        else if (steady < SETTLE) steady++;
        if (steady < SETTLE) {  // the buffer is still filling or running out
            restart();
            filled = full;
            return;
        }
        if (broke) {
            // If it was never full, the Amiga is too slow and more reserve is no help.
            if (filled) limit = limit + GROW < MOST ? limit + GROW : MOST;
            filled = false;
            restart();
        }
        filled |= full;
        if (broke) return;
        if (left < least) least = left;
        if (++watched < WATCH) return;
        if (least > SPARE) {
            uint32_t less = (least - SPARE + 1) / 2;
            if (less > SHRINK) less = SHRINK;
            limit = limit > LEAST + less ? limit - less : LEAST;
        }
        restart();
    }

private:
    void restart() { watched = 0; least = ~0u; }
    uint32_t seen = 0, least = ~0u;
    int steady = 0, watched = 0;
    bool filled = false;
};
