#include "ui.h"

#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/ime_dialog.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/system_param.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "download.h"
#include "lang.h"
#include "vita_port.h"
#include "whdload.h"

static const char *const FOLDERS = VITA_DATA_DIR "/conf/folders.txt";
static const char *const RECENT = VITA_DATA_DIR "/conf/recent.txt";
static const char *const STANDARD = VITA_DATA_DIR "/conf/standard.txt";
static const char *const PROFILES = VITA_DATA_DIR "/conf/";
static const char *const AMIGAS = VITA_DATA_DIR "/conf/amigas/";
static const char *const SHARED = VITA_DATA_DIR "/shared/";
static const char *const THUMBS = VITA_DATA_DIR "/thumbs/";
enum { THUMB_W = 320, THUMB_H = 240, MAX_RECENT = 20 };

static const unsigned WHITE = RGBA8(235, 238, 245, 255), GREY = RGBA8(150, 160, 178, 255), BLUE = RGBA8(120, 190, 255, 255),
                      GOLD = RGBA8(255, 205, 110, 255), RED = RGBA8(255, 130, 110, 255), MARK = RGBA8(38, 72, 128, 255), PANEL = RGBA8(24, 30, 42, 255),
                      GROUND = RGBA8(13, 17, 25, 255);

static vita2d_pgf *font;
static Profile standard;
static std::vector<Game> games;
static std::vector<Machine> machines;
static std::vector<Kickstart> kicks;
static vita2d_texture *thumb_own, *thumb_old;
static std::string panel_id;  // the game whose profile the library shows

// ------------------------------------------------------------------- drawing

// The font is a bitmap, so it is only sharp in its own size.
static int text_width(const std::string &s) { return vita2d_pgf_text_width(font, 1.0f, s.c_str()); }

static std::string fit(const std::string &s, int width) {
    if (text_width(s) <= width) return s;
    std::string t = s;
    do {
        while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back();  // rest of a UTF-8 character
        if (!t.empty()) t.pop_back();
    } while (!t.empty() && text_width(t + "...") > width);
    return t + "...";
}

static void text(int x, int y, unsigned color, const std::string &s, int width = 960) {
    vita2d_pgf_draw_text(font, x, y, color, 1.0f, fit(s, width).c_str());
}

// Breaks at spaces, returns the y after the last line.
static int text_block(int x, int y, unsigned color, const std::string &s, int width, int lines) {
    size_t at = 0;
    while (at < s.size() && lines-- > 0) {
        size_t end = at, next = at;
        while (next < s.size()) {
            next = s.find(' ', next + 1);
            if (next == std::string::npos) next = s.size();
            if (text_width(s.substr(at, next - at)) > width && end > at) break;
            end = next;
        }
        text(x, y, color, lines ? s.substr(at, end - at) : s.substr(at), width);
        y += 24;
        at = end + 1;
    }
    return y;
}

void ui_banner(const char *s) {
    vita2d_draw_rectangle(250, 240, 460, 64, RGBA8(16, 21, 31, 235));
    text(250 + (460 - text_width(s)) / 2, 280, WHITE, s);
}

void ui_fps(int fps) {
    const std::string s = std::to_string(fps);
    const int w = text_width(s);
    vita2d_draw_rectangle(960 - w - 16, 0, w + 16, 26, RGBA8(0, 0, 0, 150));
    text(960 - w - 8, 20, GOLD, s);
}

// The setting, or the language of the Vita.
static void apply_language() {
    static int vita = -1;
    if (vita < 0) {
        SceAppUtilInitParam init = {};
        SceAppUtilBootParam boot = {};
        sceAppUtilInit(&init, &boot);
        if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &vita) < 0 || vita < 0) vita = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
    }
    const int wanted = effective(Profile(), standard, SET_LANGUAGE);
    set_english(wanted ? wanted == 2 : vita != SCE_SYSTEM_PARAM_LANG_GERMAN);
}

static void frame_start() {
    vita2d_start_drawing();
    vita2d_clear_screen();
}

static void frame_end() {
    vita2d_end_drawing();
    vita2d_swap_buffers();
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
}

static void footer(const std::string &s) {
    vita2d_draw_rectangle(0, 512, 960, 32, PANEL);
    text(20, 534, GREY, s, 920);
}

// -------------------------------------------------------------------- input

static unsigned held = ~0u;
static int repeat;

static unsigned buttons() {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    unsigned b = pad.buttons;
    if (pad.ly < 64) b |= SCE_CTRL_UP;
    if (pad.ly > 192) b |= SCE_CTRL_DOWN;
    if (pad.lx < 64) b |= SCE_CTRL_LEFT;
    if (pad.lx > 192) b |= SCE_CTRL_RIGHT;
    const unsigned cursor = SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT;
    unsigned hit = b & ~held;
    repeat = b == held && b ? repeat + 1 : 0;
    if (repeat > 20 && repeat % 4 == 0) hit = b & cursor;
    held = b;
    return hit;
}

struct List {
    int sel = 0, top = 0, rows;
    explicit List(int r) : rows(r) {}
    void move(unsigned hit, int n, bool pages) {
        // At the ends a single step wraps around, held buttons stop.
        if (hit & SCE_CTRL_UP) sel = sel > 0 ? sel - 1 : repeat ? 0 : n - 1;
        if (hit & SCE_CTRL_DOWN) sel = sel < n - 1 ? sel + 1 : repeat ? n - 1 : 0;
        if (pages && hit & SCE_CTRL_LEFT) sel -= rows;
        if (pages && hit & SCE_CTRL_RIGHT) sel += rows;
        sel = std::max(0, std::min(sel, n - 1));
        top = std::max(sel - rows + 1, std::min(top, sel));
        top = std::max(0, std::min(top, n - rows));
    }
};

// Shows a text. With no the user has a choice, false then means "○".
static bool ask(const std::string &title, const std::string &body, const char *yes, const char *no) {
    held = ~0u;
    for (;;) {
        const unsigned hit = buttons();
        if (hit & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE)) {
            held = ~0u;
            return hit & SCE_CTRL_CROSS;
        }
        frame_start();
        vita2d_draw_rectangle(130, 150, 700, 240, PANEL);
        text(160, 195, GOLD, title, 640);
        text_block(160, 235, WHITE, body, 640, 6);
        footer(std::string("× ") + yes + (no ? std::string("     ○ ") + no : ""));
        frame_end();
    }
}

static void message(const std::string &title, const std::string &body) { ask(title, body, tr("Weiter"), NULL); }

