// Vita frontend: program flow, video, audio and input around the libretro
// layer of uae4arm.
#include <psp2/appmgr.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vita2d.h>

#include <algorithm>
#include <string>
#include <vector>

#include "lang.h"
#include "keyboard.h"
#include "libretro.h"
#include "rtg_video.h"
#include "sound_buffer.h"
#include "touchpad.h"
#include "ui.h"
#include "vita_port.h"
#include "whdload.h"
#include "blockfile.h"

extern "C" {
int _newlib_heap_size_user = 128 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 1024 * 1024;
}

static const char *const SPEED_LOG = VITA_DATA_DIR "/speed.txt";
static const char *const AUTOSTART = VITA_DATA_DIR "/autostart.txt";

static SceCtrlData pad;
static Game game;
static Setup setup;
static int (&setting)[SETTINGS] = setup.value;

// ---------------------------------------------------------------------- audio
// The emulator writes into a ring buffer and waits when it is full, so the
// audio clock keeps it at the right speed. How full: sound_buffer.h.

enum { RATE = 44100, OUT_FRAMES = 256, RING_FRAMES = 8192 };
static int16_t ring[RING_FRAMES][2];
static volatile uint32_t ring_read, ring_write;
static volatile uint32_t underruns;
static SoundReserve reserve;
static uint32_t sound_left = ~0u;  // least samples left since the last Amiga frame
static bool sound_full;
static volatile bool sounding;
static uint32_t frame_audio;  // samples delivered by the current Amiga frame

static int audio_thread(SceSize, void *) {
    static int16_t out[2][OUT_FRAMES][2];
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, OUT_FRAMES, RATE, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) printf("audio port: 0x%08X\n", port);
    for (int n = 0;; n ^= 1) {
        uint32_t queued = __atomic_load_n(&ring_write, __ATOMIC_ACQUIRE) - ring_read;
        uint32_t take = std::min<uint32_t>(queued, OUT_FRAMES);
        for (uint32_t i = 0; i < take; i++)
            memcpy(out[n][i], ring[(ring_read + i) % RING_FRAMES], 4);
        memset(out[n][take], 0, (OUT_FRAMES - take) * 4);
        if (take < OUT_FRAMES && sounding) underruns = underruns + 1;
        __atomic_store_n(&ring_read, ring_read + take, __ATOMIC_RELEASE);
        if (queued - take < __atomic_load_n(&sound_left, __ATOMIC_RELAXED))
            __atomic_store_n(&sound_left, queued - take, __ATOMIC_RELAXED);
        if (port < 0) sceKernelDelayThread(1000000ll * OUT_FRAMES / RATE);
        else sceAudioOutOutput(port, out[n]);
    }
    return 0;
}

static uint64_t audio_wait_us;
extern bool vita_waited;  // retro_gfx.cpp

static size_t audio_batch(const int16_t *data, size_t frames) {
    uint64_t t = sceKernelGetProcessTimeWide();
    for (size_t i = 0; i < frames; i++) {
        while (ring_write - __atomic_load_n(&ring_read, __ATOMIC_ACQUIRE) >= reserve.limit) {
            vita_waited = sound_full = true;
            sceKernelDelayThread(500);
        }
        memcpy(ring[ring_write % RING_FRAMES], data + i * 2, 4);
        __atomic_store_n(&ring_write, ring_write + 1, __ATOMIC_RELEASE);
    }
    audio_wait_us += sceKernelGetProcessTimeWide() - t;
    frame_audio += frames;
    return frames;
}

static void audio_sample(int16_t l, int16_t r) {
    int16_t s[2] = { l, r };
    audio_batch(s, 1);
}

// ---------------------------------------------------------------------- video

static vita2d_texture *tex[2];
static int tex_index;
static volatile uint32_t rtg_us, rtg_shown;
static uint32_t copy_us, draw_us, show_wait_us;
static unsigned video_w, video_h;

extern int screen_is_picasso;  // retro_gfx.cpp
extern "C" void copy_screen_8bit(uint8_t *dst, const uint8_t *src, int bytes, const uint32_t *clut);
extern "C" void copy_screen_16bit_swap(uint8_t *dst, const uint8_t *src, int bytes);
extern "C" void copy_screen_32bit_to_16bit(uint8_t *dst, const uint8_t *src, int bytes);

