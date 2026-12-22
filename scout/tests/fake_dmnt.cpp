#include "fake_dmnt.h"

#include "../source/tnxport.h"

#include <cstring>

namespace fakegame {
Game& game() {
    static Game g;
    return g;
}
void Game::poke(u64 a, const void* data, size_t n) {
    for (auto& r : regions) {
        if (a >= r.base && a + n <= r.base + r.bytes.size()) std::memcpy(&r.bytes[a - r.base], data, n);
    }
}
} // namespace fakegame

namespace dmnt {

Open open(CheatProcessMetadata& meta) {
    if (!fakegame::game().running) return Open::NoGame;
    meta = fakegame::game().meta;
    return Open::Ok;
}
void close() {}

Result readMemory(u64 a, void* out, size_t n) {
    for (const auto& r : fakegame::game().regions) {
        if (a >= r.base && a + n <= r.base + r.bytes.size()) {
            std::memcpy(out, &r.bytes[a - r.base], n);
            return 0;
        }
    }
    return 0xD401;
}

Result queryMemory(u64 a, MemInfo& out) {   // regions in address order; what is between them is free
    out = {};
    u64 at = 0;
    for (const auto& r : fakegame::game().regions) {
        if (a < r.base) {
            out.addr = at;
            out.size = r.base - at;
            return 0;
        }
        at = r.base + r.bytes.size();
        if (a < at) {
            out.addr = r.base;
            out.size = r.bytes.size();
            out.type = 4;
            out.perm = 3;
            return 0;
        }
    }
    return 0xD401;
}

std::vector<Range> dataRegions(const CheatProcessMetadata&) {
    std::vector<Range> out;
    for (const auto& r : fakegame::game().regions) out.push_back({r.base, r.bytes.size(), r.kind});
    return out;
}

} // namespace dmnt

namespace tnxport {
State probe(Result* rc) {
    if (rc) *rc = 0;
    return State::Listening;
}
std::string line(State, Result, bool) { return "Live module: TrophyNX is listening (tnx:hook)."; }
} // namespace tnxport