static std::string ask_text(const std::string &title, const std::string &initial) {
    static uint16_t title16[SCE_IME_DIALOG_MAX_TITLE_LENGTH], text16[64], result16[64];
    const auto to16 = [](uint16_t *out, size_t size, const std::string &in) {
        size_t n = 0;
        for (size_t i = 0; i < in.size() && n + 1 < size; i++) {  // two bytes are enough for German
            const uint8_t c = in[i];
            out[n++] = c >= 0xC0 && c < 0xE0 && i + 1 < in.size() ? (c & 31) << 6 | (in[++i] & 63) : c;
        }
        out[n] = 0;
    };
    to16(title16, SCE_IME_DIALOG_MAX_TITLE_LENGTH, title);
    to16(text16, 64, initial);
    memset(result16, 0, sizeof result16);
    SceImeDialogParam p;
    sceImeDialogParamInit(&p);
    p.type = SCE_IME_TYPE_DEFAULT;
    p.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    p.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
    p.title = title16;
    p.maxTextLength = 40;
    p.initialText = text16;
    p.inputTextBuffer = result16;
    const int r = sceImeDialogInit(&p);
    if (r < 0) {
        printf("ime: 0x%08X\n", r);
        return "";
    }
    while (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        vita2d_start_drawing();
        vita2d_clear_screen();
        vita2d_end_drawing();
        vita2d_common_dialog_update();
        vita2d_swap_buffers();
    }
    SceImeDialogResult result;
    memset(&result, 0, sizeof result);
    sceImeDialogGetResult(&result);
    sceImeDialogTerm();
    held = ~0u;
    std::string out;
    if (result.button != SCE_IME_DIALOG_BUTTON_ENTER) return out;
    for (const uint16_t *c = result16; *c; c++) {
        if (*c < 0x80) out += (char)*c;
        else if (*c < 0x800) (out += (char)(0xC0 | *c >> 6)) += (char)(0x80 | (*c & 63));
        else ((out += (char)(0xE0 | *c >> 12)) += (char)(0x80 | (*c >> 6 & 63))) += (char)(0x80 | (*c & 63));
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// --------------------------------------------------------------------- games

static bool exists(const std::string &path) {
    SceIoStat st;
    return sceIoGetstat(path.c_str(), &st) >= 0;
}

static void load_amigas() {
    kicks = scan_kickstarts({ KICKSTART_DIR "/", OLD_KICKSTART_DIR "/", VITA_DATA_DIR "/hd/" });
    machines = load_machines(AMIGAS);
    panel_id.clear();
}

static void load_library() {
    games.clear();
    for (const char *f : { "/adf/", "/whdload/", "/hdf/", "/games/" }) scan_games(std::string(VITA_DATA_DIR) + f, 3, games);
    scan_games(VITA_DATA_DIR "/", 0, games);
    scan_games(VITA_DATA_DIR "/hd/", 0, games);
    scan_games("ux0:data/uae4all/roms/", 3, games);
    scan_games("ux0:data/uae4all/hd/", 0, games);
    for (const std::string &f : read_lines(FOLDERS)) scan_games(f, 3, games);
    sort_games(games);
}

Game ui_find(const std::string &file) {
    if (file.compare(0, 6, "amiga:") == 0) return machine_game(file.substr(6));
    const std::string name = base_name(file), folder = file.substr(0, file.size() - name.size());
    std::vector<Game> near;
    scan_games(folder, 0, near);  // the other disks lie next to it
    for (const std::vector<Game> *list : { &games, &near })
        for (const Game &g : *list)
            if (std::find(g.files.begin(), g.files.end(), file) != g.files.end()) return g;
    return group_disks(folder, { name })[0];
}

static std::vector<Game> recent_games() {
    std::vector<Game> out;
    for (const std::string &f : read_lines(RECENT))
        if (f.compare(0, 6, "amiga:") ? exists(f) : find_machine(machines, f.substr(6)) != NULL) out.push_back(ui_find(f));
    return out;
}

void ui_remember(const Game &game) {
    std::vector<std::string> list = read_lines(RECENT);
    list.erase(std::remove(list.begin(), list.end(), game.id()), list.end());
    list.insert(list.begin(), game.id());
    if (list.size() > MAX_RECENT) list.resize(MAX_RECENT);
    write_lines(RECENT, list);
}

static Profile game_profile(const Game &game) {
    Profile p;
    p.load(profile_file(PROFILES, game) + ".txt");
    return p;
}

static Setup make_setup(const Game &game, const Profile &p) {
    Setup s;
    for (int i = 0; i < SETTINGS; i++) s.value[i] = effective(p, standard, i);
    if (const Machine *m = game_machine(game, p, standard, machines, kicks)) {
        s.has_machine = true;
        s.machine = *m;
        int at_least = game.kind == KIND_HARD_DISK ? needed_kickstart(game.id()) : 0;
        for (const std::string &hd : m->hd) at_least = std::max(at_least, needed_kickstart(hd));
        if (const Kickstart *k = choose_kickstart(*m, kicks, at_least)) {
            s.has_kick = true;
            s.kick = *k;
        }
    }
    s.share = game_share(game, p, standard);
    return s;
}

Setup ui_setup(const Game &game, const std::vector<std::string> &more) {
    Profile p = game_profile(game);
    for (const std::string &l : more) p.set(l);
    return make_setup(game, p);
}

static std::string setup_problem(const Game &game, const Setup &s) {
    return s.has_machine ? machine_problem(game, s.machine, s.has_kick ? &s.kick : NULL) : "";
}

std::string ui_prepare(const Game &game, const Setup &s) {
    const std::string problem = setup_problem(game, s);
    if (!problem.empty() || game.kind != KIND_WHDLOAD) return problem;
    if (!whd_installed(VITA_DATA_DIR)) return tr("WHDLoad ist noch nicht installiert.");
    std::vector<std::string> roms;
    for (const Kickstart &k : kicks) roms.push_back(k.path);
    return whd_prepare(game.id(), s.value[SET_WHD], VITA_DATA_DIR, KICKSTART_DIR, roms);
}

static std::string progress_title;

static bool show_progress(double done, double size) {
    static uint64_t last;
    const uint64_t now = sceKernelGetProcessTimeWide();
    if (now - last < 50000) return true;
    last = now;
    const bool cancel = buttons() & SCE_CTRL_CIRCLE;
    frame_start();
    vita2d_draw_rectangle(130, 190, 700, 150, PANEL);
    text(160, 235, GOLD, progress_title, 640);
    vita2d_draw_rectangle(160, 262, 640, 14, GROUND);
    if (size > 0) vita2d_draw_rectangle(160, 262, 640 * std::min(1.0, done / size), 14, BLUE);
    char s[64];
    snprintf(s, sizeof s, size > 0 ? tr("%.0f von %.0f KB") : tr("Verbinde ..."), done / 1024, size / 1024);
    text(160, 310, WHITE, s);
    footer(tr("○ Abbrechen"));
    frame_end();
    return !cancel;
}

// Copied to the Vita by hand? Then no internet is needed.
static std::string own_archive(const std::string &name) {
    for (const char *folder : { "/", "/whdload/" })
        if (exists(std::string(VITA_DATA_DIR) + folder + name)) return std::string(VITA_DATA_DIR) + folder + name;
    return "";
}

static bool install_whdload() {
    static const struct { const char *folder, *name, *title; } sources[] = {
        { "https://whdload.de/whdload/", WHD_ARCHIVES[0], "WHDLoad von whdload.de" },
        { "https://aminet.net/util/boot/", WHD_ARCHIVES[1], "Kickstart-Tabellen von aminet.net" },
    };
    const bool own = !own_archive(WHD_ARCHIVES[0]).empty() && !own_archive(WHD_ARCHIVES[1]).empty();
    if (!(own ? ask(tr("WHDLoad installieren?"), tr("WHDLoad startet Spiele von der Festplatte des Amiga. Es wird aus den Dateien WHDLoad_usr.lha und skick346.lha installiert, die du auf die Vita kopiert hast. Lösche sie, um es stattdessen aus dem Internet zu laden."), tr("Installieren"), tr("Abbrechen"))
              : ask(tr("WHDLoad laden?"), tr("WHDLoad startet Spiele von der Festplatte des Amiga. Es kommt direkt von whdload.de (1,5 MB), die Tabellen für Kickstart 1.3 von aminet.net. Die Rechte liegen bei den Autoren."), tr("Laden"), tr("Abbrechen"))))
        return false;
    const std::string loaded = VITA_DATA_DIR "/conf/download.lha";
    bool complete = true;
    for (const auto &s : sources) {
        progress_title = tr(s.title);
        const std::string mine = own_archive(s.name);
        std::string error = mine.empty() ? download(std::string(s.folder) + s.name, loaded, show_progress) : "";
        if (error == tr("Abgebrochen.")) return false;
        if (error.empty()) error = whd_install(mine.empty() ? loaded : mine, VITA_DATA_DIR);
        remove(loaded.c_str());
        if (error.empty()) continue;
        complete = false;
        message(std::string(tr("Nicht installiert: ")) + s.name,
                error + tr(" Du kannst die Datei auch selbst am Computer laden, von ") + (&s == sources ? "whdload.de" : "aminet.net") +
                tr(", und nach ux0:data/uae4arm/ kopieren. Starte dann VitaUAE HD neu."));
        if (&s == sources) break;  // most games run without the tables
    }
    if (complete) message(tr("WHDLoad ist installiert"), tr("Lege deine WHDLoad-Spiele als .lha oder .zip in den Ordner ux0:data/uae4arm/whdload/."));
    return whd_installed(VITA_DATA_DIR);
}

static bool ready(const Game &game) {
    const Setup s = ui_setup(game);
    if (game.kind == KIND_WHDLOAD && setup_problem(game, s).empty() && !whd_installed(VITA_DATA_DIR) && !install_whdload()) return false;
    const std::string problem = ui_prepare(game, s);
    if (!problem.empty()) message(tr("Start nicht möglich"), problem);
    return problem.empty();
}

// ------------------------------------------------------------------ pictures

void ui_save_picture(const Game &game, const vita2d_texture *t, unsigned left, unsigned top, unsigned width, unsigned height) {
    if (!t || !width || !height) return;
    static uint16_t small[THUMB_H][THUMB_W];
    const uint8_t *src = (const uint8_t *)vita2d_texture_get_datap(t);
    const unsigned stride = vita2d_texture_get_stride(t);
    for (int y = 0; y < THUMB_H; y++)
        for (int x = 0; x < THUMB_W; x++)
            small[y][x] = ((const uint16_t *)(src + (top + y * height / THUMB_H) * stride))[left + x * width / THUMB_W];
    if (FILE *f = fopen((profile_file(THUMBS, game) + ".565").c_str(), "wb")) {
        fwrite(small, 1, sizeof small, f);
        fclose(f);
    }
}

// Loads after a moment of rest, so that scrolling stays smooth.
static void draw_thumb(const Game &game, int x, int y) {
    static std::string shown, wanted;
    static int wait;
    static bool own;
    if (wanted != game.id()) {
        wanted = game.id();
        wait = 8;
    } else if (shown != wanted && --wait <= 0) {
        shown = wanted;
        vita2d_wait_rendering_done();
        if (thumb_old) vita2d_free_texture(thumb_old);
        thumb_old = NULL;
        own = false;
        if (FILE *f = fopen((profile_file(THUMBS, game) + ".565").c_str(), "rb")) {
            uint8_t *dst = (uint8_t *)vita2d_texture_get_datap(thumb_own);
            own = true;
            for (int line = 0; line < THUMB_H; line++)
                own &= fread(dst + line * vita2d_texture_get_stride(thumb_own), 2, THUMB_W, f) == THUMB_W;
            fclose(f);
        }
        const std::string png = THUMBS + base_name(game.id()) + ".png";  // pictures of uae4all2 fit, too
        if (!own && exists(png)) thumb_old = vita2d_load_PNG_file(png.c_str());
    }
    vita2d_draw_rectangle(x, y, THUMB_W, THUMB_H, RGBA8(6, 8, 12, 255));
    const bool ready = shown == game.id();
    if (ready && own) vita2d_draw_texture(thumb_own, x, y);
    else if (ready && thumb_old)
        vita2d_draw_texture_scale(thumb_old, x, y, (float)THUMB_W / vita2d_texture_get_width(thumb_old),
                                  (float)THUMB_H / vita2d_texture_get_height(thumb_old));
    else text(x + 110, y + 125, RGBA8(70, 80, 98, 255), tr("Kein Bild"));
}

// -------------------------------------------------------------- file browser

static bool is_disk_image(const std::string &name) {
    const std::string e = name.size() > 4 ? name.substr(name.size() - 4) : "";
    return !strcasecmp(e.c_str(), ".hdf") || !strcasecmp(e.c_str(), ".vhd");
}

struct Browser {
    std::string path;
    std::vector<DirEntry> entries;
    List list;
    bool images;  // only hard disk images

    Browser(const std::string &p, bool i) : list(16), images(i) { open(p); }
    void open(const std::string &p) {
        path = p;
        entries = list_dir(path);
        if (images)
            entries.erase(std::remove_if(entries.begin(), entries.end(), [](const DirEntry &e) { return !e.dir && !is_disk_image(e.name); }),
                          entries.end());
        list = List(16);
    }
    bool up() {
        const size_t slash = path.find_last_of("/:", path.size() - 2);
        if (path.back() == ':' || slash == std::string::npos) return false;
        const std::string from = path.substr(slash + 1, path.size() - slash - 2);
        open(path.substr(0, slash + 1));
        for (size_t i = 0; i < entries.size(); i++)
            if (entries[i].name == from) list.sel = i;
        list.move(0, entries.size(), false);
        return true;
    }
    const DirEntry *current() const { return entries.empty() ? NULL : &entries[list.sel]; }
    void draw(const std::vector<std::string> &marked) const {
        text(30, 72, BLUE, path, 900);
        for (int i = list.top; i < (int)entries.size() && i < list.top + list.rows; i++) {
            const int y = 100 + (i - list.top) * 25;
            const DirEntry &e = entries[i];
            if (i == list.sel) vita2d_draw_rectangle(20, y - 19, 920, 25, MARK);
            text(30, y, e.dir ? GOLD : WHITE, e.name + (e.dir ? "/" : ""), 700);
            if (e.dir && std::find(marked.begin(), marked.end(), path + e.name + "/") != marked.end())
                text(764, y, BLUE, tr("in der Bibliothek"));
        }
        if (entries.empty()) text(30, 100, GREY, images ? tr("Keine Festplatten-Images hier") : tr("Keine Amiga-Dateien hier"));
    }
};

// Lets the user choose a folder (ending in "/") or a hard disk image, "" for none.
static std::string choose_path(const char *title, bool folder, const std::string &start) {
    Browser b(exists(start) ? start : "ux0:data/", true);
    held = ~0u;
    std::string out;
    for (;;) {
        const unsigned hit = buttons();
        b.list.move(hit, b.entries.size(), true);
        const DirEntry *e = b.current();
        if (folder && hit & SCE_CTRL_SQUARE) out = b.path;
        else if (hit & SCE_CTRL_CIRCLE) {
            if (!b.up()) break;
        } else if (hit & SCE_CTRL_TRIANGLE) break;
        else if (e && hit & SCE_CTRL_CROSS) {
            if (e->dir) b.open(b.path + e->name + "/");
            else if (!folder) out = b.path + e->name;
        }
        if (!out.empty()) break;
        frame_start();
        vita2d_draw_rectangle(0, 0, 960, 46, PANEL);
        text(20, 30, GOLD, title);
        b.draw({});
        footer(folder ? tr("× Öffnen     □ Diesen Ordner nehmen     ○ Zurück     △ Abbrechen") : tr("× Auswählen     ○ Zurück     △ Abbrechen"));
        frame_end();
    }
    held = ~0u;
    return out;
}

// -------------------------------------------------------------------- Amigas

// What does not fit together, "" if all is well.
static std::string machine_note(const Machine &m, const Kickstart *k) {
    const int *v = m.value;
    const std::string problem = machine_problem(machine_game(m.name), m, k);
    if (!problem.empty()) return problem;
    if (v[M_SPEED] == SPEED_JIT && !uses_jit(m, k)) return tr("Läuft ohne JIT, denn dafür sind ein 68020 und Kickstart 2.0 nötig.");
    if (v[M_CPU] < CPU_68020 && (v[M_FPU] || v[M_Z3] || v[M_RTG])) return tr("FPU, Zorro-III-RAM und Grafikkarte wirken erst ab einem 68020.");
    if (v[M_CHIP] > 2 && v[M_FAST]) return tr("Mit mehr als 2 MB Chip-RAM entfällt das Zorro-II-RAM.");
    if (v[M_CHIPSET] == CHIPSET_AGA && k->major < 39) return tr("AGA nutzt erst Kickstart 3.0.");
    for (const std::string &hd : m.hd)
        if (!hd.empty() && !exists(hd)) return tr("Das Image ") + base_name(hd) + tr(" ist nicht mehr da.");
    return "";
}

static bool save_machine(const Machine &m) {
    if (m.save(machine_file(AMIGAS, m.name))) return true;
    message(tr("Nicht gespeichert"), tr("Der Amiga konnte nicht geschrieben werden. Ist die Speicherkarte voll?"));
    return false;
}

// Returns the name of the Amiga to show afterwards.
static std::string edit_machine(const Machine &from) {
    enum { KICK = M_FIELDS, HD, ROWS = HD + MAX_HD };
    static const int order[ROWS] = { KICK, M_CPU, M_FPU, M_SPEED, M_CHIPSET, M_CHIP, M_SLOW, M_FAST, M_Z3, M_RTG, M_NET, M_TV, HD, HD + 1 };
    Machine m = from;
    List list(ROWS);
    bool changed = false;
    held = ~0u;
    for (;;) {
        const unsigned hit = buttons();
        list.move(hit, ROWS, false);
        const int row = order[list.sel];
        const int step = hit & SCE_CTRL_RIGHT ? 1 : hit & SCE_CTRL_LEFT ? -1 : hit & SCE_CTRL_CROSS ? 1 : 0;
        if (row < M_FIELDS) {
            const int n = machine_count(row);
            m.value[row] = (m.value[row] + step + n) % n;
            changed |= step != 0;
        } else if (row == KICK && step) {
            int at = -1;
            for (size_t i = 0; i < kicks.size(); i++)
                if (kicks[i].file == m.kick) at = i;
            const int n = kicks.size() + 1;
            at = (at + 1 + step + n) % n - 1;
            m.kick = at < 0 ? "" : kicks[at].file;
            changed = true;
        } else if (row >= HD && hit & (SCE_CTRL_CROSS | SCE_CTRL_SQUARE)) {
            std::string &hd = m.hd[row - HD];
            const std::string image = hit & SCE_CTRL_CROSS ? choose_path(tr("Festplatten-Image auswählen"), false, VITA_DATA_DIR "/hdf/") : "";
            if (!image.empty() || hit & SCE_CTRL_SQUARE) {
                hd = image;
                changed = true;
            }
        }
        const bool leave = hit & SCE_CTRL_CIRCLE;
        bool save = hit & SCE_CTRL_START;
        if (leave && changed) save = ask(tr("Änderungen speichern?"), tr("Dieser Amiga wurde geändert."), tr("Speichern"), tr("Verwerfen"));
        if (save || hit & SCE_CTRL_TRIANGLE) {
            Machine copy = m;
            copy.preset = false;
            if (from.preset || hit & SCE_CTRL_TRIANGLE) {  // the presets stay as they are
                copy.name = ask_text(tr("Name für diesen Amiga"), tr("Mein ") + tr(from.name));
                const Machine *same = find_machine(machines, copy.name);
                if (same && same->preset) {
                    message(tr("Name ist vergeben"), tr("So heißt schon eine Vorlage. Bitte nimm einen anderen Namen."));
                    copy.name.clear();
                }
            }
            if (!copy.name.empty() && save_machine(copy)) {
                load_amigas();
                held = ~0u;
                return copy.name;
            }
        } else if (leave) break;
        if (hit & SCE_CTRL_SELECT && !from.preset &&
            ask(tr("Amiga löschen?"), from.name + tr(" wird gelöscht. Spiele mit diesem Amiga nehmen dann wieder den Standard."), tr("Löschen"), tr("Behalten"))) {
            remove(machine_file(AMIGAS, from.name).c_str());
            load_amigas();
            break;
        }

        const Kickstart *k = choose_kickstart(m, kicks);
        frame_start();
        text(40, 36, BLUE, tr(m.name), 500);
        text(560, 36, GREY, from.preset ? tr("Vorlage, wird als Kopie gespeichert") : "", 380);
        for (int i = 0; i < ROWS; i++) {
            const int y = 76 + i * 27;
            const int r = order[i];
            std::string label, value;
            if (r < M_FIELDS) {
                label = tr(machine_field[r].label);
                value = std::string("<  ") + tr(machine_field[r].values[m.value[r]]) + "  >";
            } else if (r == KICK) {
                label = "Kickstart";
                value = "<  " + (!m.kick.empty() ? k ? k->label() : m.kick : k ? tr("Automatisch: ") + k->label() : std::string(tr("Automatisch"))) + "  >";
            } else {
                label = tr("Festplatte DH") + std::to_string(r - HD) + ":";
                value = m.hd[r - HD].empty() ? tr("Keine") : base_name(m.hd[r - HD]);
            }
            if (i == list.sel) vita2d_draw_rectangle(40, y - 20, 880, 27, MARK);
            text(48, y, WHITE, label);
            text(320, y, GOLD, value, 590);
        }
        const std::string note = machine_note(m, k);
        const char *help = row < M_FIELDS ? tr(machine_field[row].help) : row == KICK ? tr("Aus dem Ordner ux0:data/uae4arm/kickstarts/.")
                                                                                 : tr("× wählt ein Image (.hdf oder .vhd), □ entfernt es.");
        if (!note.empty()) text_block(48, 454, RED, note, 870, 2);
        text(48, 502, GREY, help, 870);
        footer(std::string(tr("← → Ändern     START Speichern     △ Speichern als     ")) + (from.preset ? "" : tr("SELECT Löschen     ")) + tr("○ Zurück"));
        frame_end();
    }
    held = ~0u;
    return from.name;
}

// ------------------------------------------------------------------ settings

// Draws and changes one page of settings. game is NULL for the standard.
struct SettingsPage {
    enum { AMIGA = SETTINGS, AMIGA_HD, SHARE, BROWSE, WHDLOAD, ROWS };
    const Game *game;
    Profile profile;
    std::vector<int> shown;
    List list;
    bool changed, browse;  // browse: the file browser is wanted

    SettingsPage(const Game *g, const Profile &p) : game(g), profile(p), list(14), changed(false), browse(false) {
        if (!g) shown = { SET_LANGUAGE, AMIGA, AMIGA_HD };
        else if (g->kind != KIND_CONFIG && g->kind != KIND_CD && g->kind != KIND_MACHINE) shown = { AMIGA };
        for (int i = 0; i < SETTINGS; i++)
            if (g ? setting_fits(*g, i) : i != SET_LANGUAGE) shown.push_back(i);
        if (!g || (g->kind != KIND_WHDLOAD && g->kind != KIND_CD)) shown.push_back(SHARE);
        if (!g) shown.insert(shown.end(), { BROWSE, WHDLOAD });
    }
    // Steps through names, "" comes first.
    static void step_name(std::string &v, const std::vector<std::string> &names, int step) {
        const int n = names.size() + 1, at = std::find(names.begin(), names.end(), v) - names.begin();
        const int next = ((at < n - 1 ? at + 1 : 0) + step + n) % n;
        v = next ? names[next - 1] : "";
    }
    void input(unsigned hit) {
        list.move(hit, shown.size(), false);
        const int s = shown[list.sel];
        const int step = hit & SCE_CTRL_LEFT ? -1 : hit & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS) ? 1 : 0;
        const bool clear = hit & SCE_CTRL_SQUARE;
        if (s == AMIGA || s == AMIGA_HD) {
            std::string &v = s == AMIGA ? profile.amiga : profile.amiga_hd;
            std::vector<std::string> names;
            for (const Machine &m : machines) names.push_back(m.name);
            if (clear) v.clear();
            else if (step) step_name(v, names, step);
            changed |= clear || step;
        } else if (s == SHARE) {
            std::string &v = profile.share;
            if (clear) v = game ? "" : SHARED;
            else if (hit & SCE_CTRL_CROSS) {
                const std::string f = choose_path(tr("Ordner für das Laufwerk VITA:"), true, v.empty() || v == "-" ? SHARED : v);
                if (!f.empty()) v = f;
            } else if (step) {
                std::vector<std::string> names = { "-", SHARED };
                if (!v.empty() && v != "-" && v != SHARED) names.push_back(v);
                step_name(v, names, step);
                if (!game && v.empty()) step_name(v, names, step);
            }
            changed |= clear || step;
        } else if (s == BROWSE) {
            browse = hit & SCE_CTRL_CROSS;
        } else if (s == WHDLOAD) {
            if (hit & SCE_CTRL_CROSS) install_whdload();
        } else {
            const int n = setting_count(s), low = game ? -1 : 0;
            int &v = profile.value[s];
            const int old = v;
            if (!game && v < 0) v = setting_info[s].preset;
            if (step > 0) v = v + 1 < n ? v + 1 : low;
            else if (step < 0) v = v > low ? v - 1 : n - 1;
            else if (clear) v = -1;
            else v = old;
            changed |= v != old;
        }
    }
    void row(int s, std::string &label, std::string &value, bool &own) const {
        const auto folder = [](const std::string &f) { return f == "-" || f.empty() ? std::string(tr("Keiner")) : f; };
        own = false;
        if (s == AMIGA || s == AMIGA_HD) {
            const std::string &v = s == AMIGA ? profile.amiga : profile.amiga_hd;
            own = find_machine(machines, v) != NULL;
            label = game ? "Amiga" : s == AMIGA ? tr("Amiga für Disketten") : tr("Amiga für WHDLoad, HDF");
            value = own ? tr(v) : !game ? tr("Passend zum Spiel") : tr("Standard: ") + tr(make_setup(*game, profile).machine.name);
        } else if (s == SHARE) {
            own = !profile.share.empty();
            label = tr("Vita-Ordner als VITA:");
            value = own ? folder(profile.share) : tr("Standard: ") + folder(game_share(*game, profile, standard));
        } else if (s == BROWSE) {
            label = tr("Dateien durchsuchen");
            value = tr("× Öffnen");
        } else if (s == WHDLOAD) {
            label = "WHDLoad";
            value = whd_installed(VITA_DATA_DIR) ? tr("Installiert") : tr("Nicht installiert");
        } else {
            own = game && profile.value[s] >= 0;
            label = tr(setting_info[s].label);
            value = tr(setting_info[s].values[game ? effective(profile, standard, s) : effective(Profile(), profile, s)]);
            if (game && !own) value = tr("Standard: ") + value;
        }
    }
    void draw(int x, int y, int width) {
        const int count = std::min((int)shown.size(), list.rows), step = count > 13 ? 27 : 29;
        if (count < (int)shown.size()) {  // how far the page is scrolled
            const int h = count * step;
            vita2d_draw_rectangle(x + width + 20, y - 21, 4, h, PANEL);
            vita2d_draw_rectangle(x + width + 20, y - 21 + h * list.top / shown.size(), 4, h * count / shown.size(), GREY);
        }
        for (int i = list.top; i < list.top + count; i++, y += step) {
            std::string label, value;
            bool own;
            row(shown[i], label, value, own);
            if (i == list.sel) vita2d_draw_rectangle(x - 8, y - 21, width + 16, step, MARK);
            text(x, y, WHITE, label, 285);
            text(x + 290, y, own || !game ? GOLD : GREY, shown[i] == WHDLOAD || shown[i] == BROWSE ? value : "<  " + value + "  >", width - 290);
        }
        const int s = shown[list.sel];
        std::string help;
        unsigned color = BLUE;
        if (s == AMIGA || s == AMIGA_HD) {
            help = tr("Der Amiga, der das Spiel ausführt. Eigene kannst du unter \"Amiga\" zusammenstellen.");
            if (game) {
                const Setup now = make_setup(*game, profile);
                const std::string problem = setup_problem(*game, now);
                help = problem.empty() ? now.machine.summary() + ", Kickstart " + now.kick.label() : problem;
                if (!problem.empty()) color = RED;
            }
        } else if (s == SHARE) help = tr("Dieser Ordner erscheint auf dem Amiga als Laufwerk \"Vita\", zum Lesen und Schreiben. × wählt einen anderen.");
        else if (s == BROWSE) help = tr("Startet Spiele aus anderen Ordnern und nimmt ganze Ordner in die Bibliothek auf.");
        else if (s == WHDLOAD) help = tr("× lädt WHDLoad von whdload.de, auch um es zu aktualisieren.");
        else if (setting_info[s].help) help = tr(setting_info[s].help);
        text_block(x, y + 10, color, help, width, 2);
    }
};

// The presets among the Amigas have a name in each language.
static std::string title_of(const Game &g) { return g.kind == KIND_MACHINE ? tr(g.title) : g.title; }

static void edit_profile(const Game &game, void (*background)()) {
    SettingsPage page(&game, game_profile(game));
    held = ~0u;
    for (;;) {
        const unsigned hit = buttons();
        if (hit & SCE_CTRL_CIRCLE) break;
        page.input(hit);
        frame_start();
        if (background) {
            background();
            vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(8, 11, 17, 225));
        }
        text(40, 40, BLUE, title_of(game), 880);
        page.draw(48, 82, 860);
        footer(std::string(tr("← → Ändern     □ Wie Standard     ○ Fertig")) +
               (background ? tr("     Amiga und Laufwerke ab nächstem Start") : ""));
        frame_end();
    }
    if (page.changed && !page.profile.save(profile_file(PROFILES, game) + ".txt"))
        message(tr("Nicht gespeichert"), tr("Das Profil konnte nicht geschrieben werden. Ist die Speicherkarte voll?"));
    panel_id.clear();
    held = ~0u;
}