extern float vblank_hz;  // custom.cpp: 50 or 60

// Enough lines for everything an Amiga usually shows in PAL.
enum { CORE_W = 768, CORE_H = 280, MIN_H = 180 };
struct Rect { int left, top, right, bottom; };
extern Rect vita_picture;   // drawing.cpp: where the core showed bitplanes last

static Rect join(const Rect &a, const Rect &b) {
    return { std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom) };
}

// Lines in one colour are border: many games open more lines than they use.
static bool plain_line(const uint16_t *p, int left, int right) {
    for (int x = left + 1; x < right; x++)
        if (p[x] != p[left]) return false;
    return true;
}

// The part of the frame to show. It grows at once and shrinks only after a
// while, so that the picture does not jump during a game.
static Rect picture_part(const uint8_t *data, size_t pitch, Rect now) {
    static const Rect none = { CORE_W, CORE_H, 0, 0 };
    static Rect recent[2] = { none, none };  // joined over about half a second each
    static int frames;
    now.left = std::max(now.left, 0);
    now.top = std::max(now.top, 0);
    now.right = std::min(now.right, (int)CORE_W);
    now.bottom = std::min(now.bottom, (int)CORE_H);
    if (now.right <= now.left || now.bottom <= now.top) now = { 64, 18, 704, 274 };
    if (++frames >= 25) {
        frames = 0;
        recent[0] = recent[1];
        recent[1] = now;
    } else recent[1] = join(recent[1], now);
    Rect r = join(recent[0], recent[1]);

    // What each size of screen really used so far.
    struct Used { Rect screen; int top, bottom, frames; };
    static Used used[8];
    static int next;
    Used *u = NULL;
    for (Used &k : used)
        if (k.frames && !memcmp(&k.screen, &r, sizeof r)) u = &k;
    if (!u) {
        u = &used[next++ % 8];
        *u = { r, r.bottom, r.top, 1 };
    }
    const auto line = [&](int y) { return (const uint16_t *)(data + y * pitch); };
    for (int y = r.top; y < u->top; y++)
        if (!plain_line(line(y), r.left, r.right)) u->top = y;
    for (int y = r.bottom; y > u->bottom && y > u->top; y--)
        if (!plain_line(line(y - 1), r.left, r.right)) u->bottom = y;
    if (u->bottom > u->top && u->frames < 200) u->frames++;
    if (u->frames >= 150) {
        r.top = std::max(r.top, u->top - 2);
        r.bottom = std::min(r.bottom, u->bottom + 2);
    }
    // Not too close to a few lines of text.
    const int missing = MIN_H - (r.bottom - r.top);
    if (missing > 0) {
        r.top = std::min(std::max(r.top - missing / 2, 0), CORE_H - MIN_H);
        r.bottom = r.top + MIN_H;
    }
    return r;
}

static float part[4];  // left, top, right, bottom; moves smoothly to the wanted one

static void follow_part(const Rect &r) {
    const float want[4] = { (float)r.left, (float)r.top, (float)r.right, (float)r.bottom };
    for (int i = 0; i < 4; i++) {
        const float d = want[i] - part[i];
        part[i] = part[2] <= 0 || fabsf(d) < 0.5f ? want[i] : part[i] + d * 0.2f;
    }
}

// Inside a scene.
static void place_picture(vita2d_texture *t, unsigned width, unsigned height, bool rtg) {
    const int mode = setting[SET_PICTURE];
    const int room = keyboard_shown() ? KEYBOARD_TOP : 544;  // the picture moves above the keyboard
    if (rtg) {  // square pixels
        const float scale = std::min(960.0f / width, (float)room / height);
        const int w = width * scale, h = height * scale;
        vita2d_draw_texture_part_scale(t, (960 - w) / 2, (room - h) / 2, 0, 0, width, height, (float)w / width, (float)h / height);
        return;
    }
    // 270 lines of 768 pixels fill a 4:3 screen in PAL. NTSC lines are higher.
    const float aspect = 270.0f / 768 * 4 / 3 * (vblank_hz > 55 ? 0.89f : 1.0f);
    float left = part[0], top = part[1], w = part[2] - part[0], h = part[3] - part[1], sx, sy = room / h;
    if (keyboard_shown()) {
        sx = std::min(sy * aspect, 960 / w);
    } else if (mode == PICTURE_EXACT) {
        sx = 1;
        sy = 2;
        if (h > 272) {
            top += (h - 272) / 2;
            h = 272;
        }
    } else sx = mode == PICTURE_FULL ? 960 / w : std::min(sy * aspect, 960 / w);
    vita2d_draw_texture_part_scale(t, (int)((960 - w * sx) / 2), (int)((room - h * sy) / 2), left, top, w, h, sx, sy);
}

