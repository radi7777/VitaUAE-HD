#include "keyboard.h"

#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <stdlib.h>
#include <vita2d.h>

#include "keyboard_layout.h"

static_assert(KEYBOARD_TOP == 544 - KEYBOARD_H, "keyboard.h does not fit the picture");

asm(".section .rodata\n.global keyboard_png\n.balign 4\nkeyboard_png:\n.incbin \"" KEYBOARD_FILE "\"\n.balign 4\n.text");
extern "C" const char keyboard_png[];

extern void inputdevice_do_keyboard(int code, int state);  // inputdevice.cpp

enum { KEYS = sizeof keyboard_keys / sizeof *keyboard_keys, ROWS = 6, CAPS_LOCK = 0x62, FIRST = 0x50 };

static vita2d_texture *picture;
static bool us_keys, english_hint;
static volatile bool shown;
static int chosen;
static int line;              // row of the cursor, a key can have two
static int column = -1;       // where the cursor moves up and down
static volatile bool held[128];
static int down = -1;         // key under the pressed button
static unsigned before = ~0u; // buttons of the last frame
static int repeat;
static int finger = -1;       // id of the finger on a key
static SceTouchData touched;  // fingers of the last frame

static bool modifier(int code) { return code >= 0x60 && code <= 0x67 && code != CAPS_LOCK; }

static void send(int code, bool on) {
    if (held[code] == on) return;
    held[code] = on;
    inputdevice_do_keyboard(code, on);
}

void keyboard_init() {
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    picture = vita2d_load_PNG_buffer(keyboard_png);
    for (int i = 0; i < KEYS; i++)
        if (keyboard_keys[i].code == FIRST) chosen = i;
}

void keyboard_language(bool german_keys, bool german_hint) {
    us_keys = !german_keys;
    english_hint = !german_hint;
}

bool keyboard_shown() { return shown; }

static void release() {
    if (down >= 0 && down != CAPS_LOCK) send(down, false);
    down = -1;
}

void keyboard_show(bool on) {
    if (on == shown) return;
    shown = on;
    before = ~0u;
    finger = -1;
    if (on) {  // fingers already on the screen do not type
        sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touched, 1);
        return;
    }
    release();
    for (int code = 0; code < 128; code++)
        if (modifier(code)) send(code, false);
}

static int middle(const Key &k) { return k.x + k.w / 2; }

static void move(int dx, int dy) {
    const Key &from = keyboard_keys[chosen];
    if (dx) {  // the table is sorted by row and place
        int i = chosen;
        do {
            i = (i + dx + KEYS) % KEYS;
        } while (line < keyboard_keys[i].row || line >= keyboard_keys[i].row + keyboard_keys[i].rows);
        chosen = i;
        column = -1;
        return;
    }
    if (column < 0) column = middle(from);
    int best = chosen;
    while (keyboard_keys[best].code == from.code) {  // Return has two parts
        line = (line + dy + ROWS) % ROWS;
        int distance = 10000;
        for (int i = 0; i < KEYS; i++) {
            const Key &k = keyboard_keys[i];
            if (line < k.row || line >= k.row + k.rows) continue;
            const int d = column < k.x ? k.x - column : column > k.x + k.w ? column - k.x - k.w : 0;
            if (d < distance) {
                distance = d;
                best = i;
            }
        }
    }
    chosen = best;
}

static void press_chosen() {
    down = keyboard_keys[chosen].code;
    send(down, modifier(down) || down == CAPS_LOCK ? !held[down] : true);
}

static void let_go() {
    if (down < 0) return;
    if (!modifier(down) && down != CAPS_LOCK) {
        release();
        for (int code = 0; code < 128; code++)  // Shift and so on count for one key
            if (modifier(code)) send(code, false);
    }
    down = -1;
}

// The touch panel has twice the resolution of the screen.
static int key_at(int x, int y) {
    x /= 2;
    y = y / 2 - KEYBOARD_TOP;
    const int gap = 3;
    for (int i = 0; i < KEYS; i++) {
        const Key &k = keyboard_keys[i];
        if (x >= k.x - gap && x < k.x + k.w + gap && y >= k.y - gap && y < k.y + k.h + gap) return i;
    }
    return -1;
}

static bool among(const SceTouchData &t, int id) {
    for (unsigned i = 0; i < t.reportNum; i++)
        if (t.report[i].id == id) return true;
    return false;
}

// A finger holds the key it came down on. The next finger takes over, so that
// fast typing with two thumbs loses nothing.
static void touch_input() {
    SceTouchData now;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &now, 1) < 0) return;
    if (finger >= 0 && !among(now, finger)) {
        let_go();
        finger = -1;
    }
    for (unsigned i = 0; i < now.reportNum; i++) {
        const SceTouchReport &r = now.report[i];
        const int at = key_at(r.x, r.y);
        if (among(touched, r.id) || at < 0) continue;
        let_go();
        chosen = at;
        line = keyboard_keys[at].row;
        column = -1;
        finger = r.id;
        press_chosen();
    }
    touched = now;
}

void keyboard_input(unsigned buttons) {
    touch_input();
    const unsigned cursor = SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT;
    const unsigned press = SCE_CTRL_CROSS | SCE_CTRL_CIRCLE;
    unsigned hit = buttons & ~before;
    repeat = buttons & cursor && (buttons & cursor) == (before & cursor) ? repeat + 1 : 0;
    if (repeat > 18 && repeat % 4 == 0) hit |= buttons & cursor;
    before = buttons;

    if (finger < 0 && !(buttons & press)) let_go();
    if (down >= 0) return;  // the cursor waits
    if (hit & SCE_CTRL_LEFT) move(-1, 0);
    if (hit & SCE_CTRL_RIGHT) move(1, 0);
    if (hit & SCE_CTRL_UP) move(0, -1);
    if (hit & SCE_CTRL_DOWN) move(0, 1);
    if (hit & press) press_chosen();
}

static void draw_key(const Key &k, int sheet) {
    vita2d_draw_texture_part(picture, k.x, KEYBOARD_TOP + k.y, k.x, (us_keys * 3 + sheet) * KEYBOARD_H + k.y, k.w, k.h);
}

void keyboard_draw() {
    if (!shown || !picture) return;
    vita2d_draw_texture_part(picture, 0, KEYBOARD_TOP, 0, us_keys * 3 * KEYBOARD_H, KEYBOARD_W, KEYBOARD_H);
    vita2d_draw_texture_part(picture, HINT_X, KEYBOARD_TOP + HINT_Y, 0, 6 * KEYBOARD_H + english_hint * HINT_H, HINT_W, HINT_H);
    const int code = keyboard_keys[chosen].code;
    for (const Key &k : keyboard_keys) {
        if (held[k.code]) draw_key(k, 2);
        else if (k.code == code) draw_key(k, 1);
    }
    if (!held[code]) return;
    for (const Key &k : keyboard_keys)  // a held key under the cursor gets a frame
        if (k.code == code) {
            const unsigned c = RGBA8(255, 150, 40, 255);
            const int x = k.x, y = KEYBOARD_TOP + k.y;
            vita2d_draw_rectangle(x, y, k.w, 2, c);
            vita2d_draw_rectangle(x, y + k.h - 2, k.w, 2, c);
            vita2d_draw_rectangle(x, y, 2, k.h, c);
            vita2d_draw_rectangle(x + k.w - 2, y, 2, k.h, c);
        }
}
