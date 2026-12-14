#include "blockfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#ifdef __vita__
#include <psp2/io/fcntl.h>
#define OPEN(path, ro) sceIoOpen(path, (ro) ? SCE_O_RDONLY : SCE_O_RDWR, 0)
#define PREAD(fd, buf, n, pos) sceIoPread(fd, buf, n, pos)
#define PWRITE(fd, buf, n, pos) sceIoPwrite(fd, buf, n, pos)
#define LENGTH(fd) sceIoLseek(fd, 0, SCE_SEEK_END)
#define SYNC(fd) sceIoSyncByFd(fd, 0)
#define CLOSE(fd) sceIoClose(fd)
#else
#include <fcntl.h>
#include <unistd.h>
#define OPEN(path, ro) open(path, (ro) ? O_RDONLY : O_RDWR)
#define PREAD(fd, buf, n, pos) pread(fd, buf, n, pos)
#define PWRITE(fd, buf, n, pos) pwrite(fd, buf, n, pos)
#define LENGTH(fd) lseek(fd, 0, SEEK_END)
#define SYNC(fd) fsync(fd)
#define CLOSE(fd) close(fd)
#endif

static const uint32_t UNUSED = 0xffffffff;

struct BlockFile {
    int fd;
    bool readonly;
    int64_t size, pos;
    // Dynamic VHD only.
    bool vhd;
    uint8_t footer[512];
    int64_t footer_pos, bat_pos;
    uint32_t block_size, bitmap_size;
    std::vector<uint32_t> bat;        // start sector of each block, or UNUSED
    std::vector<uint8_t> bitmap_set;  // sector bitmap known to be all ones
};

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) << 32 | get32(p + 4); }
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static bool read_at(int fd, void *buf, size_t n, int64_t pos) { return PREAD(fd, buf, n, pos) == (int)n; }
static bool write_at(int fd, const void *buf, size_t n, int64_t pos) { return PWRITE(fd, buf, n, pos) == (int)n; }

static bool open_vhd(BlockFile *f, int64_t length) {
    uint8_t header[1024];
    const int64_t data = get64(f->footer + 16);
    if (get32(f->footer + 60) != 3) {
        printf("VHD: only dynamic files are supported\n");
        return false;
    }
    if (data < 512 || data + 1024 > length || !read_at(f->fd, header, sizeof header, data) ||
        memcmp(header, "cxsparse", 8)) return false;
    f->size = get64(f->footer + 48);
    f->bat_pos = get64(header + 16);
    f->block_size = get32(header + 32);
    const uint32_t entries = get32(header + 28);
    if (f->block_size < 4096 || f->block_size > 64 * 1024 * 1024 || (f->block_size & (f->block_size - 1)) ||
        entries > 16 * 1024 * 1024 || (int64_t)entries * f->block_size < f->size ||
        f->bat_pos + (int64_t)entries * 4 > length) return false;
    f->bitmap_size = (f->block_size / 512 / 8 + 511) & ~511u;
    f->bat.resize(entries);
    f->bitmap_set.resize(entries);
    if (!read_at(f->fd, f->bat.data(), entries * 4, f->bat_pos)) return false;

    // The footer sits behind the last block. Derive that from the table, not
    // from the file length, in case growing the file was once interrupted.
    f->footer_pos = std::max<int64_t>(data + 1024, (f->bat_pos + (int64_t)entries * 4 + 511) & ~511ll);
    for (auto &b : f->bat) {
        b = get32((const uint8_t *)&b);
        if (b == UNUSED) continue;
        const int64_t end = (int64_t)b * 512 + f->bitmap_size + f->block_size;
        if (end > length) {
            printf("VHD: block outside of the file\n");
            return false;
        }
        f->footer_pos = std::max(f->footer_pos, end);
    }
    return f->vhd = true;
}

