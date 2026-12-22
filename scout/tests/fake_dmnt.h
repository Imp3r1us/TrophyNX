#pragma once
// A made-up running game behind dmnt.h, for the tests and the app's PC build.
#include "../source/dmnt.h"

#include <map>

namespace fakegame {
struct Region { u64 base = 0; std::vector<u8> bytes; int kind = 0; };
struct Game {
    bool running = false;
    dmnt::CheatProcessMetadata meta = {};
    std::vector<Region> regions;
    void poke(u64 address, const void* data, size_t n);
    void poke32(u64 address, u32 v) { poke(address, &v, 4); }
};
Game& game();
} // namespace fakegame
