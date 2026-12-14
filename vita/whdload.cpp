#include "lang.h"
#include "whdload.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <algorithm>

#include "amiga/vitarun.inc"

static std::string lower(std::string s) {
    for (char &c : s) c = tolower((unsigned char)c);
    return s;
}

static bool ends_with(const std::string &name, const char *end) {
    const size_t n = strlen(end);
    return name.size() >= n && lower(name.substr(name.size() - n)) == end;
}

// ------------------------------------------------------------------ archives

static unsigned le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }

struct LhaFile {
    std::string name;
    char method;  // the 5 of -lh5-
    long at;
    uint32_t packed, size;
};

static void lha_files(FILE *f, std::vector<LhaFile> &out) {
    uint8_t h[4096];
    for (long pos = 0; out.size() < 20000;) {
        if (fseek(f, pos, SEEK_SET) || fread(h, 1, 24, f) < 22 || !h[0] || h[2] != '-' || h[6] != '-') return;
        const int level = h[20];
        const uint32_t packed = le32(h + 7);
        const size_t size = level == 2 ? le16(h) : h[0] + 2;
        if (level > 2 || size < 24 || size > sizeof h) return;
        if (fseek(f, pos, SEEK_SET) || fread(h, 1, size, f) != size) return;
        std::string name, dir;
        if (level < 2) {
            if (22 + h[21] > (int)size) return;
            name.assign((const char *)h + 22, h[21]);
            name = name.c_str();  // a comment may follow after a zero
        }
        // Extended headers: type, data, size of the next one.
        size_t next = level ? le16(h + size - 2) : 0, at = size;
        if (level == 2) {
            next = le16(h + 24);
            at = 26;
        }
        while (next >= 3) {
            uint8_t e[1024];
            if (level == 2) {
                if (at + next > size || next > sizeof e) return;
                memcpy(e, h + at, next);
            } else if (next > sizeof e || fseek(f, pos + at, SEEK_SET) || fread(e, 1, next, f) != next) return;
            const std::string text((const char *)e + 1, next - 3);
            if (e[0] == 1) name = text.c_str();
            if (e[0] == 2) dir = text;
            at += next;
            next = le16(e + next - 2);
        }
        name = dir + name;
        for (char &c : name)
            if (c == '\\' || (uint8_t)c == 0xff) c = '/';
        if (memcmp(h + 2, "-lhd-", 5)) {
            const uint32_t extra = level == 1 ? at - size : 0;
            if (extra > packed) return;
            out.push_back({ name, (char)h[5], pos + (long)size + (long)extra, packed - extra, le32(h + 11) });
        }
        pos += size + packed;  // level 1 counts its extended headers as packed
    }
}

// Methods 0 (stored) and 4 to 7: blocks of Huffman codes for bytes and for
// copies of earlier data.
namespace {
struct Huffman {
    uint16_t count[17], order[510];
    int only;  // a tree with a single code takes no bits
    bool build(const uint8_t *len, int n) {
        memset(count, 0, sizeof count);
        for (int i = 0; i < n; i++) count[len[i]]++;
        count[0] = 0;
        uint32_t room = 0;
        int at[17] = {};
        for (int l = 1; l <= 16; l++) {
            room += (uint32_t)count[l] << (16 - l);
            if (l < 16) at[l + 1] = at[l] + count[l];
        }
        for (int i = 0; i < n; i++)
            if (len[i]) order[at[len[i]]++] = i;
        only = -1;
        return room == 0x10000;
    }
};

struct Lh5 {
    const std::string &in;
    size_t at = 0;
    uint32_t bits = 0;
    int have = 0;
    bool bad = false;
    Huffman codes, distances;
    explicit Lh5(const std::string &data) : in(data) {}