static volatile int shown_fps;   // frames of the Amiga in the last second
static volatile bool finishing;  // see finish_writing()

static void draw_picture(vita2d_texture *t, unsigned width, unsigned height, bool rtg) {
    vita2d_start_drawing();
    vita2d_clear_screen();
    place_picture(t, width, height, rtg);
    keyboard_draw();
    if (setting[SET_FPS] && shown_fps) ui_fps(shown_fps);
    if (finishing) ui_banner(tr("Festplatte wird gesichert ..."));
    vita2d_end_drawing();
    vita2d_swap_buffers();
}

// The NEON functions work in fixed steps. What they write too much is covered
// by the next line or lies behind the picture.
void rtg_convert(const RtgFrame &f, uint8_t *dst, int pitch) {
    const int step = f.bytes_per_pixel == 2 ? 128 : 64;
    const int bytes = (f.width * f.bytes_per_pixel + step - 1) & ~(step - 1);
    const uint8_t *src = f.src;
    for (int y = 0; y < f.height; y++, src += f.bytes_per_row, dst += pitch) {
        if (f.bytes_per_pixel == 1) copy_screen_8bit(dst, src, bytes, f.clut);
        else if (f.bytes_per_pixel == 2) copy_screen_16bit_swap(dst, src, bytes);
        else copy_screen_32bit_to_16bit(dst, src, bytes);
    }
}

static RtgFrame rtg_frame;
static SceUID rtg_start = -1, rtg_frame_lock, rtg_busy_lock;
static volatile bool rtg_active;
volatile uint32_t vita_rtg_vblanks;

static int rtg_thread(SceSize, void *) {
    static RtgFrame f;
    for (;;) {
        sceKernelWaitSema(rtg_start, 1, NULL);
        while (rtg_active) {
            sceDisplayWaitVblankStart();
            vita_rtg_vblanks = vita_rtg_vblanks + 1;
            sceKernelLockMutex(rtg_busy_lock, 1, NULL);
            if (rtg_active) {
                sceKernelLockMutex(rtg_frame_lock, 1, NULL);
                f = rtg_frame;
                sceKernelUnlockMutex(rtg_frame_lock, 1);
                const uint64_t t0 = sceKernelGetProcessTimeWide();
                tex_index ^= 1;
                vita2d_texture *t = tex[tex_index];
                rtg_convert(f, (uint8_t *)vita2d_texture_get_datap(t), vita2d_texture_get_stride(t));
                draw_picture(t, f.width, f.height, true);
                rtg_us += sceKernelGetProcessTimeWide() - t0;
                rtg_shown++;
            }
            sceKernelUnlockMutex(rtg_busy_lock, 1);
        }
    }
    return 0;
}

static void wait_for_picture();

bool vita_rtg_show(const RtgFrame &f) {
    if (f.width > 1280 || f.height > 1024) return false;
    if (rtg_start < 0) {
        rtg_start = sceKernelCreateSema("rtg start", 0, 0, 1, NULL);
        rtg_frame_lock = sceKernelCreateMutex("rtg frame", 0, 0, NULL);
        rtg_busy_lock = sceKernelCreateMutex("rtg busy", 0, 0, NULL);
        SceUID t = sceKernelCreateThread("rtg", rtg_thread, 0x10000100 - 10, 64 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, NULL);
        sceKernelStartThread(t, 0, NULL);
    }
    sceKernelLockMutex(rtg_frame_lock, 1, NULL);
    rtg_frame = f;
    sceKernelUnlockMutex(rtg_frame_lock, 1);
    video_w = f.width;
    video_h = f.height;
    if (!rtg_active) {
        wait_for_picture();
        rtg_active = true;
        sceKernelSignalSema(rtg_start, 1);
    }
    return true;
}

