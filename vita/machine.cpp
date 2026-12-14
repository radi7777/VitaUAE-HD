#include "lang.h"
#include "machine.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include <algorithm>

#include "library.h"

static std::string lower(std::string s) {
    for (char &c : s) c = tolower((unsigned char)c);
    return s;
}

// ---------------------------------------------------------------- Kickstarts

static const char *version_name(int major, int minor) {
    switch (major) {
    case 33: return "1.2";
    case 34: return "1.3";
    case 36: case 37: return minor == 175 ? "2.04" : "2.05";
    case 39: return "3.0";
    case 40: return "3.1";
    case 45: case 46: return "3.1.4";
    case 47: return "3.2";
    }
    return "?";
}

std::string Kickstart::label() const {
    return file + "  (" + version_name(major, minor) + (model.empty() ? "" : ", " + model) + ")";
}

static bool read_kickstart(const std::string &path, Kickstart &k) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> b(512 * 1024 + 1);
    const size_t n = fread(b.data(), 1, b.size(), f);
    fclose(f);
    // 256 KB ROMs start with 1111, 512 KB ones with 1114, then comes a jump.
    if ((n != 256 * 1024 && n != 512 * 1024) || b[0] != 0x11 || b[2] != 0x4e || b[3] != 0xf9) return false;
    k.path = path;
    k.file = base_name(path);
    k.major = b[12] << 8 | b[13];
    k.minor = b[14] << 8 | b[15];
    static const struct { uint32_t crc; const char *model; } known[] = {
        { 0xc3bdb240, "A500" }, { 0xfc24ae0d, "A500" },                          // 2.04, 3.1
        { 0x6c9b07d2, "A1200" }, { 0x1483a091, "A1200" }, { 0xbd1ff75e, "A1200" },  // 3.0, 3.1, 3.2
        { 0x9e6ac152, "A4000" }, { 0xd6bae334, "A4000" },                        // 3.0, 3.1
    };
    const uint32_t crc = crc32(0, b.data(), n);
    for (const auto &r : known)
        if (r.crc == crc) k.model = r.model;
    const std::string name = lower(k.file);
    if (k.model.empty())
        for (const char *m : { "A4000", "A1200", "A500", "A600", "A2000" })
            if (name.find(lower(m)) != std::string::npos) {
                k.model = !strcmp(m, "A600") || !strcmp(m, "A2000") ? "A500" : m;
                break;
            }
    if (k.model.empty() && k.major < 37) k.model = "A500";
    return true;
}

