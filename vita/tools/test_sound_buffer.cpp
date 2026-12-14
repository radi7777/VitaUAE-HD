// Simulates emulator and sound output to see how ../sound_buffer.h behaves:
//   c++ -std=c++11 -o /tmp/t vita/tools/test_sound_buffer.cpp && /tmp/t
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>
#include "../sound_buffer.h"

enum { OUT = 256, FRAME = 882 };
static bool ok = true;

struct Sim {
    SoundReserve r;
    int fixed = 0;              // a fixed limit instead, for comparison
    int out = OUT;
    double now = 0, next_out = 0;  // ms
    uint32_t queued = 0, breaks = 0, left = ~0u;
    bool sounding = false;
    double level = 0; long levels = 0;

    uint32_t limit() { return fixed ? fixed : r.limit; }
    void until(double t) {
        while (next_out <= t) {
            const uint32_t take = queued < (uint32_t)out ? queued : out;
            if (take < (uint32_t)out && sounding) breaks++;
            level += queued; levels++;
            queued -= take;
            if (queued < left) left = queued;
            next_out += out / 44.1;
        }
        if (now < t) now = t;
    }
    // One frame that takes `ms` to compute and delivers its sound in `pieces`.
    void frame(double ms, int pieces, bool sound = true) {
        bool full = false;
        const double start = now;
        for (int p = 0; p < pieces; p++) {
            until(now + ms / pieces);
            if (!sound) continue;
            for (int n = FRAME * (p + 1) / pieces - FRAME * p / pieces; n; n--) {
                while (queued >= limit()) { full = true; until(now + 0.5); }
                queued++;
            }
        }
        sounding = sound;
        r.frame(sound, breaks, left, full);
        left = ~0u;
        if (!sound) until(start + 20);
    }
};

static double rnd() { return rand() / (double)RAND_MAX; }

template <class F> static void run(const char *name, int pieces, F cost, uint32_t most_limit, uint32_t most_breaks) {
    Sim a, b;
    b.fixed = 3072;
    b.out = 512;
    uint32_t before = 0;
    const int N = 50 * 120;
    for (int i = 0; i < N; i++) {
        const double c = cost(i);
        if (i == N / 2) { before = a.breaks; a.level = a.levels = 0; b.level = b.levels = 0; }
        a.frame(c < 0 ? 5 : c, pieces, c >= 0);
        b.frame(c < 0 ? 5 : c, pieces, c >= 0);
    }
    const uint32_t late = a.breaks - before;
    const bool good = a.r.limit <= most_limit && late <= most_breaks;
    ok &= good;
    printf("%-34s reserve %4.0f ms, waiting %4.0f ms (before %4.0f), breaks first/second minute %u/%u (before %u in all) %s\n", name,
           a.r.limit / 44.1, a.level / a.levels / 44.1, b.level / b.levels / 44.1, before, late, b.breaks, good ? "" : "BAD");
}

int main() {
    for (int pieces : { 1, 4, 20 }) {
        printf("sound in %d pieces per frame\n", pieces);
        run("easy game, 8 ms", pieces, [](int) { return 8.0; }, 1280, 0);
        run("heavy game, 14 to 19 ms", pieces, [](int) { return 14 + 5 * rnd(); }, 1800, 3);
        run("stall of 30 ms every 3 s", pieces, [](int i) { return i % 150 ? 10.0 : 30.0; }, 2400, 3);
        run("stall of 60 ms every 3 s", pieces, [](int i) { return i % 150 ? 10.0 : 60.0; }, 3072, 5);
        run("stall of 60 ms every 30 s", pieces, [](int i) { return i % 1500 ? 10.0 : 60.0; }, 3072, 60);
        run("loading for 10 s, then easy", pieces, [](int i) { return i < 500 ? 5 + 40 * rnd() : 8.0; }, 1280, 0);
        run("always too slow, 25 ms", pieces, [](int) { return 25.0; }, 1792, 1000000);
        run("single sounds with silence", pieces, [](int i) { return i % 60 < 20 ? 10.0 : -1.0; }, 1280, 1000000);
    }
    puts(ok ? "ok" : "FAILED");
    return !ok;
}