// The picture of the Amiga is copied and drawn by a thread of its own while the
// emulator already works on the next frame in the other buffer.
extern void vita_set_screen(uint8_t *pixels);  // drawing.cpp
uint32_t vita_render_wait_us, vita_compile_us, vita_compiled;  // where the core's time goes, for the log
static SceUID show_start = -1, show_idle;
static struct { const uint8_t *data; unsigned width, height; size_t pitch; Rect picture; } to_show;

static int show_thread(SceSize, void *) {
    for (;;) {
        sceKernelWaitSema(show_start, 1, NULL);
        __sync_synchronize();
        const uint64_t t0 = sceKernelGetProcessTimeWide();
        const auto f = to_show;
        tex_index ^= 1;
        vita2d_texture *t = tex[tex_index];
        uint8_t *dst = (uint8_t *)vita2d_texture_get_datap(t);
        const unsigned stride = vita2d_texture_get_stride(t);
        for (unsigned y = 0; y < f.height; y++) memcpy(dst + y * stride, f.data + y * f.pitch, f.width * 2);
        if (f.width == CORE_W && f.height == CORE_H) follow_part(picture_part(f.data, f.pitch, f.picture));
        const uint64_t t1 = sceKernelGetProcessTimeWide();
        copy_us += t1 - t0;
        draw_picture(t, f.width, f.height, false);
        draw_us += sceKernelGetProcessTimeWide() - t1;
        __sync_synchronize();
        sceKernelSignalSema(show_idle, 1);
    }
    return 0;
}

// Until then nobody else may draw.
static void wait_for_picture() {
    if (show_start < 0) return;
    sceKernelWaitSema(show_idle, 1, NULL);
    sceKernelSignalSema(show_idle, 1);
}

void vita_rtg_stop(void) {
    if (!rtg_active) return;
    rtg_active = false;
    sceKernelLockMutex(rtg_busy_lock, 1, NULL);
    sceKernelUnlockMutex(rtg_busy_lock, 1);
}

static void video_refresh(const void *data, unsigned width, unsigned height, size_t pitch) {
    if (!data || !width || !height || width > 1280 || height > 1024) return;
    if (screen_is_picasso) return;  // rtg_thread draws
    vita_rtg_stop();
    static uint8_t *buffer[2];
    if (show_start < 0) {
        buffer[0] = (uint8_t *)data;
        buffer[1] = (uint8_t *)memalign(64, 1280 * 1024 * 2);
        if (!buffer[1]) abort();
        memset(buffer[1], 0, 1280 * 1024 * 2);
        show_idle = sceKernelCreateSema("picture shown", 0, 1, 1, NULL);
        show_start = sceKernelCreateSema("picture", 0, 0, 1, NULL);
        sceKernelStartThread(sceKernelCreateThread("picture", show_thread, 0x10000100 - 10, 64 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, NULL), 0, NULL);
    }
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    sceKernelWaitSema(show_idle, 1, NULL);
    show_wait_us += sceKernelGetProcessTimeWide() - t0;
    video_w = width;
    video_h = height;
    to_show = { (const uint8_t *)data, width, height, pitch, vita_picture };
    vita_set_screen(buffer[data == buffer[0]]);
    __sync_synchronize();
    sceKernelSignalSema(show_start, 1);
}

// ---------------------------------------------------------------------- input

extern void inputdevice_do_keyboard(int code, int state);  // inputdevice.cpp

static bool is_cd;                // CD32 pads have more buttons of their own
static unsigned ignored = ~0u;    // held since a menu, not for the game
static bool menu_wanted;
static bool fire2, jump, autofire;
static Touchpad touch_mouse;

extern void setmousestate(int mouse, int axis, int data, int isabs);  // inputdevice.cpp

static bool pressed(unsigned button) { return pad.buttons & ~ignored & button; }