    int get(int n) {
        while (have < n) {
            if (at >= in.size() + 4) bad = true;
            bits = bits << 8 | (at < in.size() ? (uint8_t)in[at] : 0);
            at++;
            have += 8;
        }
        have -= n;
        return bits >> have & ((1u << n) - 1);
    }
    int symbol(const Huffman &h) {
        if (h.only >= 0) return h.only;
        int code = 0, first = 0, index = 0;
        for (int l = 1; l <= 16; l++) {
            code |= get(1);
            if (code - first < h.count[l]) return h.order[index + code - first];
            index += h.count[l];
            first = (first + h.count[l]) << 1;
            code <<= 1;
        }
        bad = true;
        return 0;
    }
    void small_tree(Huffman &h, int width, int gap, int limit) {
        uint8_t len[32] = {};
        const int n = get(width);
        if (!n) {
            h.only = get(width);
            return;
        }
        for (int i = 0; i < n && i < limit && !bad;) {
            int l = get(3);
            if (l == 7)
                while (l < 16 && get(1)) l++;
            len[i++] = l;
            if (i == gap) i += get(2);
        }
        if (!h.build(len, limit)) bad = true;
    }
    bool unpack(std::string &out, uint32_t size, int method) {
        out.clear();
        while (out.size() < size && !bad) {
            int block = get(16);
            if (!block) block = 65536;
            Huffman lengths;
            small_tree(lengths, 5, 3, 19);
            uint8_t len[510] = {};
            const int n = get(9);
            codes.only = -1;
            if (!n) codes.only = get(9);
            else {
                for (int i = 0; i < n && i < 510 && !bad;) {
                    const int s = symbol(lengths);
                    if (s > 2) len[i++] = s - 2;
                    else i += s == 0 ? 1 : s == 1 ? 3 + get(4) : 20 + get(9);
                }
                if (!codes.build(len, 510)) bad = true;
            }
            small_tree(distances, method > 5 ? 5 : 4, -1, 17);
            while (block-- > 0 && out.size() < size && !bad) {
                const int c = symbol(codes);
                if (c < 256) {
                    out += (char)c;
                    continue;
                }
                const int d = symbol(distances);
                const size_t back = (d > 1 ? (1 << (d - 1)) + get(d - 1) : d) + 1;
                if (back > out.size()) return false;
                for (int i = 0; i < c - 253 && out.size() < size; i++) out += out[out.size() - back];
            }
        }
        return !bad;
    }
};
}

static bool lha_read(FILE *f, const LhaFile &file, std::string &out) {
    if (file.packed > 8 << 20 || file.size > 8 << 20) return false;
    std::string packed(file.packed, 0);
    if (fseek(f, file.at, SEEK_SET) || fread(&packed[0], 1, packed.size(), f) != packed.size()) return false;
    if (file.method == '0') {
        out = packed;
        return out.size() == file.size;
    }
    return file.method >= '4' && file.method <= '7' && Lh5(packed).unpack(out, file.size, file.method - '0');
}

static void zip_names(FILE *f, std::vector<std::string> &out) {
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    std::vector<uint8_t> b(std::min(size, 1024L));
    for (;;) {  // the directory's position is at the end, before a comment
        fseek(f, size - (long)b.size(), SEEK_SET);
        if (b.size() < 22 || fread(b.data(), 1, b.size(), f) != b.size()) return;
        long end = (long)b.size() - 22;
        while (end >= 0 && memcmp(&b[end], "PK\5\6", 4)) end--;
        if (end >= 0) {
            const uint32_t length = le32(&b[end + 12]), start = le32(&b[end + 16]);
            if (length > 4 << 20 || fseek(f, start, SEEK_SET)) return;
            b.resize(length);
            if (fread(b.data(), 1, length, f) != length) return;
            break;
        }
        if ((long)b.size() == size || b.size() > 65557) return;
        b.resize(std::min(size, 65558L));
    }
    for (size_t p = 0; p + 46 <= b.size() && !memcmp(&b[p], "PK\1\2", 4);) {
        const size_t n = le16(&b[p + 28]);
        if (p + 46 + n > b.size()) return;
        const std::string name((const char *)&b[p + 46], n);
        if (n && name.back() != '/') out.push_back(name);
        p += 46 + n + le16(&b[p + 30]) + le16(&b[p + 32]);
    }
}

