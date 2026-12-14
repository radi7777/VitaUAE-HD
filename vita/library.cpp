#include "lang.h"
#include "library.h"
#include "whdload.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <map>
#include <regex>
#include <set>

static std::string lower(std::string s) {
    for (char &c : s) c = tolower((unsigned char)c);
    return s;
}

static std::string extension(const std::string &name) {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? "" : lower(name.substr(dot));
}

std::string base_name(const std::string &path) {
    const size_t p = path.find_last_of("/:");
    return p == std::string::npos ? path : path.substr(p + 1);
}

bool is_media(const std::string &name) {
    static const std::set<std::string> known = { ".adf", ".adz", ".dms", ".zip", ".hdf", ".vhd", ".lha", ".slave", ".uae", ".cue", ".iso" };
    for (const char *a : WHD_ARCHIVES)
        if (!strcasecmp(name.c_str(), a)) return false;  // no game
    return name[0] != '.' && known.count(extension(name));
}

static GameKind kind_of(const std::string &ext) {
    if (ext == ".uae") return KIND_CONFIG;
    if (ext == ".hdf" || ext == ".vhd") return KIND_HARD_DISK;
    if (ext == ".lha" || ext == ".slave") return KIND_WHDLOAD;
    if (ext == ".cue" || ext == ".iso") return KIND_CD;
    return KIND_FLOPPY;
}

Game machine_game(const std::string &name) {
    Game g;
    g.title = name;
    g.files.push_back("amiga:" + name);
    g.kind = KIND_MACHINE;
    return g;
}

