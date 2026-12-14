// Host test: random writes to a VHD must give the same disk as a plain file.
// usage: test_blockfile raw.img copy.vhd [compare]
#include "../blockfile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#ifdef __vita__
static void note(const char *what, int n) {
    if (FILE *f = fopen(VITA_DATA_DIR "/selftest.log", "a")) {
        fprintf(f, "%8u ms  %s %d\n", (unsigned)(sceKernelGetProcessTimeWide() / 1000), what, n);
        fclose(f);
    }
}
#else
static void note(const char *what, int n) { fprintf(stderr, "%s %d\n", what, n); }
#endif
#define CHECK(x) do { if (!(x)) { note("FAILED " #x, __LINE__); exit(1); } } while (0)

static void compare(BlockFile *a, BlockFile *b) {
    std::vector<uint8_t> x(1 << 20), y(1 << 20);
    bf_seek(a, 0, SEEK_END); bf_seek(b, 0, SEEK_END);
    CHECK(bf_tell(a) == bf_tell(b));
    bf_seek(a, 0, SEEK_SET); bf_seek(b, 0, SEEK_SET);
    for (;;) {
        size_t n = bf_read(x.data(), 1, x.size(), a), m = bf_read(y.data(), 1, y.size(), b);
        CHECK(n == m && !memcmp(x.data(), y.data(), n));
        if (!n) return;
    }
}

int main(int argc, char **argv) {
    const bool only = argc > 3;
    BlockFile *raw = bf_open(argv[1], only ? "rb" : "r+b"), *vhd = bf_open(argv[2], only ? "rb" : "r+b");
    CHECK(raw && vhd);
    note("start", 0);
    compare(raw, vhd);
    note("compared", 0);
    if (!only) {
        bf_seek(raw, 0, SEEK_END);
        const int64_t size = bf_tell(raw);
        std::vector<uint8_t> buf(3 << 20);
        for (int i = 0; i < 400; i++) {
            const int64_t pos = ((int64_t)random() * 512) % size;
            const size_t len = i % 10 ? (random() % 64 + 1) * 512 : (random() % 6000 + 1) * 512;
            uint32_t x = random() | 1;
            for (size_t k = 0; k < len; k += 4) {
                x ^= x << 13, x ^= x >> 17, x ^= x << 5;
                const uint32_t word = i % 7 ? x : 0;
                memcpy(&buf[k], &word, 4);
            }
#ifdef __vita__
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
            bf_seek(raw, pos, SEEK_SET); bf_seek(vhd, pos, SEEK_SET);
            CHECK(bf_write(buf.data(), 1, len, raw) == bf_write(buf.data(), 1, len, vhd));
            if (i % 10 == 9) note("writes", i + 1);
            if (i % 100 == 99) { bf_close(vhd); vhd = bf_open(argv[2], "r+b"); CHECK(vhd); compare(raw, vhd); }
        }
        CHECK(bf_seek(vhd, size - 512, SEEK_SET) == 0 && bf_read(buf.data(), 1, 4096, vhd) == 512);
    }
    bf_close(raw); bf_close(vhd);
    note("all ok", 0);
    return 0;
}