// ------------------------------------------------------------------- library

static std::string extension_of(const std::string &file) { return file.substr(file.rfind('.')); }

static void draw_games(const std::vector<Game> &list, const List &l, const char *empty) {
    if (list.empty()) {
        text_block(40, 110, GREY, empty, 540, 6);
        return;
    }
    for (int i = l.top; i < (int)list.size() && i < l.top + l.rows; i++) {
        const int y = 88 + (i - l.top) * 27;
        if (i == l.sel) vita2d_draw_rectangle(20, y - 20, 570, 27, MARK);
        text(30, y, WHITE, title_of(list[i]), 460);
        const std::string disks = list[i].files.size() > 1 ? std::to_string(list[i].files.size()) + tr(" Disks") : "";
        text(505, y, GREY, list[i].kind == KIND_CD ? "CD" : list[i].kind == KIND_MACHINE ? "Amiga" : list[i].kind == KIND_CONFIG ? ".uae" : list[i].kind == KIND_HARD_DISK ? extension_of(list[i].id()) : disks);
    }
    const Game &g = list[l.sel];
    vita2d_draw_rectangle(604, 60, 342, 440, PANEL);
    draw_thumb(g, 615, 70);
    static std::string how;
    static bool problem;
    if (panel_id != g.id()) {  // not from the card in every frame
        panel_id = g.id();
        const Setup s = ui_setup(g);
        problem = !setup_problem(g, s).empty();
        how = problem ? tr("Kickstart fehlt: ") + tr(s.machine.name) : s.has_machine ? tr(s.machine.name)
              : g.kind == KIND_CD ? "CD32 / CDTV" : tr("Eigene Konfiguration (.uae)");
        if (!problem && !game_profile(g).empty()) how += tr(", eigenes Profil");
    }
    int y = text_block(615, 340, WHITE, title_of(g), 320, 2);
    if (!g.info.empty()) y = text_block(615, y + 2, GREY, g.info, 320, 2);
    text_block(615, 444, problem ? RED : GOLD, how, 320, 2);
    text(615, 492, GREY, g.id().substr(0, g.id().size() - base_name(g.id()).size()), 320);
}

