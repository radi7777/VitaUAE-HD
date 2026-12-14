// c++ -std=c++17 -I.. test_library.cpp ../library.cpp ../whdload.cpp ../machine.cpp ../lang.cpp -lz && ./a.out
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include "../library.h"
#include "../whdload.h"

static const Game *find(const std::vector<Game> &v, const std::string &title) {
    for (auto &g : v) if (g.title == title) return &g;
    return nullptr;
}

static WhdGame whd(const std::vector<std::string> &names) {
    WhdGame g;
    assert(whd_find(names, "", g));
    return g;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {  // real archives, only printed
        WhdGame g;
        const bool ok = whd_find(archive_names(argv[i]), "", g);
        printf("%s: %d '%s' '%s' '%s'\n", argv[i], ok, g.drawer.c_str(), g.slave.c_str(), g.icon.c_str());
    }
    WhdGame w = whd({ "Zaxxon.info", "Zaxxon/ReadMe.info", "Zaxxon/Zaxxon.info", "Zaxxon/Zaxxon.slave" });
    assert(w.drawer == "Zaxxon" && w.icon == "Zaxxon" && !w.data);
    w = whd({ "ChaosEngine/ChaosEngineECS.slave", "ChaosEngine/HLM-Trainer.info", "ChaosEngine/ChaosEngine.info" });
    assert(w.icon == "ChaosEngine");
    w = whd({ "X/Foo.Slave", "X/ReadMe.info", "X/Start.info", "X/data/disk.1" });
    assert(w.icon == "Start" && w.data);
    w = whd({ "X/FooLow.slave", "X/Foo.slave", "X/a.info", "X/b.info" });
    assert(w.icon.empty() && w.slave == "Foo.slave");
    assert(!whd_find({ "a/b.adf" }, "", w));

    auto v = group_disks("ux0:data/games/", {
        "Chaos Engine1.adf", "Chaos Engine2.adf", "airtaxi.adf", "RiverRaidReloaded_1.1.adf",
        "Super Stardust (1994)(Team 17)(AGA)[cr PSG](Disk 1 of 3).adf", "Super Stardust (1994)(Team 17)(AGA)[cr PSG](Disk 2 of 3).adf",
        "Super Stardust (1994)(Team 17)(AGA)[cr PSG](Disk 3 of 3).adf",
        "Battle Squadron - The Destruction of the Barrax Empire! (1989)(Innerprise Software)[cr TIC][f AGA Orb][t +5 DLT].adf",
        "Turrican2.adf", "Lemmings_DiskA.adf", "Lemmings_DiskB.adf", "Hunter Disk 1.adf", "Hunter Disk 3.adf", "x.uae",
        "Diskmaster.adf" });
    for (auto &g : v) printf("%-60s %zu %s\n", g.title.c_str(), g.files.size(), g.info.c_str());
    const Game *g = find(v, "Chaos Engine");
    assert(g && g->files.size() == 2 && g->files[1] == "ux0:data/games/Chaos Engine2.adf");
    g = find(v, "Super Stardust");
    assert(g && g->files.size() == 3 && g->info == "(1994)(Team 17)(AGA)[cr PSG]");
    const std::vector<Machine> machines = load_machines("/nowhere/");
    std::vector<Kickstart> kicks(3);
    kicks[0].file = "kick13.rom", kicks[0].major = 34, kicks[0].model = "A500";
    kicks[1].file = "kick31.rom", kicks[1].major = 40, kicks[1].model = "A1200";
    kicks[2].file = "kick32.rom", kicks[2].major = 47;
    Profile none, turbo;
    turbo.amiga = PRESET_TURBO;
    assert(game_machine(*g, none, none, machines, kicks)->name == PRESET_A1200);
    assert(find(v, "Lemmings")->files.size() == 2);
    assert(find(v, "Turrican2") && find(v, "Airtaxi") && find(v, "RiverRaidReloaded 1.1") && find(v, "Diskmaster"));
    assert(find(v, "Hunter Disk 1") && find(v, "Hunter Disk 3"));  // disk 2 is missing
    assert(v.size() == 11);
    v = group_disks("ux0:x/BridgeStrike1_1_adf/", { "bs_1_of_2.adf", "bs_2_of_2.adf" });
    assert(v.size() == 1 && v[0].files.size() == 2 && v[0].title == "BridgeStrike1 1");

    const auto a = group_disks("ux0:x/", { "Turrican2_v1.3.lha", "Foo.slave" });
    assert(a[0].kind == KIND_WHDLOAD && a[1].kind == KIND_WHDLOAD && whd_volume(a[1].id()) == "ux0:x");
    assert(setting_fits(a[0], SET_WHD) && !setting_fits(a[0], SET_DF1));
    assert(game_machine(a[0], none, none, machines, kicks)->name == PRESET_A1200);
    Profile a500;
    a500.amiga_hd = PRESET_A500;  // as the standard it must not break WHDLoad games
    assert(game_machine(a[0], none, a500, machines, kicks)->name == PRESET_A1200);
    assert(game_machine(a[0], turbo, a500, machines, kicks)->name == PRESET_TURBO);
    assert(!machine_problem(a[0], *find_machine(machines, PRESET_A500), &kicks[0]).empty());

    assert(group_disks("ux0:data/roms/", { "RRR.adf" })[0].title == "RRR");

    Profile p, std_, q;
    assert(p.empty() && effective(p, std_, SET_TRIANGLE) == BUTTON_JUMP);
    std_.value[SET_FLOPPY] = 3;
    p.value[SET_CIRCLE] = BUTTON_ESC;
    p.amiga = PRESET_TURBO;
    p.share = "ux0:data/a, b/";
    assert(p.save("/tmp/uae_profile") && q.load("/tmp/uae_profile") && q.amiga == p.amiga && q.share == p.share);
    int value[SETTINGS];
    for (int i = 0; i < SETTINGS; i++) {
        assert(p.value[i] == q.value[i] && setting_count(i) >= 2);
        value[i] = effective(q, std_, i);
    }
    assert(value[SET_FLOPPY] == 3 && value[SET_CIRCLE] == BUTTON_ESC);
    assert(Profile().save("/tmp/uae_profile") && !q.load("/tmp/uae_profile") && q.empty());

    const auto yes = [](const std::string &) { return true; };
    const auto has = [](const std::vector<std::string> &l, const std::string &s) { return std::find(l.begin(), l.end(), s) != l.end(); };
    const Machine *m = game_machine(v[0], none, none, machines, kicks);
    const Kickstart *k = choose_kickstart(*m, kicks);
    assert(m->name == PRESET_A500 && k->major == 34);
    auto o = core_options(v[0], m, k, value, p.share, "ux0:d", yes);
    for (auto &l : o) printf("%s\n", l.c_str());
    assert(has(o, "chipset=ocs") && has(o, "floppy1=ux0:x/BridgeStrike1_1_adf/bs_2_of_2.adf") && has(o, "cpu_24bit_addressing=true"));
    assert(has(o, "filesystem2=rw,VITA:Vita:\"ux0:data/a, b/\",-128") && has(o, "cachesize=0"));
    m = find_machine(machines, PRESET_TURBO);
    k = choose_kickstart(*m, kicks);
    assert(k->major == 40 && uses_jit(*m, k) && !uses_jit(*m, &kicks[0]));
    o = core_options(a[0], m, k, value, p.share, "ux0:d", yes);
    for (auto &l : o) printf("%s\n", l.c_str());
    assert(has(o, "cachesize=8192") && has(o, "z3mem_size=64") && has(o, "filesystem2=rw,DH0:Game:\"ux0:x/Turrican2_v1.3.lha\",-128"));
    Machine own = *m, back;
    own.name = "Mein Amiga, schnell";
    own.hd[0] = "ux0:data/uae4arm/hdf/Work.hdf";
    assert(own.save("/tmp/uae_machine") && back.load("/tmp/uae_machine") && back.name == own.name && back.hd[0] == own.hd[0]);
    assert(std::equal(own.value, own.value + M_FIELDS, back.value) && !back.preset);
    remove("/tmp/uae_machine");
    o = core_options(machine_game(own.name), &own, k, value, "", "", yes);
    assert(has(o, "hardfile2=rw,DH0:\"ux0:data/uae4arm/hdf/Work.hdf\",0,0,0,512,0,,uae0"));
    for (int i = 0; i < M_FIELDS; i++) assert(machine_count(i) >= 2);
    if (const char *dir = getenv("KICKS"))
        for (auto &r : scan_kickstarts({ dir })) printf("%s\n", r.label().c_str());
    assert(is_media("Turrican.lha") && !is_media("WHDLoad_usr.lha") && !is_media("whdload_USR.LHA") && !is_media("skick346.lha"));
    if (const char *lha = getenv("LHA")) {
        const std::string error = whd_install(lha, "/tmp/uae_whd");
        printf("install: %s\n", error.c_str());
        assert(error.empty());
    }
    printf("%s\nok\n", profile_file("conf/", v[0]).c_str());
}