// Once per frame, before the core asks for anything.
static void read_buttons() {
    static bool select_held, combined, key_down[3];
    static unsigned frame;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    ignored &= pad.buttons;
    frame++;

    // SELECT alone acts when released, because with START it opens the menu.
    const bool select = pressed(SCE_CTRL_SELECT);
    if (select && !select_held) combined = false;
    if (select && pressed(SCE_CTRL_START)) menu_wanted = combined = true;
    if (select_held && !select && !combined) keyboard_show(!keyboard_shown());
    select_held = select;

    if (keyboard_shown()) {
        unsigned b = pad.buttons & ~ignored;
        if (pad.ly < 64) b |= SCE_CTRL_UP;
        if (pad.ly > 192) b |= SCE_CTRL_DOWN;
        if (pad.lx < 64) b |= SCE_CTRL_LEFT;
        if (pad.lx > 192) b |= SCE_CTRL_RIGHT;
        keyboard_input(b);
    }

    touch_mouse = Touchpad();
    SceTouchData fingers;
    if (setting[SET_TOUCH] || menu_wanted || sceTouchPeek(SCE_TOUCH_PORT_FRONT, &fingers, 1) < 0) touchpad_reset();
    else {
        touch_mouse = touchpad(fingers, keyboard_shown() ? KEYBOARD_TOP : 544, sceKernelGetProcessTimeWide());
        if (touch_mouse.dx) setmousestate(0, 0, touch_mouse.dx, 0);
        if (touch_mouse.dy) setmousestate(0, 1, touch_mouse.dy, 0);
    }

    static const unsigned buttons[3] = { SCE_CTRL_CIRCLE, SCE_CTRL_TRIANGLE, SCE_CTRL_SQUARE };
    static const int keys[] = { 0, 0, 0, 0, 0x40, 0x44, 0x45, 0x50 };  // Amiga key codes, in the order of BUTTON_*
    static int key_code[3];
    fire2 = jump = autofire = false;
    for (int i = 0; i < 3; i++) {
        const int use = setting[SET_CIRCLE + i];
        const bool on = pressed(buttons[i]) && !keyboard_shown() && !is_cd;
        fire2 |= on && use == BUTTON_FIRE2;
        jump |= on && use == BUTTON_JUMP;
        autofire |= on && use == BUTTON_AUTOFIRE && frame / 3 % 2;
        const bool key = on && use >= BUTTON_SPACE;
        if (key != key_down[i]) {
            if (key) key_code[i] = keys[use];
            inputdevice_do_keyboard(key_code[i], key);
            key_down[i] = key;
        }
    }
}

static void input_poll() {}

static int16_t stick(uint8_t v) { return (int16_t)std::max(-32767, std::min(32767, (v - 128) * 256)); }

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0) return 0;
    if (device == RETRO_DEVICE_ANALOG && index == RETRO_DEVICE_INDEX_ANALOG_RIGHT)
        return stick(id == RETRO_DEVICE_ID_ANALOG_X ? pad.rx : pad.ry);
    if (device != RETRO_DEVICE_JOYPAD) return 0;
    const bool mouse_button = id == RETRO_DEVICE_ID_JOYPAD_L2 || id == RETRO_DEVICE_ID_JOYPAD_R2;
    if (keyboard_shown() && !mouse_button) return 0;
    switch (id) {
    case RETRO_DEVICE_ID_JOYPAD_UP:     return pressed(SCE_CTRL_UP) || pad.ly < 64 || jump;
    case RETRO_DEVICE_ID_JOYPAD_DOWN:   return (pressed(SCE_CTRL_DOWN) || pad.ly > 192) && !jump;
    case RETRO_DEVICE_ID_JOYPAD_LEFT:   return pressed(SCE_CTRL_LEFT) || pad.lx < 64;
    case RETRO_DEVICE_ID_JOYPAD_RIGHT:  return pressed(SCE_CTRL_RIGHT) || pad.lx > 192;
    case RETRO_DEVICE_ID_JOYPAD_B:      return pressed(SCE_CTRL_CROSS) || autofire;
    case RETRO_DEVICE_ID_JOYPAD_A:      return is_cd ? pressed(SCE_CTRL_CIRCLE) : fire2;
    case RETRO_DEVICE_ID_JOYPAD_Y:      return pressed(SCE_CTRL_SQUARE);    // CD32 only
    case RETRO_DEVICE_ID_JOYPAD_X:      return pressed(SCE_CTRL_TRIANGLE);  // CD32 only
    case RETRO_DEVICE_ID_JOYPAD_L2:     return pressed(SCE_CTRL_LTRIGGER) || touch_mouse.left;  // left mouse button
    case RETRO_DEVICE_ID_JOYPAD_R2:     return pressed(SCE_CTRL_RTRIGGER) || touch_mouse.right;  // right mouse button
    }
    return 0;
}

// ---------------------------------------------------------------- environment

// More settings for the core, read by libretro/core/cmdline.cpp.
std::vector<std::string> vita_core_options;

