// The running-game tools on a made-up game (fake_dmnt.cpp): the live check, recording, the events file it leads to,
// and the memory search driven by its keys down to the rule it writes.
#include "eventsfile.h"
#include "fake_dmnt.h"
#include "game_selector.h"
#include "hook.h"
#include "livecheck.h"
#include "memscreen.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
int g_fail = 0;
#define TCHECK(c)                                                        \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);     \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

const u64 kMain = 0x7100000000ull, kHeap = 0x5500000000ull, kTid = 0x0100ABCD00010000ull;
const char* const kId = "0100ABCD00010000";
std::string g_root, g_build64;

std::string slurp(const std::string& p) {
    std::string s;
    if (FILE* fp = std::fopen(p.c_str(), "rb")) {
        char b[4096];
        for (size_t n; (n = std::fread(b, 1, sizeof(b), fp)) > 0;) s.append(b, n);
        std::fclose(fp);
    }
    return s;
}
void put(const std::string& p, const std::string& s) {
    selector::ensureDirectoryRecursive(p.substr(0, p.rfind('/')));
    if (FILE* fp = std::fopen(p.c_str(), "wb")) {
        std::fwrite(s.data(), 1, s.size(), fp);
        std::fclose(fp);
    }
}

void startGame(u64 pid) {
    auto& g = fakegame::game();
    g = fakegame::Game();
    g.running = true;
    g.meta.process_id = pid;
    g.meta.title_id = kTid;
    g.meta.main_nso = {kMain, 0x8000};
    g.meta.heap = {kHeap, 0x4000};
    g_build64.clear();
    for (int i = 0; i < 32; ++i) {
        g.meta.main_nso_build_id[i] = i < 20 ? static_cast<u8>(0xA0 + i) : 0;
        char b[3];
        std::snprintf(b, sizeof(b), "%02X", g.meta.main_nso_build_id[i]);
        g_build64 += b;
    }
    g.regions.push_back({kHeap, std::vector<u8>(0x4000, 0), 1});
    g.regions.push_back({kMain, std::vector<u8>(0x8000, 0), 0});
}

void eventsTests() {
    using namespace eventsfile;
    TCHECK(!recording("") && events("").empty());
    std::string t = setRecording("# mine\nACH_A | f1\n", true);
    TCHECK(recording(t) && events(t).size() == 1 && t.find("# mine") != std::string::npos);
    hook::EventSpec e;
    e.id = "ACH_B";
    e.function = "Boss::Die";
    e.note = hook::recordedNote(0x1234, "A0A1A2A3A4A5A6A7A8A9");
    t = setEvent(t, e);
    TCHECK(events(t).size() == 2 && events(t)[1].recorded_at == 0x1234 && events(t)[1].recorded_build == "A0A1A2A3A4A5A6A7");
    e.function = "a|b\nc";
    t = setEvent(t, e);   // the same achievement again: its line is replaced, and stays one line
    TCHECK(events(t).size() == 2 && events(t)[1].function == "a b c");
    // One function, one achievement: two hooks at one place can't be made. Overloads (other address) are two functions.
    hook::EventSpec c;
    c.id = "ACH_C";
    c.function = "Boss::Die";
    c.note = hook::recordedNote(0x2000, "A0A1A2A3A4A5A6A7");
    std::string two = setEvent("", c);
    c.id = "ACH_D";
    c.note = hook::recordedNote(0x3000, "A0A1A2A3A4A5A6A7");
    two = setEvent(two, c);
    TCHECK(events(two).size() == 2);
    c.id = "ACH_E";
    two = setEvent(two, c);
    TCHECK(events(two).size() == 2 && events(two)[0].id == "ACH_C" && events(two)[1].id == "ACH_E");
    c.id = "ACH_F";
    c.note.clear();
    TCHECK(events(setEvent("ACH_A | Boss::Die\n", c)).size() == 1);
    t = setRecording(t, false);
    TCHECK(!recording(t) && events(t).size() == 2);
    t = removeEvent(removeEvent(t, "ACH_A"), "ACH_B");
    TCHECK(t.empty());                       // only a comment left: no file, so a normal analysis runs
    TCHECK(setRecording("record\n", false).empty());
    std::string why;
    TCHECK(save(g_root, kId, "record\n", why) && load(g_root, kId) == "record\n");
    TCHECK(save(g_root, kId, "", why) && load(g_root, kId).empty() && save(g_root, kId, "", why));
}

