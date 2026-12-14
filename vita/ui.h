// Menus of the Vita frontend.
#pragma once
#include <vita2d.h>
#include "library.h"

#define KICKSTART_DIR VITA_DATA_DIR "/kickstarts"
#define OLD_KICKSTART_DIR "ux0:data/uae4all/kickstarts"

// Everything that is needed to start a game.
struct Setup {
    int value[SETTINGS];
    bool has_machine = false, has_kick = false;  // neither for .uae files and CDs
    Machine machine;
    Kickstart kick;
    std::string share;
};

void ui_init();
// Shows the library until a game is chosen.
Game ui_choose();
// What applies to a game now. more: lines as in a profile, which win.
Setup ui_setup(const Game &game, const std::vector<std::string> &more = {});
// Writes what WHDLoad games need. Text of the problem or "".
std::string ui_prepare(const Game &game, const Setup &setup);
void ui_remember(const Game &game);  // for "recently played"
// Finds the game a file belongs to, with its other disks.
Game ui_find(const std::string &file);
// Stores a small picture for the library.
void ui_save_picture(const Game &game, const vita2d_texture *t, unsigned left, unsigned top, unsigned width, unsigned height);

void ui_banner(const char *s);  // inside a scene, over the running game

enum PauseResult { PAUSE_RESUME, PAUSE_RESET, PAUSE_LEAVE };
// Menu over the stopped game. drive[] holds the index of the disk in DF0/DF1,
// -1 for none, and is changed by the user.
// The picture size can be changed there and is kept in the profile of the game,
// the frame rate display is kept for all games.
PauseResult ui_pause(const Game &game, int (&drive)[2], int &picture, int &fps, void (*background)());
// Inside a scene: the frame rate in the upper right corner.
void ui_fps(int fps);
