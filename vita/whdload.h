// WHDLoad games: .lha or .zip archives, or folders with a .slave file.
// Like library.h without Vita or emulator headers.
#pragma once
#include <string>
#include <vector>

// What WHDLoad itself is installed from, see whd_install().
static const char *const WHD_ARCHIVES[] = { "WHDLoad_usr.lha", "skick346.lha" };

struct WhdGame {
    std::string drawer;  // inside the volume, "" for its root
    std::string slave;   // file name
    std::string icon;    // without ".info", "" if none fits
    bool data = false;   // has a "data" drawer next to the slave
};

// Names of all files with their paths, "/" between drawers.
std::vector<std::string> archive_names(const std::string &file);
// False if there is no slave. With wanted only that one is taken.
bool whd_find(const std::vector<std::string> &names, const std::string &wanted, WhdGame &out);
// What the Amiga gets as DH0:, the archive itself or the slave's folder.
std::string whd_volume(const std::string &file);
void whd_folders(const std::string &data_dir);
bool whd_installed(const std::string &data_dir);
// Takes what is needed out of WHDLoad_usr.lha and of skick346.lha (tables for
// moving Kickstarts, .RTB). Error text or "".
std::string whd_install(const std::string &archive, const std::string &data_dir);
// Writes scripts, preferences and Kickstarts below data_dir. Error text or "".
// rom_dir may hold WHDLoad.prefs and WHDLoad.key, roms are Kickstart files.
std::string whd_prepare(const std::string &file, bool menu, const std::string &data_dir, const std::string &rom_dir,
                        const std::vector<std::string> &roms);
// The script leaves this file when the game has ended.
std::string whd_end_mark(const std::string &data_dir);
