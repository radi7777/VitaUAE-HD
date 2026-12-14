#include "touchpad.h"

#include <math.h>
#include <stdlib.h>

// The panel has two points for each of the screen.
enum { CLICK_FRAMES = 3, GAP_FRAMES = 2, SLACK = 16, TAP_US = 250000, AGAIN_US = 300000, FASTEST = 100 };

struct Button {
    bool wanted, on;
    bool again;  // still on from a click, has to go off before it is held
    int frames;  // since the last change
    int clicks;  // still to do

    void hold() {
        wanted = true;
        again = on;
    }
    void let_go() {
        if (wanted && (!on || again)) clicks++;  // not seen by the Amiga yet
        wanted = again = false;
    }

    // The Amiga looks once per frame, so each state lasts some frames.
    bool step() {
        frames++;
        if (on && (!wanted || again) && frames >= CLICK_FRAMES) {
            on = again = false;
            frames = 0;
        } else if (!on && (wanted || clicks) && frames >= GAP_FRAMES) {
            if (clicks) {
                clicks--;
                again = wanted;
            }
            on = true;
            frames = 0;
        }
        return on;
    }
};

static Button left, right;
static SceTouchData seen;
static bool skip = true;
static int first = -1, second = -1;  // ids of the fingers
static int start_x, start_y, last_x, last_y;
static uint64_t start, tapped;
static bool moving, spent;           // spent: no tap any more
static float rest_x, rest_y;

static const SceTouchReport *find(const SceTouchData &t, int id) {
    for (unsigned i = 0; id >= 0 && i < t.reportNum; i++)
        if (t.report[i].id == id) return &t.report[i];
    return NULL;
}

void touchpad_reset() {
    skip = true;
    first = second = -1;
    left = right = Button();
    tapped = 0;
}

Touchpad touchpad(const SceTouchData &t, int bottom, uint64_t now) {
    if (first >= 0 && !find(t, first)) {
        if (left.wanted) {  // after a tap: the end of a drag or of a double click
            left.let_go();
        } else if (!moving && !spent && now - start < TAP_US) {
            left.clicks++;
            tapped = now;
        }
        first = -1;
    }
    if (second >= 0 && !find(t, second)) second = -1;
    if (right.wanted && (first < 0 || second < 0)) right.let_go();
    for (unsigned i = 0; i < t.reportNum && !skip; i++) {
        const SceTouchReport &r = t.report[i];
        if (find(seen, r.id) || r.y >= bottom * 2) continue;
        if (first < 0 && second < 0) {
            first = r.id;
            start_x = last_x = r.x;
            start_y = last_y = r.y;
            start = now;
            moving = spent = false;
            rest_x = rest_y = 0;
            if (tapped && now - tapped < AGAIN_US) left.hold();
            tapped = 0;
        } else if (first >= 0 && second < 0) {
            second = r.id;
            spent = true;
            if (!left.wanted) right.hold();
        }
    }
    skip = false;
    seen = t;

    Touchpad out = {};
    if (const SceTouchReport *r = find(t, first)) {
        if (!moving && (abs(r->x - start_x) > SLACK || abs(r->y - start_y) > SLACK)) {
            moving = true;
            last_x = r->x;
            last_y = r->y;
        }
        if (moving) {
            const float x = (r->x - last_x) / 2.0f, y = (r->y - last_y) / 2.0f;
            const float speed = sqrtf(x * x + y * y);
            const float gain = speed < 4 ? 1 : speed > 20 ? 2 : 1 + (speed - 4) / 16;  // fast strokes go further
            rest_x += x * gain;
            rest_y += y * gain;
            out.dx = (int)rest_x;
            out.dy = (int)rest_y;
            rest_x -= out.dx;
            rest_y -= out.dy;
            // The counters of the Amiga have eight bits.
            if (out.dx > FASTEST) out.dx = FASTEST;
            if (out.dx < -FASTEST) out.dx = -FASTEST;
            if (out.dy > FASTEST) out.dy = FASTEST;
            if (out.dy < -FASTEST) out.dy = -FASTEST;
            last_x = r->x;
            last_y = r->y;
        }
    }
    out.left = left.step();
    out.right = right.step();
    return out;
}
