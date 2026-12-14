// The Amigas: presets, the user's own ones and the Kickstarts for them.
// Like library.h without Vita or emulator headers.
#pragma once
#include <string>
#include <vector>

struct Kickstart {
    std::string path, file;  // file: the name without folder
    int major = 0, minor = 0;
    std::string model;       // "A500", "A1200", "A4000" or "" if unknown
    std::string label() const;
};
// Reads the version from the ROMs themselves. The first folder wins.
std::vector<Kickstart> scan_kickstarts(const std::vector<std::string> &folders);

enum MachineField {
    M_CPU, M_FPU, M_SPEED, M_CHIPSET, M_CHIP, M_SLOW, M_FAST, M_Z3, M_RTG, M_NET, M_TV, M_FIELDS
};
enum { CPU_68000, CPU_68010, CPU_68020, CPU_68030, CPU_68040 };
enum { SPEED_ORIGINAL, SPEED_MAX, SPEED_JIT };
enum { CHIPSET_OCS, CHIPSET_ECS_AGNUS, CHIPSET_ECS, CHIPSET_AGA };

struct MachineFieldInfo {
    const char *key, *label, *help;
    const char *values[7];  // NULL ends the list
};
extern const MachineFieldInfo machine_field[M_FIELDS];
int machine_count(int field);

enum { MAX_HD = 2 };
struct Machine {
    std::string name;
    std::string kick;        // file name, "" chooses a fitting one
    std::string hd[MAX_HD];  // hard disk images, "" for none
    int value[M_FIELDS] = {};
    bool preset = false;
    bool load(const std::string &file);
    bool save(const std::string &file) const;
    std::string summary() const;
};

extern const char *const PRESET_A500, *const PRESET_A1200, *const PRESET_A4000, *const PRESET_TURBO;
// The presets, then the user's own ones from the folder.
std::vector<Machine> load_machines(const std::string &folder);
std::string machine_file(const std::string &folder, const std::string &name);
const Machine *find_machine(const std::vector<Machine> &list, const std::string &name);

// NULL if there is none that fits or the chosen one is missing. Hard disks with
// long file names (DOS6 and DOS7) only start with version 45 (3.1.4) or newer.
const Kickstart *choose_kickstart(const Machine &m, const std::vector<Kickstart> &kicks, int at_least = 0);
int needed_kickstart(const std::string &hard_disk);
// Kickstart 1.3 does not tell the CPU about newly loaded code. Real caches are
// too small for that to matter much, but the JIT would run the old code.
bool uses_jit(const Machine &m, const Kickstart *k);
// Configuration lines for the core, without drives.
std::vector<std::string> machine_options(const Machine &m, const Kickstart &k);
// What the core starts from before these lines.
const char *core_model(const Machine &m);

// A path in quotes for the configuration.
std::string quoted_path(const std::string &path);
std::string hardfile_option(const std::string &path, int unit, bool partition_table);
