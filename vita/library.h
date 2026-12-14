// Game library and settings. No Vita or emulator headers here, so that
// tools/test_library.cpp can check it on any computer.
#pragma once
#include <string>
#include <vector>

#include "machine.h"

enum GameKind { KIND_FLOPPY, KIND_CD, KIND_WHDLOAD, KIND_HARD_DISK, KIND_CONFIG, KIND_MACHINE };

struct Game {
    std::string title;               // readable name
    std::string info;                // what was cut off: year, publisher, version
    std::vector<std::string> files;  // full paths, more than one for several disks
    GameKind kind = KIND_FLOPPY;
    const std::string &id() const { return files[0]; }
    bool is_config() const { return kind == KIND_CONFIG; }  // .uae: brings its own hardware settings
};

// An Amiga without a game. Its id is "amiga:" and the name.
Game machine_game(const std::string &name);

struct DirEntry {
    std::string name;
    bool dir;
};

bool is_media(const std::string &name);
std::string base_name(const std::string &path);
std::vector<DirEntry> list_dir(const std::string &path);             // path ends with '/'
std::vector<Game> group_disks(const std::string &path, const std::vector<std::string> &names);
void scan_games(const std::string &path, int depth, std::vector<Game> &out);
void sort_games(std::vector<Game> &games);

// ------------------------------------------------------------------ settings

enum Setting {
    SET_FLOPPY, SET_DF1, SET_WHD,  // need a restart
    SET_PICTURE, SET_FILTER, SET_FPS, SET_TOUCH, SET_CIRCLE, SET_TRIANGLE, SET_SQUARE, SET_KEYBOARD, SET_LANGUAGE,
    SETTINGS
};
enum { PICTURE_HEIGHT, PICTURE_FULL, PICTURE_EXACT };
enum { BUTTON_NONE, BUTTON_FIRE2, BUTTON_JUMP, BUTTON_AUTOFIRE, BUTTON_SPACE, BUTTON_RETURN, BUTTON_ESC, BUTTON_F1 };

// The texts are German, show them with tr() from lang.h.
struct SettingInfo {
    const char *key, *label, *help;
    const char *values[9];  // NULL ends the list
    int preset;
    bool hardware;          // only from the next start on
};
extern const SettingInfo setting_info[SETTINGS];
int setting_count(int setting);
// False if it has no effect on this game.
bool setting_fits(const Game &game, int setting);

// Settings of a game or the standard ones. Not set here: -1 or an empty text.
struct Profile {
    int value[SETTINGS];
    std::string amiga;     // name of a Machine
    std::string amiga_hd;  // only in the standard: for WHDLoad and hard disks
    std::string share;  // folder of the Vita for the Amiga, "-" for none
    Profile() { for (int &v : value) v = -1; }
    bool empty() const;
    void set(const std::string &line);  // "key=value"
    bool load(const std::string &file);
    bool save(const std::string &file) const;  // an empty one removes the file
};
int effective(const Profile &game, const Profile &standard, int setting);
std::string profile_file(const std::string &dir, const Game &game);

// The folder for drive VITA:, "" for none. Disk games get one only if their own
// profile says so, because the drive would change the Amiga they see.
std::string game_share(const Game &game, const Profile &own, const Profile &standard);

// The Amiga for a game: its own, the standard one or one that fits the game.
// NULL for .uae files and CDs.
const Machine *game_machine(const Game &game, const Profile &own, const Profile &standard,
                            const std::vector<Machine> &machines, const std::vector<Kickstart> &kicks);
// Why a game cannot run on this Amiga, "" if it can.
std::string machine_problem(const Game &game, const Machine &m, const Kickstart *k);

// Configuration lines for the core. rdb() tells whether an image has a
// partition table, whd_dir is the data folder for WHDLoad games.
std::vector<std::string> core_options(const Game &game, const Machine *m, const Kickstart *k, const int (&value)[SETTINGS],
                                      const std::string &share, const std::string &whd_dir, bool (*rdb)(const std::string &));

std::vector<std::string> read_lines(const std::string &file);
bool write_lines(const std::string &file, const std::vector<std::string> &lines);