// True if they name the disks as well, otherwise cmdline.cpp adds the file.
bool vita_core_drives;

// Hard disk images with a partition table have "RDSK" in one of the first blocks.
static bool has_partitions(const std::string &path) {
    bool found = false;
    if (BlockFile *f = bf_open(path.c_str(), "rb")) {
        char b[512];
        for (int i = 0; i < 16 && !found && bf_read(b, 1, sizeof b, f) == sizeof b; i++) found = !memcmp(b, "RDSK", 4);
        bf_close(f);
    }
    return found;
}

static bool whd_ended() {
    static int frames;
    struct stat st;
    return game.kind == KIND_WHDLOAD && ++frames % 50 == 0 && !stat(whd_end_mark(VITA_DATA_DIR).c_str(), &st);
}

static void core_log(enum retro_log_level, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static bool environment(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        // Only CD32 and CDTV take their ROMs from here, under fixed names.
        *(const char **)data = access(KICKSTART_DIR "/kick40060.CD32", F_OK) ? OLD_KICKSTART_DIR : KICKSTART_DIR;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_CONTENT_DIRECTORY:
        *(const char **)data = VITA_DATA_DIR;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        static const char *const values[][2] = {
            { "uae4arm_resolution", "768x280" },
            { "uae4arm_fastmem", "None" },
            { "uae4arm_linedoubling", "off" },
            { "uae4arm_fastcopper", "on" },
        };
        struct retro_variable *var = (struct retro_variable *)data;
        var->value = NULL;
        static const char *const speeds[] = { "100", "200", "400", "800" };
        if (!strcmp(var->key, "uae4arm_model")) var->value = is_cd ? "Auto" : setup.has_machine ? core_model(setup.machine) : "A1200";
        if (!strcmp(var->key, "uae4arm_floppy_speed")) var->value = speeds[setting[SET_FLOPPY]];
        if (!strcmp(var->key, "uae4arm_leds_on_screen")) var->value = "off";
        for (auto &v : values)
            if (!strcmp(var->key, v[0])) var->value = v[1];
        return var->value != NULL;
    }
    case RETRO_ENVIRONMENT_SET_MESSAGE:
        printf("message: %s\n", ((const struct retro_message *)data)->msg);
        return true;
    }
    return false;
}

// ----------------------------------------------------------------- game start

// Optional file for unattended tests: path or "amiga:" and a name, then lines as
// in a profile, or "uae:cachesize=0" for the core.
static std::vector<std::string> test_options;
static std::string autostart() {
    const std::vector<std::string> lines = read_lines(AUTOSTART);
    if (lines.empty()) return "";
    remove(AUTOSTART);
    if (lines[0] == "selftest") return lines[0];
    game = ui_find(lines[0]);
    setup = ui_setup(game, std::vector<std::string>(lines.begin() + 1, lines.end()));
    for (const std::string &l : lines)
        if (l.compare(0, 4, "uae:") == 0) test_options.push_back(l.substr(4));
    const std::string problem = ui_prepare(game, setup);
    if (!problem.empty()) printf("problem: %s\n", problem.c_str());
    return lines[0];
}

static void apply_keyboard() {
    const int k = setting[SET_KEYBOARD];
    keyboard_language(k ? k == 1 : !is_english(), !is_english());
}

static void apply_filter() {
    const SceGxmTextureFilter f = setting[SET_FILTER] ? SCE_GXM_TEXTURE_FILTER_POINT : SCE_GXM_TEXTURE_FILTER_LINEAR;
    for (vita2d_texture *t : tex) vita2d_texture_set_filters(t, f, f);
}

extern void disk_insert(int num, const char *name);  // disk.cpp
extern void uae_reset(int hardreset, int keyboardreset);

static void pause_background() { place_picture(tex[tex_index], video_w, video_h, screen_is_picasso); }

static PauseResult pause_menu() {
    keyboard_show(false);
    static int drive[2] = { 0, game.files.size() < 2 || setting[SET_DF1] ? -1 : 1 };
    vita_rtg_stop();
    wait_for_picture();
    sounding = false;
    int wanted[2] = { drive[0], drive[1] };
    if (is_cd) wanted[0] = -1;
    const PauseResult r = ui_pause(game, wanted, setting[SET_PICTURE], setting[SET_FPS], pause_background);
    for (int d = 0; d < 2; d++)
        if (wanted[d] >= 0 && wanted[d] != drive[d]) disk_insert(d, game.files[drive[d] = wanted[d]].c_str());
    const Setup now = ui_setup(game);
    for (int i = 0; i < SETTINGS; i++)
        if (!setting_info[i].hardware) setting[i] = now.value[i];
    apply_filter();
    apply_keyboard();
    ignored = ~0u;
    menu_wanted = false;
    return r;
}