std::vector<Kickstart> scan_kickstarts(const std::vector<std::string> &folders) {
    std::vector<Kickstart> out;
    for (const std::string &folder : folders) {
        std::vector<std::string> names;
        if (DIR *d = opendir(folder.c_str())) {
            while (struct dirent *e = readdir(d))
                if (e->d_name[0] != '.') names.push_back(e->d_name);
            closedir(d);
        }
        std::sort(names.begin(), names.end(), [](const std::string &a, const std::string &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
        for (const std::string &n : names) {
            const std::string l = lower(n);
            if (l.size() > 4 && l.find('.') != std::string::npos && l.substr(l.size() - 4) != ".rom" && l.substr(l.size() - 4) != ".bin" &&
                l.compare(0, 4, "kick")) continue;
            Kickstart k;
            bool twice = false;
            for (const Kickstart &o : out) twice |= !strcasecmp(o.file.c_str(), n.c_str());
            if (!twice && read_kickstart(folder + n, k)) out.push_back(k);
        }
    }
    return out;
}

// Better ones first for this kind of Amiga.
static int rank(const Machine &m, const Kickstart &k) {
    const bool aga = m.value[M_CHIPSET] == CHIPSET_AGA;
    static const int old_order[] = { 34, 33, 37, 40, 39, 47, 46, 45 }, new_order[] = { 40, 47, 46, 45, 39 };
    const int *order = aga ? new_order : old_order, n = aga ? 5 : 8;
    const int at = std::find(order, order + n, k.major) - order;
    if (at == n) return -1;
    if (!aga && k.major >= 39 && k.model != "A500") return -1;
    if (aga && k.model == "A500") return -1;
    const char *want = !aga ? "A500" : m.value[M_CPU] == CPU_68040 ? "A4000" : "A1200";
    return 100 - at * 2 - (k.model == want ? 0 : k.model.empty() ? 20 : 40);
}

const Kickstart *choose_kickstart(const Machine &m, const std::vector<Kickstart> &kicks, int at_least) {
    const Kickstart *best = NULL;
    for (const Kickstart &k : kicks) {
        if (!m.kick.empty()) {
            if (!strcasecmp(k.file.c_str(), m.kick.c_str())) return &k;
        } else if (k.major >= at_least && rank(m, k) >= 0 && (!best || rank(m, k) > rank(m, *best))) best = &k;
    }
    return best || !at_least ? best : choose_kickstart(m, kicks);
}

int needed_kickstart(const std::string &hard_disk) {
    char b[4] = { 0 };
    if (FILE *f = hard_disk.empty() ? NULL : fopen(hard_disk.c_str(), "rb")) {
        if (fread(b, 1, 4, f) != 4) b[0] = 0;
        fclose(f);
    }
    return !memcmp(b, "DOS", 3) && (b[3] == 6 || b[3] == 7) ? 45 : 0;
}

// ------------------------------------------------------------------ machines

const MachineFieldInfo machine_field[M_FIELDS] = {
    { "cpu", "Prozessor", "Der A500 hat einen 68000, der A1200 einen 68020, der A4000 einen 68040.",
      { "68000", "68010", "68020", "68030", "68040" } },
    { "fpu", "Rechenwerk (FPU)", "Für 3D- und Rechenprogramme. Braucht mindestens einen 68020.", { "Keins", "An" } },
    { "speed", "Tempo", "JIT ist am schnellsten, braucht aber einen 68020 und Kickstart 2.0 oder neuer.",
      { "Original", "Maximal", "Maximal mit JIT" } },
    { "chipset", "Chipsatz", "OCS: früher A500. ECS: A500+ und A600. AGA: A1200 und A4000.", { "OCS", "ECS Agnus (ab 1990)", "ECS", "AGA" } },
    { "chip", "Chip-RAM", "Mehr als 2 MB geht nur ohne Fast-RAM bis 8 MB.", { "512 KB", "1 MB", "2 MB", "4 MB", "8 MB" } },
    { "slow", "Slow-RAM", "Die Speichererweiterung im A500. Viele Spiele wollen 512 KB davon.", { "Keins", "512 KB", "1 MB", "1,5 MB" } },
    { "fast", "Fast-RAM (Zorro II)", "Geht mit jedem Prozessor.", { "Keins", "1 MB", "2 MB", "4 MB", "8 MB" } },
    { "z3", "Fast-RAM (Zorro III)", "Braucht mindestens einen 68020.", { "Keins", "16 MB", "32 MB", "64 MB" } },
    { "rtg", "Grafikkarte", "Für Workbench mit Picasso96 (uaegfx). Braucht mindestens einen 68020.", { "Keine", "4 MB", "8 MB", "16 MB" } },
    { "net", "Netzwerk", "Internet für den Amiga über bsdsocket.library.", { "Aus", "An" } },
    { "tv", "Fernsehnorm", "NTSC nur für amerikanische Spiele, die sonst zu langsam laufen.", { "PAL (50 Hz)", "NTSC (60 Hz)" } },
};

int machine_count(int field) {
    int n = 0;
    while (n < 7 && machine_field[field].values[n]) n++;
    return n;
}

const char *const PRESET_A500 = "A500, 1 MB", *const PRESET_A1200 = "A1200, 2 MB + 8 MB Fast",
                  *const PRESET_A4000 = "A4000, 2 MB + 16 MB Fast", *const PRESET_TURBO = "A1200 Turbo, 68030 mit JIT";

static const struct { const char *const *name; const char *fixed; int value[M_FIELDS]; } presets[] = {
    //                                  CPU        FPU speed           chipset        chip slow fast z3 rtg net tv
    { &PRESET_A500, NULL,             { CPU_68000, 0, SPEED_ORIGINAL, CHIPSET_OCS,       0, 1, 0, 0, 0, 0, 0 } },
    { NULL, "A500, 1 MB + 4 MB Fast", { CPU_68000, 0, SPEED_ORIGINAL, CHIPSET_ECS_AGNUS, 0, 1, 3, 0, 0, 0, 0 } },
    { &PRESET_A1200, NULL,            { CPU_68020, 0, SPEED_ORIGINAL, CHIPSET_AGA,       2, 0, 4, 0, 0, 0, 0 } },
    { &PRESET_TURBO, NULL,            { CPU_68030, 1, SPEED_JIT,      CHIPSET_AGA,       2, 0, 4, 3, 0, 1, 0 } },
    { &PRESET_A4000, NULL,            { CPU_68040, 1, SPEED_JIT,      CHIPSET_AGA,       2, 0, 0, 1, 0, 1, 0 } },
};

bool Machine::load(const std::string &file) {
    const std::vector<std::string> lines = read_lines(file);
    for (const std::string &l : lines) {
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = l.substr(0, eq), text = l.substr(eq + 1);
        if (key == "name") name = text;
        if (key == "kick") kick = text;
        for (int i = 0; i < MAX_HD; i++)
            if (key == "hd" + std::to_string(i)) hd[i] = text;
        for (int i = 0; i < M_FIELDS; i++)
            if (key == machine_field[i].key) value[i] = std::max(0, std::min(atoi(text.c_str()), machine_count(i) - 1));
    }
    return !name.empty();
}

bool Machine::save(const std::string &file) const {
    std::vector<std::string> lines = { "name=" + name, "kick=" + kick };
    for (int i = 0; i < MAX_HD; i++) lines.push_back("hd" + std::to_string(i) + "=" + hd[i]);
    for (int i = 0; i < M_FIELDS; i++) lines.push_back(std::string(machine_field[i].key) + "=" + std::to_string(value[i]));
    return write_lines(file, lines);
}

std::string Machine::summary() const {
    static const char *const chipsets[] = { "OCS", "ECS Agnus", "ECS", "AGA" };
    std::string s = std::string(machine_field[M_CPU].values[value[M_CPU]]) + (value[M_SPEED] == SPEED_JIT ? tr(" mit JIT") : "") + ", " +
                    chipsets[value[M_CHIPSET]] + ", " + machine_field[M_CHIP].values[value[M_CHIP]] + " Chip";
    for (int f : { M_SLOW, M_FAST, M_Z3 })
        if (value[f]) s += std::string(" + ") + tr(machine_field[f].values[value[f]]) + (f == M_SLOW ? " Slow" : " Fast");
    if (value[M_RTG]) s += tr(", Grafikkarte");
    return s;
}

std::string machine_file(const std::string &folder, const std::string &name) {
    std::string safe;
    for (unsigned char c : name.substr(0, 60)) safe += isalnum(c) || strchr(" -_", c) ? (char)c : '_';
    char hex[12];
    snprintf(hex, sizeof hex, "-%08x", (unsigned)crc32(0, (const Bytef *)name.data(), name.size()));
    return folder + safe + hex + ".txt";
}

std::vector<Machine> load_machines(const std::string &folder) {
    std::vector<Machine> out, own;
    for (const auto &p : presets) {
        Machine m;
        m.name = p.name ? *p.name : p.fixed;
        m.preset = true;
        std::copy(p.value, p.value + M_FIELDS, m.value);
        out.push_back(m);
    }
    if (DIR *d = opendir(folder.c_str())) {
        while (struct dirent *e = readdir(d)) {
            const std::string n = e->d_name;
            Machine m;
            if (n[0] != '.' && n.size() > 4 && n.substr(n.size() - 4) == ".txt" && m.load(folder + n)) own.push_back(m);
        }
        closedir(d);
    }
    std::sort(own.begin(), own.end(), [](const Machine &a, const Machine &b) { return strcasecmp(a.name.c_str(), b.name.c_str()) < 0; });
    out.insert(out.end(), own.begin(), own.end());
    return out;
}

const Machine *find_machine(const std::vector<Machine> &list, const std::string &name) {
    for (const Machine &m : list)
        if (m.name == name) return &m;
    return NULL;
}

// -------------------------------------------------------------------- options

bool uses_jit(const Machine &m, const Kickstart *k) {
    return m.value[M_SPEED] == SPEED_JIT && m.value[M_CPU] >= CPU_68020 && k && k->major >= 36;
}

const char *core_model(const Machine &m) { return m.value[M_CHIPSET] == CHIPSET_AGA ? "A1200" : "A500"; }

std::vector<std::string> machine_options(const Machine &m, const Kickstart &k) {
    std::vector<std::string> out;
    const auto add = [&](const std::string &key, const std::string &value) { out.push_back(key + "=" + value); };
    const auto num = [&](const std::string &key, int value) { add(key, std::to_string(value)); };
    const int *v = m.value;
    const bool wide = v[M_CPU] >= CPU_68030 || (v[M_CPU] == CPU_68020 && (v[M_Z3] || v[M_RTG]));  // 32-bit addresses

    add("kickstart_rom_file", k.path);
    num("cpu_model", 68000 + v[M_CPU] * 10);
    num("fpu_model", v[M_FPU] && v[M_CPU] >= CPU_68020 ? (v[M_CPU] == CPU_68040 ? 68040 : 68882) : 0);
    add("cpu_24bit_addressing", wide ? "false" : "true");
    add("cpu_compatible", "false");
    if (v[M_SPEED]) add("cpu_speed", "max");
    else {
        add("cpu_speed", "real");
        num("finegrain_cpu_speed", v[M_CPU] < CPU_68020 ? 0 : v[M_CPU] == CPU_68020 ? 1024 : 128);  // 7, 14, 25 MHz
    }
    num("cachesize", uses_jit(m, &k) ? 8192 : 0);

    static const char *const chipsets[] = { "ocs", "ecs_agnus", "ecs", "aga" };
    add("chipset", chipsets[v[M_CHIPSET]]);
    add("chipset_compatible", v[M_CHIPSET] == CHIPSET_AGA ? (k.model == "A4000" ? "A4000" : "A1200") : v[M_CHIPSET] == CHIPSET_ECS ? "A500+" : "A500");
    static const int chip[] = { 1, 2, 4, 8, 16 }, slow[] = { 0, 2, 4, 6 }, fast[] = { 0, 1, 2, 4, 8 }, z3[] = { 0, 16, 32, 64 }, rtg[] = { 0, 4, 8, 16 };
    num("chipmem_size", chip[v[M_CHIP]]);                    // in 512 KB
    num("bogomem_size", slow[v[M_SLOW]]);                    // in 256 KB
    num("fastmem_size", chip[v[M_CHIP]] > 4 ? 0 : fast[v[M_FAST]]);  // both want the same addresses
    num("z3mem_size", wide ? z3[v[M_Z3]] : 0);
    num("gfxcard_size", wide ? rtg[v[M_RTG]] : 0);
    if (wide && v[M_RTG]) add("gfxcard_type", "ZorroIII");
    add("bsdsocket_emu", v[M_NET] ? "true" : "false");
    add("ntsc", v[M_TV] ? "true" : "false");
    return out;
}

std::string quoted_path(const std::string &path) {
    std::string out = "\"";
    for (char c : path) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    return out + "\"";
}

std::string hardfile_option(const std::string &path, int unit, bool partition_table) {
    const std::string n = std::to_string(unit);
    return "hardfile2=rw,DH" + n + ":" + quoted_path(path) + (partition_table ? ",0,0,0,512,0,,uae" : ",32,1,2,512,0,,uae") + n;
}
