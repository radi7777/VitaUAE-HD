// The touch screen as a touchpad for the mouse: one finger moves, a tap clicks,
// a tap and then holding drags, two fingers hold the right button.
#pragma once
#include <psp2/touch.h>
#include <stdint.h>

struct Touchpad {
    int dx, dy;        // movement in this frame
    bool left, right;  // mouse buttons
};

// Once per frame. Only fingers that come down above the line `bottom` count.
Touchpad touchpad(const SceTouchData &t, int bottom, uint64_t now);

// Fingers that are on the screen now do not count, e.g. after a menu.
void touchpad_reset();