// ----------------------------------------------------------------------- main

#undef NDEBUG
#define main blockfile_test
#include "tools/test_blockfile.cpp"
#undef main

// While the Amiga is silent the core delivers no samples, so there is no
// audio clock to wait for. Use the system clock for those frames.
static void pace_frame() {
    static uint64_t due;
    sounding = frame_audio != 0;
    reserve.frame(sounding, underruns, __atomic_exchange_n(&sound_left, ~0u, __ATOMIC_RELAXED), sound_full);
    sound_full = false;
    frame_audio = 0;
    uint64_t now = sceKernelGetProcessTimeWide();
    if (sounding) {
        due = 0;
        return;
    }
    const uint64_t period = (uint64_t)(1000000.0f / (vblank_hz > 1 ? vblank_hz : 50.0f));
    due = due && now < due + 4 * period ? due + period : now;
    if (due > now) {
        vita_waited = true;
        sceKernelDelayThread(due - now);
        audio_wait_us += due - now;
    }
}

// Amiga file systems keep changes in memory for some seconds (PFS3: about 5).
// Let them reach the disk before the Amiga is switched off.
static void finish_writing() {
    bool disk = game.kind == KIND_HARD_DISK || game.kind == KIND_CONFIG;
    for (const std::string &hd : setup.machine.hd) disk |= !hd.empty();
    if (!disk) return;
    memset(&pad, 0, sizeof pad);
    pad.lx = pad.ly = pad.rx = pad.ry = 128;
    fire2 = jump = autofire = false;
    touch_mouse = Touchpad();
    finishing = true;
    const uint64_t end = sceKernelGetProcessTimeWide() + 7000000;
    while (sceKernelGetProcessTimeWide() < end) {
        retro_run();
        pace_frame();
    }
    finishing = false;
}

extern uint8_t *vita_amiga_memory();

// Counterpart of tools/bench.s.
static void log_bench() {
    static uint32_t last;
    static uint64_t since;
    const uint8_t *p = vita_amiga_memory();
    if (!p) return;
    p += 0x3f0;
    const uint32_t mark = p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    if (mark == last || mark >> 8 != 0x42454e) return;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (FILE *f = fopen(VITA_DATA_DIR "/bench.txt", mark & 255 ? "a" : "w")) {
        if (mark & 255) fprintf(f, "test %u: %.2f s\n", (unsigned)(mark & 255), (now - since) / 1e6);
        fclose(f);
    }
    last = mark;
    since = now;
}

static void count_fps() {
    static uint64_t since;
    static int frames;
    frames++;
    const uint64_t now = sceKernelGetProcessTimeWide(), us = now - since;
    if (us < 1000000) return;
    if (us < 2000000) shown_fps = (int)(frames * 1e6 / us + 0.5);
    since = now;
    frames = 0;
}

static void log_speed() {
    static uint64_t last;
    static int frames;
    static uint32_t last_underruns;
    if (++frames < 250) return;
    uint64_t now = sceKernelGetProcessTimeWide();
    if (last) {
        double us = (double)(now - last);
        // Opened per line: the Vita only stores the size of a file on close.
        if (FILE *f = fopen(SPEED_LOG, "a")) {
            fprintf(f, "%.1f fps (Amiga %.1f), busy %.0f%%, underruns %u, sound reserve %.0f ms\n", frames * 1e6 / us, vblank_hz,
                    100.0 * (us - audio_wait_us) / us, (unsigned)(underruns - last_underruns), reserve.limit * 1e3 / RATE);
            fprintf(f, "  video %ux%u, rtg %.1f fps %.1f ms, copy %.1f ms, draw %.1f ms, wait %.1f ms\n", video_w, video_h,
                    rtg_shown * 1e6 / us, rtg_us / 1e3 / (rtg_shown ? rtg_shown : 1), copy_us / 1e3 / frames, draw_us / 1e3 / frames, show_wait_us / 1e3 / frames);
            fprintf(f, "  waited for lines %.1f ms per frame, compiled %u blocks in %.1f ms per frame\n",
                    vita_render_wait_us / 1e3 / frames, (unsigned)vita_compiled, vita_compile_us / 1e3 / frames);
            vita_jit_stats(f);
            fclose(f);
        }
    }
    last = now;
    rtg_us = rtg_shown = copy_us = draw_us = show_wait_us = vita_render_wait_us = vita_compile_us = vita_compiled = 0;
    last_underruns = underruns;
    audio_wait_us = 0;
    frames = 0;
}