// A main with nothing but code (nops), a MOD0 header and one relocation: enough to be hooked.
std::string tinyMain(const std::string& path) {
    std::vector<u8> f(0x100 + 0x400 + 0x100 + 0x100, 0);
    auto w32 = [&](size_t at, u32 v) { std::memcpy(&f[at], &v, 4); };
    auto w64 = [&](size_t at, u64 v) { std::memcpy(&f[at], &v, 8); };
    std::memcpy(&f[0], "NSO0", 4);
    const u32 seg[3][3] = {{0x100, 0, 0x400}, {0x500, 0x1000, 0x100}, {0x600, 0x2000, 0x100}};
    for (int i = 0; i < 3; ++i) {
        for (int k = 0; k < 3; ++k) w32(0x10 + 16 * i + 4 * k, seg[i][k]);
        w32(0x60 + 4 * i, seg[i][2]);
    }
    w32(0x3C, 0x100);                                     // .bss
    for (int i = 0; i < 20; ++i) f[0x40 + i] = static_cast<u8>(0xB0 + i);   // build id
    for (size_t at = 0x100; at < 0x500; at += 4) w32(at, 0xD503201Fu);
    w32(0x104, 0x1000);                                   // where MOD0 is
    std::memcpy(&f[0x500], "MOD0", 4);
    w32(0x504, 0x40);                                     // .dynamic
    w32(0x50C, 0x1200);                                   // end of .bss
    w64(0x540, 7); w64(0x548, 0x1080);                    // RELA
    w64(0x550, 8); w64(0x558, 24);
    w64(0x580, 0x2000); w64(0x588, 1027); w64(0x590, 0x100);
    put(path, std::string(f.begin(), f.end()));
    return path;
}

// An events line made from a recording is hooked by its address in the same build, by its name in another one.
void recordedAddress(const std::string& nso) {
    hook::EventSpec e;
    e.id = "ACH_X";
    e.function = "No::Such";
    TCHECK(!hook::makeEvents(nso, {e}, {}).ok);           // no function of that name
    const std::string build = "B0B1B2B3B4B5B6B7";
    std::vector<hook::EventSpec> line;
    std::string why;
    TCHECK(hook::parseEvents("ACH_X | No::Such | " + hook::recordedNote(0x100, build) + "\n", line, why));
    const hook::Result r = hook::makeEvents(nso, line, {});
    TCHECK(r.ok && r.hooks.size() == 1 && r.hooks[0].address == 0x100 && r.hooks[0].method == "No::Such");
    if (!r.ok) std::printf("  %s\n", r.why.c_str());
    line[0].recorded_at = 0x7FFFFFF0;                     // not code
    TCHECK(!hook::makeEvents(nso, line, {}).ok);
    line[0].recorded_at = 0x100;
    line[0].recorded_build = "0000000000000000";          // the game was updated since
    TCHECK(!hook::makeEvents(nso, line, {}).ok);
}

