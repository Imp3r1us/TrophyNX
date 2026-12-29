#pragma once

// Searches a game's readable scripts (Lua, JavaScript, Ren'Py, GDScript...) for its own achievement code: switches that
// turn achievements off ("F_NO_ACHIEVEMENTS = true"), and the functions that unlock one, with the ids they are given.
// It only reports: a person checks a find before it becomes a "script_hook" recipe (../../docs/custom-achievements.md).
// Portable: tests/scriptscan_test.cpp.
#include "gamefiles.h"

#include <functional>
#include <string>
#include <vector>

namespace scriptscan {

inline constexpr u64 kMaxFile = 4ull * 1024 * 1024;     // as much as a script hook can replace
inline constexpr u64 kMaxTotal = 64ull * 1024 * 1024;

struct Switch {
    std::string path;        // in the romfs, "/globals.lua"
    u32 line = 0;
    std::string find, put;   // the text as it is, and with the other value
    bool off = false;        // achievements are off with this value
    size_t times = 0;        // how often `find` is in the file: a recipe needs exactly 1
};

struct Function {
    std::string name;        // "unlock_achievement", "achievement.grant"
    std::string where;       // "/functions/common_events.lua:1712": its definition, else its first call
    bool defined = false;
    size_t calls = 0;
    // Godot: calls the scripts skip on Switch ("if Utils.on_nintendo: also_unlock = false"), and calls in another store's
    // file (steam.gd, epic.gd).
    size_t off_calls = 0, other_calls = 0;
    std::string off_where;   // "/boot.hvp/challenge_service.gd:517": what skips the first one
};

struct Finds {
    size_t files = 0;        // readable scripts searched
    size_t compiled = 0;     // scripts nobody can read as text (bytecode, .rpyc, .gdc...)
    size_t packed = 0;       // archives that hold scripts (.love, .rpa), not opened
    size_t skipped = 0;      // too big, unreadable or over the total
    std::vector<Switch> switches;       // the ones that are off first
    std::vector<Function> functions;    // most called first
    std::vector<std::string> ids;       // text ids given to them

    size_t off() const;
    bool found() const { return !switches.empty() || !functions.empty(); }
};

// take: asks for that many bytes of the caller's reading budget.
Finds scan(const GameFiles& gf, const std::function<bool(u64)>& take,
            const std::function<void(double progress_01, const std::string& what)>& progress = nullptr);

// The game's scripts never reach its engine's unlock on Switch, so a hook there would never run: why, in English. Empty when
// they may, or when that can't be told.
std::string neverUnlocks(const Finds& r);

// LZO1X, the compression of Seaven Studio's .hvp archives (its Godot ports). False unless it gives exactly `size` bytes.
bool unpackLzo(const std::string& in, size_t size, std::string& out);

// One file's text (exposed for the tests).
void scanText(const std::string& path, const std::string& text, Finds& out);

// The result in plain English, for the report, the log and Tools > Last analysis. Empty without scripts.
std::vector<std::string> describe(const Finds& r);

} // namespace scriptscan
