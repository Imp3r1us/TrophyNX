// Host test of include/patchcheck.h: is the installed TrophyScout patch for the running game version, and the
// "already told" list (one warning per game version).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_patchcheck.cpp -o /tmp/test_patchcheck
#include "patchcheck.h"
#include <cstdio>

static int fails = 0;
static void ok(bool c, const char* m) {
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", m);
}

int main() {
    using patchcheck::State;
    const uint64_t tid = 0x01001A500E8B4000ULL;
    const std::string build = "A5700DCF22A5234A";   // mem::buildHex: the first 8 bytes, upper case
    const std::string full = "a5700dcf22a5234a1b2c3d4e5f60718293a4b5c6000000000000000000000000.ips";

    auto dirs = patchcheck::patchDirs(tid);
    ok(dirs.size() == 2 && dirs[0] == "atmosphere/exefs_patches/TrophyScout_01001A500E8B4000" &&
           dirs[1] == "atmosphere/exefs_patches/GameUnlockNX_01001A500E8B4000", "the two folders TrophyScout writes");

    ok(patchcheck::check({}, build) == State::None, "no patch: nothing to say");
    ok(patchcheck::check({"README.txt", "notes"}, build) == State::None, "no .ips file: nothing to say");
    ok(patchcheck::check({full}, build) == State::Current, "the patch is for this version (any case, full build id)");
    ok(patchcheck::check({"A5700DCF22A5234A.IPS"}, build) == State::Current, "a 16-digit name and .IPS count too");
    ok(patchcheck::check({"0011223344556677.ips"}, build) == State::Stale, "only an older version's patch: stale");
    ok(patchcheck::check({"0011223344556677.ips", full}, build) == State::Current, "old and new patches: current");
    ok(patchcheck::check({"short.ips"}, build) == State::None, "a name too short to be a build id is ignored");
    ok(patchcheck::check({"0011223344556677.ips"}, "") == State::None, "unknown running build: never warn");

    std::string list;
    ok(!patchcheck::warned(list, tid, build), "nothing warned yet");
    list = patchcheck::update(list, tid, build, true);
    ok(list == "01001A500E8B4000 A5700DCF22A5234A\n" && patchcheck::warned(list, tid, build), "warned once for this version");
    ok(!patchcheck::warned(list, tid, "0011223344556677"), "another version of the game warns again");
    list = patchcheck::update("0100000000010000 1111111111111111\r\n" + list, tid, "0011223344556677", true);
    ok(list == "0100000000010000 1111111111111111\n01001A500E8B4000 0011223344556677\n",
       "one line per game: the newer version replaces the older one, other games and CRLF kept");
    list = patchcheck::update(list, tid, build, false);
    ok(list == "0100000000010000 1111111111111111\n", "patch current again: the game's line is removed");
    ok(patchcheck::warned("01001A500E8B4000 a5700dcf22a5234a\n", tid, build) == false &&
           patchcheck::warned("01001A500E8B4000 A5700DCF22A5234A  \r\n", tid, build),
       "lines are matched as written by update() (upper case), trailing spaces and CR ignored");

    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