void liveTests() {
    using livecheck::State;
    auto& g = fakegame::game();
    g.running = false;
    TCHECK(livecheck::run(g_root).state == State::NoGame);
    startGame(77);
    livecheck::Report r = livecheck::run(g_root);
    TCHECK(r.state == State::NoHook && r.tid == kTid && r.build == g_build64.substr(0, 16));

    const std::string dir = g_root + "/switch/TrophyScout/hooks/" + kId;
    auto info = [&](const std::string& build, const std::string& more) {
        put(dir + "/hook.txt", "build " + build + "\ncounter 0x4000\nbits 0x4008\nby_name 0\n" + more);
    };
    const std::string normal = "hook 0x100 0x14000010 Game.Unlock\nach 0 ACH_ONE\tFirst\nach 9 ACH_TWO\tSecond\n";
    info("FF" + g_build64.substr(2), normal);
    TCHECK(livecheck::run(g_root).state == State::OtherBuild);
    info(g_build64, normal);
    TCHECK(livecheck::run(g_root).state == State::NotInstalled);
    put(g_root + "/atmosphere/exefs_patches/TrophyScout_" + kId + "/" + g_build64 + ".ips", "IPS32");
    TCHECK(livecheck::run(g_root).state == State::NotApplied);
    g.poke32(kMain + 0x100, 0x14000010);
    TCHECK(livecheck::run(g_root).state == State::Waiting);
    g.poke32(kMain + 0x4000, 3);
    TCHECK(livecheck::run(g_root).state == State::NoMatch);
    const u8 two = 2;
    g.poke(kMain + 0x4009, &two, 1);
    r = livecheck::run(g_root);
    TCHECK(r.state == State::Works && r.recorded == 1 && r.total == 2 && r.calls == 3);
    TCHECK(r.seen.size() == 1 && r.seen[0].id == "ach_two" && r.seen[0].name == "Second" && r.seen[0].fresh);   // since the last check
    TCHECK(livecheck::run(g_root).seen[0].fresh);   // nothing more happened: still marked
    const u8 one = 1;
    g.poke(kMain + 0x4008, &one, 1);
    r = livecheck::run(g_root);
    TCHECK(r.seen.size() == 2 && r.seen[0].id == "ach_one" && r.seen[0].fresh && !r.seen[1].fresh);
    g.meta.process_id = 76;   // the game was started again: nothing to compare with
    r = livecheck::run(g_root);
    TCHECK(r.seen.size() == 2 && !r.seen[0].fresh && !r.seen[1].fresh);
    g.meta.process_id = 77;

    // Recording: a snapshot, what always runs, then what only the action ran.
    info(g_build64, "record 1\nhook 0x100 0x14000010 A.Always\nhook 0x104 0x14000011 B.Boss\nhook 0x108 0x14000012 C.Never\n");
    g.poke32(kMain + 0x104, 0x14000011);
    g.poke32(kMain + 0x108, 0x14000012);
    u8 n[3] = {250, 0, 0};
    g.poke(kMain + 0x4008, n, 3);
    r = livecheck::run(g_root);
    TCHECK(r.state == State::Recording && r.step == 1 && r.ran.empty());
    n[0] = 4;   // wrapped: ran 10 times
    g.poke(kMain + 0x4008, n, 3);
    r = livecheck::run(g_root);
    TCHECK(r.step == 2 && r.ran.size() == 1 && r.ran[0].function == "A.Always" && r.ran[0].times == 10);
    n[0] = 9;
    n[1] = 1;
    g.poke(kMain + 0x4008, n, 3);
    r = livecheck::run(g_root);
    TCHECK(r.step == 3 && r.ran.size() == 1 && r.ran[0].function == "B.Boss" && r.ran[0].times == 1 && r.ran[0].address == 0x104);
    g.meta.process_id = 78;   // the game restarted: the snapshots are of another run
    TCHECK(livecheck::run(g_root).step == 1);
}

size_t rowWith(const char* text) {
    const scout::View v = memscreen::view();
    for (size_t i = 0; i < v.rows.size(); ++i) if (v.rows[i].text.find(text) != std::string::npos) return i;
    std::printf("FAIL no row \"%s\" on page %s\n", text, v.page.c_str());
    ++g_fail;
    return 0;
}
void choose(const char* text) {
    memscreen::select(rowWith(text));
    memscreen::update(scout::K_A);
}

