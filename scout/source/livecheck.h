#pragma once

// "Check the running game": reads an installed hook's memory in the running game through Atmosphere's cheat service
// (dmnt:cht), with TrophyNX opened from the album while the game is suspended. Is the patch applied, how often did
// the hooked methods run, which achievements were recorded; for a recording hook, which functions ran since the last
// check. It also copies a Unity game's metadata from memory, once per version of the game. No screen code, and standard
// types only: the app includes this header.
#include <cstdint>
#include <string>
#include <vector>

namespace livecheck {

enum class State {
    NoService,      // dmnt:cht isn't there
    NoGame, NoDetails,
    NoHook,         // none made for this game
    OtherBuild,     // made for another version of the game
    NotInstalled,
    NotApplied,     // installed, but not in the running game: it must be restarted
    Waiting,        // applied, nothing ran yet
    Works,          // achievements (or probes) recorded
    NoMatch,        // the methods ran, nothing in the list matched
    Recording,      // a recording hook: step and ran
};

struct Ran {
    std::string function;
    int times = 0;     // since the last check, mod 256
    uint64_t address = 0;   // in main
};

// An achievement the hook recorded since the game started.
struct Seen {
    std::string id;        // as in TrophyNX's list
    std::string name;      // "" when no list names it
    bool fresh = false;    // it wasn't there at an earlier check of this run of the game
};

struct Report {
    State state = State::NoGame;
    uint64_t tid = 0;
    std::string build;            // 16 hex digits
    bool new_metadata = false;    // Unity metadata was just copied: the next analysis is better
    int recorded = 0, total = 0;
    uint32_t calls = 0;
    // Recording: 1 = first snapshot, 2 = the second one (ran: everything since the first), 3 = what always runs is known
    // and left out of ran.
    int step = 0;
    std::vector<Ran> ran;
    std::vector<Seen> seen;           // the fresh ones first, then those without a name
    std::vector<std::string> lines;   // details, in English
};

Report run(const std::string& root = "sdmc:");

} // namespace livecheck