static void draw_tabs(int tab) {
    static const char *const names[] = { "Disketten", "WHDLoad", "Festplatten", "Zuletzt", "Amiga", "Optionen" };
    vita2d_draw_rectangle(0, 0, 960, 46, PANEL);
    text(20, 30, GREY, "L");
    int x = 55;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *const name = tr(names[i]);
        const int w = text_width(name);
        if ((int)i == tab) vita2d_draw_rectangle(x - 10, 42, w + 20, 4, GOLD);
        text(x, 30, (int)i == tab ? GOLD : GREY, name);
        x += w + 30;
    }
    text(x, 30, GREY, "R");
}

static void draw_amigas(const List &l) {
    for (int i = l.top; i < (int)machines.size() && i < l.top + l.rows; i++) {
        const int y = 88 + (i - l.top) * 27;
        if (i == l.sel) vita2d_draw_rectangle(20, y - 20, 460, 27, MARK);
        text(30, y, WHITE, tr(machines[i].name), 340);
        text(385, y, GREY, machines[i].preset ? tr("Vorlage") : tr("Eigener"));
    }
    const Machine &m = machines[l.sel];
    const Kickstart *k = choose_kickstart(m, kicks);
    vita2d_draw_rectangle(484, 60, 462, 440, PANEL);
    int y = 92;
    const auto line = [&](const std::string &label, const std::string &value) {
        text(494, y, GREY, label);
        text(706, y, WHITE, value, 234);
        y += 25;
    };
    line("Kickstart", k ? k->label() : m.kick.empty() ? tr("Fehlt") : m.kick + tr(" fehlt"));
    for (int f = 0; f < M_FIELDS; f++) line(tr(machine_field[f].label), tr(machine_field[f].values[m.value[f]]));
    for (int i = 0; i < MAX_HD; i++)
        if (!m.hd[i].empty()) line(tr("Festplatte DH") + std::to_string(i) + ":", base_name(m.hd[i]));
    const std::string note = machine_note(m, k);
    if (!note.empty()) text_block(494, y + 6, RED, note, 444, 3);
}