BlockFile *bf_open(const char *path, const char *mode) {
    const bool readonly = !strchr(mode, '+');
    const int fd = OPEN(path, readonly);
    if (fd < 0) return NULL;
    BlockFile *f = new BlockFile();
    f->fd = fd;
    f->readonly = readonly;
    const int64_t length = LENGTH(fd);
    f->size = length;
    // A dynamic VHD starts with a copy of its footer.
    if (length >= 2048 && read_at(fd, f->footer, 512, 0) && !memcmp(f->footer, "conectix", 8) &&
        !open_vhd(f, length)) {
        printf("VHD: cannot use %s\n", path);
        bf_close(f);
        return NULL;
    }
    return f;
}

int bf_close(BlockFile *f) {
    CLOSE(f->fd);
    delete f;
    return 0;
}

int bf_seek(BlockFile *f, int64_t offset, int whence) {
    if (whence == SEEK_CUR) offset += f->pos;
    if (whence == SEEK_END) offset += f->size;
    if (offset < 0) return -1;
    f->pos = offset;
    return 0;
}

int64_t bf_tell(BlockFile *f) { return f->pos; }

// Appends an empty block. The table entry is written last, so an interrupted
// call leaves the old state.
static bool add_block(BlockFile *f, uint32_t index) {
    const int64_t pos = f->footer_pos;
    const uint32_t total = f->bitmap_size + f->block_size;
    const uint32_t chunk = 256 * 1024;
    uint8_t *buf = (uint8_t *)calloc(1, chunk);
    if (!buf) return false;
    bool ok = true;
    for (uint32_t done = 0; ok && done < total; done += chunk)
        ok = write_at(f->fd, buf, std::min(chunk, total - done), pos + done);
    if (ok) {
        memset(buf, 0xff, f->bitmap_size);
        ok = write_at(f->fd, buf, f->bitmap_size, pos);
    }
    free(buf);
    ok = ok && write_at(f->fd, f->footer, 512, pos + total) && SYNC(f->fd) >= 0;
    uint8_t entry[4];
    put32(entry, (uint32_t)(pos / 512));
    ok = ok && write_at(f->fd, entry, 4, f->bat_pos + (int64_t)index * 4);
    if (!ok) return false;
    f->bat[index] = (uint32_t)(pos / 512);
    f->bitmap_set[index] = 1;
    f->footer_pos = pos + total;
    return true;
}

// Files from other programs may have blocks with unmarked (empty) sectors.
static bool mark_block(BlockFile *f, uint32_t index) {
    if (f->bitmap_set[index]) return true;
    std::vector<uint8_t> ones(f->bitmap_size, 0xff);
    if (!write_at(f->fd, ones.data(), ones.size(), (int64_t)f->bat[index] * 512)) return false;
    f->bitmap_set[index] = 1;
    return true;
}

static size_t transfer(BlockFile *f, uint8_t *buf, size_t len, bool write) {
    if (f->pos >= f->size || (write && f->readonly)) return 0;
    len = (size_t)std::min<int64_t>(len, f->size - f->pos);
    size_t done = 0;
    while (done < len) {
        size_t n = len - done;
        int64_t pos = f->pos;
        if (f->vhd) {
            const uint32_t index = (uint32_t)(f->pos / f->block_size);
            const uint32_t offset = (uint32_t)(f->pos % f->block_size);
            n = std::min<size_t>(n, f->block_size - offset);
            if (f->bat[index] == UNUSED) {
                bool empty = true;
                for (size_t i = 0; write && empty && i < n; i++) empty = buf[done + i] == 0;
                if (!write) memset(buf + done, 0, n);
                if (empty) {  // reading nothing, or writing zeros over nothing
                    f->pos += n;
                    done += n;
                    continue;
                }
                if (!add_block(f, index)) break;
            }
            if (write && !mark_block(f, index)) break;
            pos = (int64_t)f->bat[index] * 512 + f->bitmap_size + offset;
        }
        if (!(write ? write_at(f->fd, buf + done, n, pos) : read_at(f->fd, buf + done, n, pos))) break;
        f->pos += n;
        done += n;
    }
    return done;
}

size_t bf_read(void *buf, size_t size, size_t count, BlockFile *f) {
    return size ? transfer(f, (uint8_t *)buf, size * count, false) / size : 0;
}

size_t bf_write(const void *buf, size_t size, size_t count, BlockFile *f) {
    return size ? transfer(f, (uint8_t *)buf, size * count, true) / size : 0;
}