std::vector<DirEntry> list_dir(const std::string &path) {
    std::vector<DirEntry> out;
    DIR *d = opendir(path.c_str());
    if (!d) return out;
    while (struct dirent *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
#ifdef __vita__
        const bool dir = SCE_S_ISDIR(e->d_stat.st_mode);
#else
        struct stat st;
        const bool dir = !stat((path + e->d_name).c_str(), &st) && S_ISDIR(st.st_mode);
#endif
        if (dir || is_media(e->d_name)) out.push_back({ e->d_name, dir });
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const DirEntry &a, const DirEntry &b) {
        if (a.dir != b.dir) return a.dir;
        return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

// --------------------------------------------------------------------- names

// Splits "Name (Disk 2 of 3)[cr X]" into the name without the disk and the
// number. False if the name has none.
static bool split_disk(const std::string &stem, std::string &rest, int &disk) {
    static const std::regex patterns[] = {
        std::regex("[ _-]*[(\\[]?(?:disk|disc|dsk)[ _-]*([0-9]{1,2}|[a-f])(?:[ _]*of[ _]*[0-9]+)?(?![a-z0-9])[)\\]]?", std::regex::icase),
        std::regex("[ _-]+[(\\[]?([0-9]{1,2})[ _]*of[ _]*[0-9]{1,2}(?![a-z0-9])[)\\]]?", std::regex::icase),
        std::regex("[a-z]([1-9])$", std::regex::icase),  // "Chaos Engine1"
    };
    std::smatch m;
    for (int i = 0; i < 3; i++) {
        if (!std::regex_search(stem, m, patterns[i])) continue;
        const std::string n = m[1];
        disk = isdigit((unsigned char)n[0]) ? atoi(n.c_str()) : tolower(n[0]) - 'a' + 1;
        rest = i == 2 ? stem.substr(0, stem.size() - 1) : m.prefix().str() + m.suffix().str();
        return true;
    }
    return false;
}

// folder: name to use if the file's own is too short, for sets of disks.
static void make_title(const std::string &stem, const std::string &folder, Game &g) {
    std::string s = stem;
    const size_t cut = s.find_first_of("([", 1);
    if (cut != std::string::npos) {
        g.info = s.substr(cut);
        s.resize(cut);
    }
    for (std::string *t : { &s, &g.info })
        for (char &c : *t)
            if (c == '_') c = ' ';
    while (!s.empty() && strchr(" -", s.back())) s.pop_back();
    if (s.size() < 4 && folder.size() > s.size()) {  // "bs_1_of_2" in "Bridge_Strike_adf"
        s = folder;
        for (char &c : s)
            if (c == '_') c = ' ';
        if (s.size() > 4 && lower(s.substr(s.size() - 4)) == " adf") s.resize(s.size() - 4);
    }
    if (islower((unsigned char)s[0])) s[0] = toupper(s[0]);
    g.title = s;
}

std::vector<Game> group_disks(const std::string &path, const std::vector<std::string> &names) {
    std::map<std::string, std::map<int, std::string>> sets;  // name without disk -> disk -> file
    std::set<std::string> broken;
    std::map<std::string, std::string> stems;
    for (const std::string &n : names) {
        const std::string ext = extension(n);
        std::string rest;
        int disk;
        if (kind_of(ext) != KIND_FLOPPY || !split_disk(n.substr(0, n.size() - ext.size()), rest, disk)) continue;
        const std::string key = lower(rest) + ext;
        if (!sets[key].insert({ disk, n }).second) broken.insert(key);
        stems[key] = rest;
    }
    std::string folder = path;
    while (!folder.empty() && folder.back() == '/') folder.pop_back();
    folder = base_name(folder);

    std::vector<Game> out;
    std::set<std::string> used;
    for (auto &s : sets) {
        // Only a complete row of disks from 1 on is one game.
        if (s.second.size() < 2 || broken.count(s.first) || s.second.begin()->first != 1 ||
            s.second.rbegin()->first != (int)s.second.size()) continue;
        Game g;
        for (auto &d : s.second) {
            g.files.push_back(path + d.second);
            used.insert(d.second);
        }
        make_title(stems[s.first], folder, g);
        out.push_back(g);
    }
    for (const std::string &n : names) {
        if (used.count(n)) continue;
        Game g;
        g.files.push_back(path + n);
        const std::string ext = extension(n);
        g.kind = kind_of(ext);
        WhdGame whd;
        if (ext == ".zip" && whd_find(archive_names(path + n), "", whd)) g.kind = KIND_WHDLOAD;
        make_title(n.substr(0, n.size() - ext.size()), "", g);
        out.push_back(g);
    }
    return out;
}

void scan_games(const std::string &path, int depth, std::vector<Game> &out) {
    std::vector<std::string> names;
    for (const DirEntry &e : list_dir(path)) {
        if (!e.dir) names.push_back(e.name);
        else if (depth > 0) scan_games(path + e.name + "/", depth - 1, out);
    }
    const std::vector<Game> found = group_disks(path, names);
    out.insert(out.end(), found.begin(), found.end());
}

void sort_games(std::vector<Game> &games) {
    std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) {
        const int c = strcasecmp(a.title.c_str(), b.title.c_str());
        return c ? c < 0 : a.id() < b.id();
    });
    games.erase(std::unique(games.begin(), games.end(), [](const Game &a, const Game &b) { return a.id() == b.id(); }), games.end());
}

// ------------------------------------------------------------------ settings

#define BUTTONS { "Nichts", "2. Feuerknopf", "Springen (hoch)", "Dauerfeuer", "Leertaste", "Return", "Esc", "F1" }

const SettingInfo setting_info[SETTINGS] = {
    { "floppy", "Disketten-Tempo", "Schneller laden. Manche Spiele mit Kopierschutz brauchen das Originaltempo.",
      { "Original", "2-fach", "4-fach", "8-fach" }, 0, true },
    { "df1", "Zweites Laufwerk", "Diskette 2 liegt dann schon in DF1:. Viele Spiele sparen sich so das Wechseln.",
      { "An", "Aus" }, 0, true },
    { "whdmenu", "WHDLoad-Menü", "Zeigt vor dem Start Infos und Optionen des Spiels, etwa Trainer. Die Maus ist der rechte Stick.",
      { "Überspringen", "Zeigen" }, 0, true },
    { "picture", "Bildgröße", "Breitbild füllt den ganzen Schirm, verzerrt aber. Pixelgenau ist am schärfsten.",
      { "Volle Höhe", "Breitbild", "Pixelgenau" }, PICTURE_HEIGHT, false },
    { "filter", "Pixel", NULL, { "Weich", "Scharf" }, 0, false },
    { "fps", "FPS-Anzeige", "Bilder pro Sekunde oben rechts. Voll ist 50, bei NTSC und Workbench mit Grafikkarte 60.", { "Aus", "An" }, 0, false },
    { "touch", "Maus per Touch", "Wischen bewegt, Tippen klickt. Zwei Finger halten die rechte Maustaste, etwa für Menüs.", { "An", "Aus" }, 0, false },
    { "circle", "Kreis-Taste", NULL, BUTTONS, BUTTON_FIRE2, false },
    { "triangle", "Dreieck-Taste", "Springen hilft bei Spielen, die mit Joystick nach oben springen.", BUTTONS, BUTTON_JUMP, false },
    { "square", "Quadrat-Taste", NULL, BUTTONS, BUTTON_AUTOFIRE, false },
    { "keyboard", "Amiga-Tastatur", "Beschriftung der Tasten. Auf dem Amiga muss dieselbe Tastatur eingestellt sein, Spiele erwarten meist die englische.",
      { "Wie die Menüs", "Deutsch", "Englisch" }, 0, false },
    { "language", "Sprache / Language", "Sprache der Menüs.", { "Wie die Vita", "Deutsch", "English" }, 0, false },
};