Game ui_choose() {
    enum { FLOPPIES, WHDLOADS, DISKS, RECENTS, AMIGAS_TAB, OPTIONS, TABS };
    static const auto tab_of = [](const Game &g) {
        return g.kind == KIND_WHDLOAD ? WHDLOADS : g.kind == KIND_HARD_DISK || g.kind == KIND_CONFIG ? DISKS : g.kind == KIND_MACHINE ? AMIGAS_TAB : FLOPPIES;
    };
    static const char *const empty[] = {  // German, see lang.cpp
        "Keine Disketten gefunden. Kopiere deine .adf-Dateien nach ux0:data/uae4arm/adf/ oder füge unter \"Optionen\" einen Ordner hinzu.",
        "Keine WHDLoad-Spiele gefunden. Kopiere sie als .lha oder .zip nach ux0:data/uae4arm/whdload/.",
        "Keine Festplatten gefunden. Kopiere Images (.hdf oder .vhd) nach ux0:data/uae4arm/hdf/.",
        "Hier stehen die zuletzt gespielten Spiele.",
    };
    std::vector<Game> shown[4];
    std::vector<List> pos(4, List(16));
    const auto refresh = [&]() {
        load_library();
        for (int i = 0; i < RECENTS; i++) shown[i].clear();
        for (const Game &g : games) shown[tab_of(g)].push_back(g);
        shown[RECENTS] = recent_games();
    };
    refresh();
    List amiga_list(16);
    int tab = FLOPPIES;
    if (!shown[RECENTS].empty()) {
        const Game &last = shown[RECENTS][0];
        tab = tab_of(last);
        if (tab == AMIGAS_TAB)
            for (size_t i = 0; i < machines.size(); i++)
                if (machines[i].name == last.title) amiga_list.sel = i;
        if (tab < RECENTS)
            for (size_t i = 0; i < shown[tab].size(); i++)
                if (shown[tab][i].id() == last.id()) pos[tab].sel = i;
    } else
        while (tab < RECENTS && shown[tab].empty()) tab++;
    if (tab == RECENTS) tab = FLOPPIES;
    Browser browser("ux0:data/", false);
    std::vector<std::string> folders = read_lines(FOLDERS);
    SettingsPage settings(NULL, standard);

    vita2d_set_vblank_wait(1);
    vita2d_set_clear_color(GROUND);
    held = ~0u;
    for (;;) {
        const unsigned hit = buttons();
        if (hit & SCE_CTRL_LTRIGGER) tab = (tab + TABS - 1) % TABS;
        if (hit & SCE_CTRL_RTRIGGER) tab = (tab + 1) % TABS;
        if (hit & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) settings.browse = false;
        const bool files = settings.browse;
        if (settings.changed) {
            standard = settings.profile;
            apply_language();
            if (files || hit & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) {
                settings.changed = !standard.save(STANDARD);
                panel_id.clear();
            }
        }

        const Game *chosen = NULL;
        Game other;
        if (tab <= RECENTS) {
            const std::vector<Game> &l = shown[tab];
            pos[tab].move(hit, l.size(), true);
            if (!l.empty() && hit & SCE_CTRL_TRIANGLE) edit_profile(l[pos[tab].sel], NULL);
            if (!l.empty() && hit & SCE_CTRL_CROSS) chosen = &l[pos[tab].sel];
        } else if (files) {
            browser.list.move(hit, browser.entries.size(), true);
            const DirEntry *e = browser.current();
            if (hit & SCE_CTRL_CIRCLE) settings.browse = browser.up();
            else if (e && e->dir && hit & SCE_CTRL_CROSS) browser.open(browser.path + e->name + "/");
            else if (e && e->dir && hit & SCE_CTRL_SQUARE) {
                const std::string f = browser.path + e->name + "/";
                const auto at = std::find(folders.begin(), folders.end(), f);
                if (at == folders.end()) folders.push_back(f);
                else folders.erase(at);
                write_lines(FOLDERS, folders);
                refresh();
            } else if (e && !e->dir && hit & (SCE_CTRL_CROSS | SCE_CTRL_TRIANGLE)) {
                other = ui_find(browser.path + e->name);
                if (hit & SCE_CTRL_CROSS) chosen = &other;
                else edit_profile(other, NULL);
            }
        } else if (tab == AMIGAS_TAB) {
            amiga_list.move(hit, machines.size(), true);
            if (hit & SCE_CTRL_TRIANGLE) {
                const std::string name = edit_machine(machines[amiga_list.sel]);
                for (size_t i = 0; i < machines.size(); i++)
                    if (machines[i].name == name) amiga_list.sel = i;
                amiga_list.move(0, machines.size(), false);
            } else if (hit & SCE_CTRL_CROSS) {
                other = machine_game(machines[amiga_list.sel].name);
                chosen = &other;
            } else if (hit & SCE_CTRL_SQUARE) edit_profile(machine_game(machines[amiga_list.sel].name), NULL);
        } else {
            settings.input(hit);
        }
        if (chosen) {
            if (ready(*chosen)) return *chosen;
            held = ~0u;
            continue;
        }

        frame_start();
        draw_tabs(tab);
        if (tab <= RECENTS) {
            draw_games(shown[tab], pos[tab], tr(empty[tab]));
            footer(tab == FLOPPIES ? tr("× Starten     △ Profil     Im Spiel: SELECT Tastatur, SELECT + START Menü") : tr("× Starten     △ Profil     ← → Blättern"));
        } else if (files) {
            browser.draw(folders);
            footer(tr("× Öffnen     ○ Zurück     △ Profil     □ Ordner in die Bibliothek / wieder heraus"));
        } else if (tab == AMIGAS_TAB) {
            draw_amigas(amiga_list);
            footer(tr("× Ohne Spiel starten     △ Ändern     □ Steuerung und Bild"));
        } else {
            settings.draw(48, 82, 860);
            footer(tr("← → Ändern     □ Zurücksetzen     Gilt für alle Spiele ohne eigenes Profil"));
        }
        frame_end();
    }
}