int main() {
    sceIoMkdir(VITA_DATA_DIR, 0777);
    sceIoMkdir(VITA_DATA_DIR "/conf", 0777);
    sceIoMkdir(VITA_DATA_DIR "/saves", 0777);
    freopen(VITA_DATA_DIR "/stdout.txt", "w", stdout);
    setvbuf(stdout, NULL, _IOLBF, 1024);

    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    vita2d_init();
    ui_init();
    keyboard_init();
    for (auto &t : tex) {
        t = vita2d_create_empty_texture_format(1280, 1024, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB);
        if (!t) {
            printf("no texture memory\n");
            return 1;
        }
    }

    std::string file = autostart();
    if (file == "selftest") {
        // Needs hd/test.img and hd/test.vhd with the same contents.
        char img[] = VITA_DATA_DIR "/hd/test.img", vhd[] = VITA_DATA_DIR "/hd/test.vhd";
        char *args[] = { NULL, img, vhd };
        blockfile_test(3, args);
        if (FILE *f = fopen(VITA_DATA_DIR "/selftest.txt", "w")) {
            fputs("ok\n", f);
            fclose(f);
        }
        sceKernelExitProcess(0);
    }
    const bool unattended = !file.empty();
    if (!unattended) {
        game = ui_choose();
        setup = ui_setup(game);
        ui_remember(game);
        file = game.id();
    }
    is_cd = game.kind == KIND_CD;
    vita_core_drives = setup.has_machine;
    vita_core_options = core_options(game, setup.has_machine ? &setup.machine : NULL, setup.has_kick ? &setup.kick : NULL, setting,
                                     setup.share, VITA_DATA_DIR, has_partitions);
    vita_core_options.insert(vita_core_options.end(), test_options.begin(), test_options.end());
    apply_filter();
    apply_keyboard();
    vita2d_set_clear_color(RGBA8(0, 0, 0, 255));
    const char *const model = setup.has_machine ? setup.machine.name.c_str() : "";
    printf("start: %s (%s)\n", file.c_str(), model);
    if (FILE *f = fopen(SPEED_LOG, "w")) {
        fprintf(f, "%s (%s)\n", file.c_str(), model);
        fclose(f);
    }
    vita2d_set_vblank_wait(0);

    SceUID audio = sceKernelCreateThread("audio", audio_thread, 0x10000100 - 20, 64 * 1024, 0, OTHER_CORES, NULL);
    sceKernelStartThread(audio, 0, NULL);

    retro_set_environment(environment);
    retro_set_video_refresh(video_refresh);
    retro_set_audio_sample(audio_sample);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(input_poll);
    retro_set_input_state(input_state);
    retro_init();

    struct retro_game_info info;
    memset(&info, 0, sizeof info);
    info.path = file.c_str();
    retro_load_game(&info);
    printf("core loaded\n");

    for (;;) {
        read_buttons();
        if (menu_wanted) {
            const PauseResult r = pause_menu();
            reserve.interrupted();
            if (r != PAUSE_RESUME) finish_writing();
            if (r == PAUSE_LEAVE) break;
            if (r == PAUSE_RESET) uae_reset(1, 1);
        }
        retro_run();
        pace_frame();
        if (whd_ended()) break;
        if (unattended) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
        count_fps();
        log_speed();
        log_bench();
    }
    vita_rtg_stop();
    wait_for_picture();
    if (screen_is_picasso) ui_save_picture(game, tex[tex_index], 0, 0, video_w, video_h);
    else ui_save_picture(game, tex[tex_index], part[0], part[1], part[2] - part[0], part[3] - part[1]);
    // A fresh process is the simplest clean way back to the library.
    fflush(stdout);
    sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
    sceKernelExitProcess(0);
    return 0;
}