bool setting_fits(const Game &game, int setting) {
    switch (setting) {
    case SET_FLOPPY: return game.kind == KIND_FLOPPY || game.kind == KIND_HARD_DISK || game.kind == KIND_MACHINE;
    case SET_DF1: return game.kind == KIND_FLOPPY;
    case SET_LANGUAGE: return false;  // for all games only
    case SET_WHD: return game.kind == KIND_WHDLOAD;
    }
    return true;
}

int setting_count(int setting) {
    int n = 0;
    while (n < 9 && setting_info[setting].values[n]) n++;
    return n;
}

bool Profile::empty() const {
    for (int v : value)
        if (v >= 0) return false;
    return amiga.empty() && amiga_hd.empty() && share.empty();
}

void Profile::set(const std::string &l) {
    const size_t eq = l.find('=');
    if (eq == std::string::npos) return;
    const std::string key = l.substr(0, eq), text = l.substr(eq + 1);
    if (key == "amiga") amiga = text;
    if (key == "amiga_hd") amiga_hd = text;
    if (key == "share") share = text;
    for (int i = 0; i < SETTINGS; i++)
        if (key == setting_info[i].key && atoi(text.c_str()) < setting_count(i)) value[i] = std::max(-1, atoi(text.c_str()));
}

bool Profile::load(const std::string &file) {
    *this = Profile();
    const std::vector<std::string> lines = read_lines(file);
    for (const std::string &l : lines) set(l);
    return !lines.empty();
}

bool Profile::save(const std::string &file) const {
    if (empty()) {
        remove(file.c_str());
        return true;
    }
    std::vector<std::string> lines;
    if (!amiga.empty()) lines.push_back("amiga=" + amiga);
    if (!amiga_hd.empty()) lines.push_back("amiga_hd=" + amiga_hd);
    if (!share.empty()) lines.push_back("share=" + share);
    for (int i = 0; i < SETTINGS; i++)
        if (value[i] >= 0) lines.push_back(std::string(setting_info[i].key) + "=" + std::to_string(value[i]));
    return write_lines(file, lines);
}

int effective(const Profile &game, const Profile &standard, int setting) {
    if (game.value[setting] >= 0) return game.value[setting];
    if (standard.value[setting] >= 0) return standard.value[setting];
    return setting_info[setting].preset;
}

std::string profile_file(const std::string &dir, const Game &game) {
    // The folder goes into the name as a number: two games may share a name.
    const std::string name = base_name(game.id());
    uint32_t h = 2166136261u;
    for (unsigned char c : game.id()) h = (h ^ c) * 16777619u;
    std::string safe;
    for (char c : name.substr(0, 60)) safe += isalnum((unsigned char)c) || strchr(" .-_()", c) ? c : '_';
    char hex[12];
    snprintf(hex, sizeof hex, "-%08x", (unsigned)h);
    return dir + safe + hex;
}

std::string game_share(const Game &game, const Profile &own, const Profile &standard) {
    if (game.kind == KIND_WHDLOAD || game.kind == KIND_CD) return "";
    const std::string s = own.share.empty() && game.kind != KIND_FLOPPY ? standard.share : own.share;
    return s == "-" ? "" : s;
}