std::vector<std::string> archive_names(const std::string &file) {
    std::vector<std::string> out;
    FILE *f = fopen(file.c_str(), "rb");
    if (!f) return out;
    if (ends_with(file, ".zip")) zip_names(f, out);
    else {
        std::vector<LhaFile> files;
        lha_files(f, files);
        for (const LhaFile &l : files) out.push_back(l.name);
    }
    fclose(f);
    return out;
}

// --------------------------------------------------------------------- slave

static std::string part(const std::string &path, bool folder) {
    const size_t p = path.rfind('/');
    if (p == std::string::npos) return folder ? "" : path;
    return folder ? path.substr(0, p) : path.substr(p + 1);
}

bool whd_find(const std::vector<std::string> &names, const std::string &wanted, WhdGame &out) {
    int best = -1;
    for (const std::string &n : names) {
        if (!ends_with(n, ".slave") || (!wanted.empty() && part(n, false) != wanted)) continue;
        WhdGame g;
        g.drawer = part(n, true);
        g.slave = part(n, false);
        const std::string stem = lower(g.slave.substr(0, g.slave.size() - 6)), drawer = lower(part(g.drawer, false));
        // The icon holds the game's options. It is usually called like the
        // slave or the drawer, otherwise take it if there is no choice.
        int score = 0, others = 0;
        std::string other;
        for (const std::string &i : names) {
            if (part(i, true) != g.drawer) {
                const std::string sub = lower(part(i, true)), want = lower(g.drawer.empty() ? "data" : g.drawer + "/data");
                if (sub == want || sub.compare(0, want.size() + 1, want + "/") == 0) g.data = true;
                continue;
            }
            if (!ends_with(i, ".info")) continue;
            const std::string icon = part(i, false).substr(0, part(i, false).size() - 5), l = lower(icon);
            const int s = l == stem ? 3 : l == drawer ? 2 : 0;
            if (s > score) {
                score = s;
                g.icon = icon;
            }
            // "ReadMe", "Manual.txt": icons of texts and drawers
            bool text = l.find("read") != std::string::npos || l.find("manual") != std::string::npos ||
                        l.find('.') != std::string::npos;
            if (!text && !s) {
                others++;
                other = icon;
            }
        }
        if (!score && others == 1) {
            score = 1;
            g.icon = other;
        }
        if (score > best || (score == best && g.slave.size() < out.slave.size())) {
            best = score;
            out = g;
        }
    }
    return best >= 0;
}

std::string whd_volume(const std::string &file) {
    return ends_with(file, ".slave") ? part(file, true) : file;
}

// --------------------------------------------------------------------- files

static bool read_file(const std::string &file, std::string &out) {
    FILE *f = fopen(file.c_str(), "rb");
    if (!f) return false;
    char b[16384];
    size_t n;
    out.clear();
    while ((n = fread(b, 1, sizeof b, f)) > 0) out.append(b, n);
    fclose(f);
    return true;
}