// --------------------------------------------------------------------- pause

PauseResult ui_pause(const Game &game, int (&drive)[2], int &picture, int &fps, void (*background)()) {
    enum { RESUME, DF0, DF1, PICTURE, FPS, SETUP, RESET, LEAVE };
    std::vector<int> items = { RESUME };
    const int disks = game.files.size();
    if (disks > 1 && drive[0] >= 0) items.push_back(DF0);
    if (disks > 1 && drive[1] >= 0) items.push_back(DF1);
    items.insert(items.end(), { PICTURE, FPS, SETUP, RESET, LEAVE });
    List list(items.size());
    PauseResult result = PAUSE_RESUME;

    vita2d_set_vblank_wait(1);
    held = ~0u;
    for (;;) {
        const unsigned hit = buttons();
        list.move(hit, items.size(), false);
        const int item = items[list.sel];
        if (hit & SCE_CTRL_CIRCLE) break;
        if (item == DF0 || item == DF1) {
            const int d = item == DF1, step = hit & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS) ? 1 : hit & SCE_CTRL_LEFT ? disks - 1 : 0;
            const int old = drive[d];
            drive[d] = (old + step) % disks;
            if (drive[!d] == drive[d]) drive[!d] = old;  // one disk cannot be in two drives
        } else if (item == PICTURE) {
            const int n = setting_count(SET_PICTURE);
            const int step = hit & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS) ? 1 : hit & SCE_CTRL_LEFT ? n - 1 : 0;
            if (step) {
                picture = (picture + step) % n;
                Profile p = game_profile(game);
                p.value[SET_PICTURE] = picture;
                p.save(profile_file(PROFILES, game) + ".txt");
            }
        } else if (item == FPS) {
            if (hit & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) {
                standard.value[SET_FPS] = fps = !fps;
                standard.save(STANDARD);
                Profile p = game_profile(game);
                if (p.value[SET_FPS] >= 0) {
                    p.value[SET_FPS] = -1;
                    p.save(profile_file(PROFILES, game) + ".txt");
                }
            }
        } else if (hit & SCE_CTRL_CROSS) {
            if (item == RESUME) break;
            if (item == SETUP) {
                edit_profile(game, background);
                picture = effective(game_profile(game), standard, SET_PICTURE);
                fps = effective(game_profile(game), standard, SET_FPS);
            }
            if (item == RESET) { result = PAUSE_RESET; break; }
            if (item == LEAVE) { result = PAUSE_LEAVE; break; }
        }

        frame_start();
        background();
        vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 130));
        vita2d_draw_rectangle(210, 120, 540, 100 + items.size() * 36, RGBA8(16, 21, 31, 245));
        text(240, 160, BLUE, title_of(game), 480);
        for (size_t i = 0; i < items.size(); i++) {
            const int y = 206 + i * 36;
            if ((int)i == list.sel) vita2d_draw_rectangle(226, y - 24, 508, 34, MARK);
            static const char *const names[] = { "Weiterspielen", "DF0:", "DF1:", "Bild:", "FPS:", "Profil für dieses Spiel", "Amiga neu starten",
                                                 "Zurück zur Bibliothek" };
            text(240, y, WHITE, tr(names[items[i]]));
            if (items[i] == PICTURE) text(320, y, GOLD, std::string("<  ") + tr(setting_info[SET_PICTURE].values[picture]) + "  >");
            if (items[i] == FPS) text(320, y, GOLD, std::string("<  ") + tr(setting_info[SET_FPS].values[fps]) + "  >");
            if (items[i] == DF0 || items[i] == DF1)
                text(320, y, GOLD, tr("<  Diskette ") + std::to_string(drive[items[i] == DF1] + 1) + tr(" von ") + std::to_string(disks) + "  >");
        }
        footer(std::string(tr("× Auswählen     ")) + (items[list.sel] == PICTURE || items[list.sel] == FPS || items[list.sel] == DF0 || items[list.sel] == DF1 ? tr("← → Ändern     ") : "") + tr("○ Weiterspielen"));
        frame_end();
    }
    vita2d_wait_rendering_done();
    vita2d_set_vblank_wait(0);
    return result;
}

void ui_init() {
    for (const char *f : { "/thumbs", "/kickstarts", "/adf", "/whdload", "/hdf", "/shared", "/conf/amigas" })
        sceIoMkdir((std::string(VITA_DATA_DIR) + f).c_str(), 0777);
    font = vita2d_load_default_pgf();
    thumb_own = vita2d_create_empty_texture_format(THUMB_W, THUMB_H, SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB);
    standard.load(STANDARD);
    if (standard.share.empty()) standard.share = SHARED;
    // Version 0.90 had "fast processor" instead of whole Amigas.
    const std::vector<std::string> old = read_lines(STANDARD);
    if (standard.amiga_hd.empty() && std::find(old.begin(), old.end(), "cpu=1") != old.end()) standard.amiga_hd = PRESET_TURBO;
    apply_language();
    load_amigas();
}