const Machine *game_machine(const Game &game, const Profile &own, const Profile &standard,
                            const std::vector<Machine> &machines, const std::vector<Kickstart> &kicks) {
    if (game.kind == KIND_CONFIG || game.kind == KIND_CD) return NULL;
    if (game.kind == KIND_MACHINE) return find_machine(machines, game.id().substr(6));
    if (const Machine *m = find_machine(machines, own.amiga)) return m;
    // The standard must not keep a game from running.
    if (const Machine *m = find_machine(machines, game.kind == KIND_FLOPPY ? standard.amiga : standard.amiga_hd))
        if (machine_problem(game, *m, choose_kickstart(*m, kicks)).empty()) return m;
    const std::string name = lower(base_name(game.id()));
    const bool aga = game.kind != KIND_FLOPPY || name.find("aga") != std::string::npos || name.find("a1200") != std::string::npos ||
                     name.find("amiga1200") != std::string::npos;
    return find_machine(machines, aga ? PRESET_A1200 : PRESET_A500);
}

std::string machine_problem(const Game &game, const Machine &m, const Kickstart *k) {
    if (!k && !m.kick.empty()) return tr("Das Kickstart ") + m.kick + tr(" fehlt. Lege es in den Ordner kickstarts oder wähle im Amiga ein anderes.");
    if (!k) {
        const bool aga = m.value[M_CHIPSET] == CHIPSET_AGA;
        return std::string(tr("Für den Amiga \"")) + tr(m.name) + tr("\" fehlt ein Kickstart. Lege ") +
               (aga ? tr("kick31.rom (A1200) oder kick32.rom") : "kick13.rom") + tr(" in den Ordner ux0:data/uae4arm/kickstarts/.");
    }
    if (game.kind == KIND_WHDLOAD && k->major < 37) return tr("WHDLoad braucht einen Amiga mit Kickstart 2.0 oder neuer.");
    return "";
}

std::vector<std::string> core_options(const Game &game, const Machine *m, const Kickstart *k, const int (&value)[SETTINGS],
                                      const std::string &share, const std::string &whd_dir, bool (*rdb)(const std::string &)) {
    std::vector<std::string> out;
    if (m && k) out = machine_options(*m, *k);
    if (game.kind == KIND_FLOPPY) {
        out.push_back("floppy0=" + game.files[0]);
        if (game.files.size() > 1 && value[SET_DF1] == 0) {
            out.push_back("nr_floppies=2");
            out.push_back("floppy1=" + game.files[1]);
        }
    }
    if (game.kind == KIND_WHDLOAD) {
        const std::string system = whd_dir + "/whdload-system";
        out.push_back("nr_floppies=0");
        out.push_back("filesystem2=rw,WHDLoad:WHDLoad:" + quoted_path(system) + ",0");
        out.push_back("filesystem2=rw,WHDSaves:WHDSaves:" + quoted_path(whd_dir + "/WHDSaves") + ",-128");
        out.push_back("filesystem2=rw,DH0:Game:" + quoted_path(whd_volume(game.id())) + ",-128");
        return out;
    }
    int unit = 0;
    if (game.kind == KIND_HARD_DISK) out.push_back(hardfile_option(game.id(), unit++, rdb(game.id())));
    if (m)
        for (const std::string &hd : m->hd)
            if (!hd.empty() && hd != game.id()) out.push_back(hardfile_option(hd, unit++, rdb(hd)));
    if (!share.empty()) out.push_back("filesystem2=rw,VITA:Vita:" + quoted_path(share) + ",-128");
    return out;
}

// --------------------------------------------------------------------- files

std::vector<std::string> read_lines(const std::string &file) {
    std::vector<std::string> out;
    FILE *f = fopen(file.c_str(), "r");
    if (!f) return out;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) out.push_back(line);
    }
    fclose(f);
    return out;
}

bool write_lines(const std::string &file, const std::vector<std::string> &lines) {
    FILE *f = fopen(file.c_str(), "w");
    if (!f) return false;
    for (const std::string &l : lines) fprintf(f, "%s\n", l.c_str());
    return fclose(f) == 0;
}
