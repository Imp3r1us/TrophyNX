// Stand-in for Scout's engine in the PC build (scoutlink.h): fixed answers, to see the Scout screens without a console.
// install / uninstall only write or delete the files the app looks at (hookstate.h). The tools for the running game are
// the real ones, on a made-up game: ACH_RUNNING_GAME=<TITLEID>, none without it.
#ifndef __SWITCH__
#include "scoutlink.h"
#include "platform.h"
#include "tnx_paths.h"
#include "../scout/tests/fake_dmnt.h"
#include <cstdio>
#include <cstdlib>

static uint64_t g_ready = 0;

static std::string patchDir(uint64_t tid) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    return plat::sdRoot() + TNX_EXEFS_PATCHES "/TrophyScout_" + t;
}

void scoutlink::release() { g_ready = 0; }

static const char* const BUILD = "C32A27E10515B7B8000000000000000000000000000000000000000000000000";
static const char* const RAN[] = {"gml_Object_obj_coffinhead_Destroy_0", "gml_Object_obj_cat_Other_24", "gml_Script_scr_level_complete",
                                  "gml_Object_obj_player_Other_7", "gml_Object_obj_camera_Alarm_0"};

// The made-up game: a few counters to search for, and its hook's memory.
void scoutlink::start() {
    const char* id = getenv("ACH_RUNNING_GAME");
    fakegame::Game& g = fakegame::game();
    if (!id || g.running) return;
    g.running = true;
    g.meta.process_id = 90;
    g.meta.title_id = strtoull(id, nullptr, 16);
    g.meta.main_nso = {0x7100000000ull, 0x10000};
    g.meta.heap = {0x5500000000ull, 0x10000};
    for (int i = 0; i < 8; i++) g.meta.main_nso_build_id[i] = (uint8_t)strtoul(std::string(BUILD + 2 * i, 2).c_str(), nullptr, 16);
    g.regions = {{0x5500000000ull, std::vector<uint8_t>(0x10000), 1}, {0x7100000000ull, std::vector<uint8_t>(0x10000), 0}};
    for (uint64_t a : {0x7100008010ull, 0x7100009000ull, 0x5500000020ull, 0x5500004420ull}) g.poke32(a, 12);
    for (uint32_t i = 0; i < 5; i++) g.poke32(0x7100000100ull + 4 * i, 0x14000010 + i);
    makeDirs(plat::sdRoot() + TNX_SCOUT_DIR "/hooks/" + id);
}

// The hook's description, as an analysis leaves it for the live check.
static void writeHookInfo(uint64_t tid, bool record) {
    char t[17], b[96];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    std::string s = std::string("build ") + BUILD + "\ncounter 0x4000\nbits 0x4008\nby_name 0\n" + (record ? "record 1\n" : "");
    for (uint32_t i = 0; i < (record ? 5u : 1u); i++) {
        snprintf(b, sizeof(b), "hook 0x%X 0x%X ", 0x100 + 4 * i, 0x14000010 + i);
        s += b + std::string(record ? RAN[i] : "AchievementManager.Unlock") + "\n";
    }
    if (!record) s += "ach 0 ACH_ONE\tFirst steps\nach 1 ACH_TWO\tThe long way home\n";
    makeDirs(plat::sdRoot() + TNX_SCOUT_DIR "/hooks/" + t);
    writeFile(plat::sdRoot() + TNX_SCOUT_DIR "/hooks/" + t + "/hook.txt", s);
}

// What happened in the game since the last check.
void scoutlink::hostPlay() {
    static uint8_t n[5] = {0, 0, 0, 0, 0};
    static int round = 0;
    n[3] += 7;
    n[4] += 40;
    if (++round >= 3) { n[0]++; n[2] += 2; }
    fakegame::game().poke(0x7100004008ull, n, 5);
    fakegame::game().poke32(0x7100004000ull, (uint32_t)round);
    fakegame::game().poke32(0x7100008010ull, 12 + (uint32_t)round);
}

void scoutlink::analyze(uint64_t tid, const std::string&, const ProgressFn& progress, Report& out) {
    out = Report();
    for (int i = 1; i <= 7; i++) progress(i, 7, "Stand-in step", "nothing is read on a PC", 0.5);
    g_ready = tid;
    const bool record = recording(tid);
    writeHookInfo(tid, record);
    out.done = true;
    out.hook = !record;
    out.recordOnly = record;
    out.target = record ? "GameMaker recording" : "names (System.String)";
    out.achievements = record ? 0 : 24;
    out.named = record ? 0 : 21;
    out.checks = {{"metadata", true, "method counts match (35951)"}, {"memory after .bss", true, "1204 bytes free, 9 needed"},
                  {"patch structure", true, "2 branches, 1 cave, every way back checked"}};
}

bool scoutlink::install(uint64_t tid, int& added, int& merged, std::string& why) {
    if (g_ready != tid) { why = "analyze the game first"; return false; }
    makeDirs(patchDir(tid));
    const bool record = recording(tid);
    added = record ? 0 : 3;
    merged = record ? 0 : 21;
    return writeFile(patchDir(tid) + "/" + BUILD + ".ips", "IPS32");
}

bool scoutlink::uninstall(uint64_t tid, std::string&) {
    remove((patchDir(tid) + "/" + BUILD + ".ips").c_str());
    return true;
}

// PC: Hollow Knight = found but without achievements, Super Mario = unknown, Mario Kart = no network. A typed name works.
bool scoutlink::steamSearch(const std::string& game, bool typed, std::vector<SteamApp>& out, int& exact, std::string& why) {
    out.clear();
    exact = -1;
    if (!typed && game.find("Mario Kart") == 0) { why = "Could not resolve host"; return false; }
    if (!typed && game.find("Super Mario") == 0) return true;
    if (!typed && game.find("Hollow") == 0) { out = {{99, game}}; exact = 0; return true; }
    out = {{1, game}, {2, game + " Demo"}, {3, game + " Soundtrack"}};
    exact = -1;
    return true;
}

bool scoutlink::steamFetch(const SteamApp& app, uint64_t, std::string& summary, std::string& why) {
    if (app.id == 99) { why = "no achievements on Steam for " + app.name; return false; }
    summary = app.name + ": 21 achievements";
    return true;
}
#endif
