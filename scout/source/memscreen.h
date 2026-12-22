#pragma once

// The memory search (the game running, TrophyNX opened from the album over it): memsearch's searches, refinements,
// pointer paths and TrophyNX rules as pages of rows moved with a few keys. No screen code: the app draws view() and
// passes the buttons to update(). Portable: the tests drive it with a made-up game (tests/fake_dmnt.cpp).
#include "memsearch.h"
#include "toolview.h"
#include "types.h"

#include <functional>
#include <string>
#include <vector>

namespace memscreen {

struct Host {
    std::string root = "sdmc:";   // the SD card: everything is read and written under <root>/switch/
    std::function<std::string(u64 tid)> game_name;
    // The achievements the app shows for the game (a rule can be for any of them); the files' own ones are added.
    std::function<std::vector<memsearch::Achievement>(u64 tid)> achievements;
    std::function<bool(const std::string& title, const std::string& initial, std::string& out, std::string& why)> keyboard;
    std::function<bool(const std::string& what, const std::string& detail, double done_01)> progress;   // called often; false: stop
};

// Attaches to the running game and loads its search from the SD card. False (why) without a game or dmnt:cht.
bool open(const Host& host, std::string& why);

enum class Step { Stay, Redraw, Leave };
Step update(u32 keys);   // scout::Key bits
void select(size_t row); // a tap on a row
scout::View view();
bool wroteRule();        // the game's list changed since open()
void close();

} // namespace memscreen