static bool write_file(const std::string &file, const std::string &data) {
    FILE *f = fopen(file.c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    return !fclose(f) && ok;
}

void whd_folders(const std::string &data_dir) {
    for (const char *d : { "/WHDSaves", "/whdload-system", "/whdload-system/C", "/whdload-system/S", "/whdload-system/L", "/whdload-system/Devs",
                           "/whdload-system/Devs/Kickstarts" })
        mkdir((data_dir + d).c_str(), 0777);
}

bool whd_installed(const std::string &data_dir) {
    struct stat st;
    return !stat((data_dir + "/whdload-system/C/WHDLoad").c_str(), &st) && st.st_size > 10000;
}

std::string whd_install(const std::string &archive, const std::string &data_dir) {
    FILE *f = fopen(archive.c_str(), "rb");
    if (!f) return tr("Das geladene Archiv fehlt.");
    whd_folders(data_dir);
    std::vector<LhaFile> files;
    lha_files(f, files);
    int done = 0;
    std::string error;
    for (const LhaFile &l : files) {
        const std::string name = part(l.name, false), drawer = lower(part(l.name, true));
        std::string to, data;
        if (drawer == "whdload/c" && (name == "WHDLoad" || name == "WHDLoad.VFS")) to = "/whdload-system/C/" + name;
        if (ends_with(name, ".rtb")) to = "/whdload-system/Devs/Kickstarts/" + name;
        if (to.empty()) continue;
        if (!lha_read(f, l, data)) error = tr("Das geladene Archiv ist beschädigt (") + name + ").";
        else if (!write_file(data_dir + to, data)) error = tr("Die Dateien konnten nicht geschrieben werden. Ist die Speicherkarte voll?");
        else done++;
    }
    fclose(f);
    return error.empty() && !done ? tr("Im geladenen Archiv fehlen die erwarteten Dateien.") : error;
}

std::string whd_end_mark(const std::string &data_dir) { return data_dir + "/WHDSaves/vita-end"; }

std::string whd_prepare(const std::string &file, bool menu, const std::string &data_dir, const std::string &rom_dir,
                        const std::vector<std::string> &roms) {
    std::vector<std::string> names;
    std::string wanted;
    if (ends_with(file, ".slave")) {
        wanted = part(file, false);
        const std::string folder = part(file, true);
        if (DIR *d = opendir((folder + "/").c_str())) {
            while (struct dirent *e = readdir(d)) {
                names.push_back(e->d_name);
                if (lower(e->d_name) == "data") names.push_back("data/.");
            }
            closedir(d);
        }
    } else names = archive_names(file);
    WhdGame g;
    if (!whd_find(names, wanted, g)) return tr("In dieser Datei steckt kein WHDLoad-Spiel (.slave).");
    printf("whdload: drawer '%s', slave '%s', icon '%s'\n", g.drawer.c_str(), g.slave.c_str(), g.icon.c_str());

    const std::string whd = data_dir + "/whdload-system";
    whd_folders(data_dir);
    remove(whd_end_mark(data_dir).c_str());

    // Many slaves start the game on an original Kickstart.
    static const struct { const char *name; uint32_t crc; } kicks[] = {
        { "kick33180.A500", 0xa6ce1636 }, { "kick34005.A500", 0xc4f0f55f }, { "kick40063.A600", 0xfc24ae0d },
        { "kick40068.A1200", 0x1483a091 }, { "kick40068.A4000", 0xd6bae334 },
    };
    for (const std::string &path : roms) {
        std::string rom;
        if (!read_file(path, rom)) continue;
        const uint32_t crc = crc32(0, (const Bytef *)rom.data(), rom.size());
        for (const auto &k : kicks) {
            const std::string to = whd + "/Devs/Kickstarts/" + k.name;
            struct stat st;
            if (crc == k.crc && (stat(to.c_str(), &st) || (size_t)st.st_size != rom.size())) write_file(to, rom);
        }
    }

    // Own preferences or a key can lie next to the Kickstarts.
    std::string prefs, key;
    if (!read_file(rom_dir + "/WHDLoad.prefs", prefs))
        prefs = "ButtonWait\nCoreDumpPath=T:\nNoNetwork\nNoWriteCache\nSavePath=WHDSaves:\nReadDelay=0\nWriteDelay=50\n";
    prefs += menu ? "\nConfigDelay=-1\nSplashDelay=-1\n" : "\nConfigDelay=0\nSplashDelay=0\n";
    if (read_file(rom_dir + "/WHDLoad.key", key)) {
        write_file(whd + "/L/WHDLoad.key", key);
    }
    if (!write_file(whd + "/S/WHDLoad.prefs", prefs) || !write_file(whd + "/S/Startup-Sequence", "FailAt 420\nC:VitaRun\n") ||
        !write_file(whd + "/S/VitaRun.txt", "DH0:" + g.drawer + "\n" + g.slave + "\n" + g.icon + "\n" + (g.data ? "data" : "") + "\n") ||
        !write_file(whd + "/C/VitaRun", std::string((const char *)vitarun, sizeof vitarun)))
        return tr("Die Startdateien konnten nicht geschrieben werden. Ist die Speicherkarte voll?");
    return "";
}