void memTests() {
    startGame(90);
    auto& g = fakegame::game();
    g.poke32(kMain + 0x5010, 42);
    g.poke32(kMain + 0x6000, 42);
    g.poke32(kHeap + 0x20, 42);
    memscreen::Host h;
    h.root = g_root;
    h.game_name = [](u64 tid) { return tid == kTid ? std::string("Test Game") : std::string(); };
    h.achievements = [](u64) {
        memsearch::Achievement a;
        a.id = "collector";
        a.name = "Collector";
        a.desc = "Find 50 relics";
        return std::vector<memsearch::Achievement>{a};
    };
    std::string typed = "42";
    h.keyboard = [&](const std::string&, const std::string&, std::string& out, std::string&) { out = typed; return true; };
    std::string why;
    TCHECK(memscreen::open(h, why));
    TCHECK(memscreen::view().page == "menu" && memscreen::view().top[0].find("Test Game") == 0);
    // A value that can't be seen: last in the menu, asked first with "no" selected, and it can be stopped
    const std::string base = g_root + "/switch/TrophyScout/memsearch/", mine = base + selector::titleIdHex(kTid) + "/snap.bin";
    auto exists = [](const std::string& p) { FILE* f = std::fopen(p.c_str(), "rb"); if (f) std::fclose(f); return f != nullptr; };
    auto touchFile = [](const std::string& p) { FILE* f = std::fopen(p.c_str(), "wb"); if (f) std::fclose(f); };
    TCHECK(rowWith("big copy") + 1 == memscreen::view().rows.size());
    choose("big copy");
    TCHECK(memscreen::view().page == "confirm" && memscreen::view().sel == 0 && !exists(mine));
    memscreen::update(scout::K_A);                         // A twice in a row copies nothing
    TCHECK(memscreen::view().page == "menu" && !exists(mine));
    choose("big copy");
    choose("Yes, copy");
    TCHECK(memscreen::view().page == "menu" && exists(mine));
    choose("Refine: unchanged");
    TCHECK(!exists(mine));                                 // the first refine deletes it
    memscreen::close();
    memscreen::Host stop = h;
    stop.progress = [](const std::string&, const std::string&, double) { return false; };
    TCHECK(memscreen::open(stop, why));
    choose("Refine: unchanged");
    TCHECK(memscreen::view().msg.find("Stopped") == 0 && memscreen::view().top[1].find("step 2") != std::string::npos);   // search kept
    choose("big copy");
    choose("Yes, copy");
    TCHECK(memscreen::view().msg.find("Stopped") == 0 && !exists(mine));
    memscreen::close();
    selector::ensureDirectoryRecursive(base + "0100000000000AAA");
    touchFile(base + "0100000000000AAA/snap.bin");         // left by another game, and by a copy cut short
    touchFile(mine);
    TCHECK(memscreen::open(h, why));
    TCHECK(!exists(mine) && !exists(base + "0100000000000AAA/snap.bin"));
    // The picker: a tap picks the digit, Up changes it; the keyboard types the whole number.
    choose("a value I can see");
    scout::View v = memscreen::view();
    TCHECK(v.page == "number" && v.digits == "0000000000" && v.caret == 9);
    memscreen::select(8);
    memscreen::update(scout::K_UP);
    TCHECK(memscreen::view().digits == "0000000010" && memscreen::view().caret == 8);
    memscreen::update(scout::K_Y);
    TCHECK(memscreen::view().digits == "0000000042");
    memscreen::update(scout::K_A);
    TCHECK(memscreen::view().top[1].find("3 candidate(s)") != std::string::npos);
    memscreen::close();   // back to the game, the value changes, TrophyNX is opened again
    g.poke32(kMain + 0x5010, 43);
    TCHECK(memscreen::open(h, why));
    choose("Refine: increased");
    choose("Candidates (1)");
    v = memscreen::view();
    TCHECK(v.page == "cands" && v.rows.size() == 1 && v.rows[0].text == "main+5010" && v.rows[0].value == "was 43, now 43");
    memscreen::update(scout::K_A);
    v = memscreen::view();
    TCHECK(v.page == "achs" && v.rows.size() == 1 && v.rows[0].text == "Collector");
    memscreen::update(scout::K_A);
    v = memscreen::view();
    TCHECK(v.page == "rule" && v.top.back().find("50") != std::string::npos);
    const std::string before = v.rows[0].value;
    memscreen::update(scout::K_A);   // A steps through a line's values, for the touch screen
    TCHECK(memscreen::view().rows[0].value != before);
    memscreen::update(scout::K_LEFT);
    TCHECK(memscreen::view().rows[0].value == before && !memscreen::wroteRule());
    choose("Write the rule");
    TCHECK(memscreen::view().page == "message" && memscreen::wroteRule());
    const std::string list = slurp(g_root + "/switch/TrophyNX/games/" + kId + ".json");
    TCHECK(list.find("\"collector\"") != std::string::npos && list.find("main+5010") != std::string::npos &&
           list.find("trophyscout-memsearch") != std::string::npos);
    memscreen::update(scout::K_A);
    TCHECK(memscreen::update(scout::K_B) == memscreen::Step::Leave);
    memscreen::close();
    g.running = false;
    TCHECK(!memscreen::open(h, why) && !why.empty());
}
} // namespace

int runToolsTests(const std::string& dir) {
    g_root = dir + "/tools_sd";
    TCHECK(selector::ensureDirectoryRecursive(g_root));
    const std::string clean[] = {"/switch/TrophyScout/hooks/", "/switch/TrophyScout/memsearch/"};   // a kept OUT folder
    std::remove((g_root + clean[0] + kId + "/hook.txt").c_str());
    std::remove((g_root + clean[0] + kId + "/record.snap").c_str());
    std::remove((g_root + clean[1] + kId + "/state.txt").c_str());
    std::remove((g_root + "/switch/TrophyNX/games/" + kId + ".json").c_str());
    eventsTests();
    recordedAddress(tinyMain(g_root + "/main.nso"));
    liveTests();
    memTests();
    if (!g_fail) std::printf("tools: all checks passed\n");
    return g_fail;
}
