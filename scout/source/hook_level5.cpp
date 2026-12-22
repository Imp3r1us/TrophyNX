// Level-5's 32-bit engine: the PlayStation version's trophy conditions (rules and A32 code in level5.cpp).
#include "hook_internal.h"

namespace hook {

// ---- Level-5 (AArch32): RequestCheckTrophy puts the PlayStation version's trophy conditions back ----------------

// Where a name's C string sits in .rodata (preceded by a 0), every copy.
static std::vector<u64> cstrings(const Image& img, const std::string& name) {
    std::vector<u64> out;
    const u64 lo = img.ro_off, hi = std::min<u64>(img.ro_off + img.ro_size, img.mem.size());
    const std::string z = name + std::string(1, '\0');
    for (u64 a = lo; a + z.size() <= hi; ++a) {
        if (img.mem[a] == static_cast<u8>(z[0]) && (a == 0 || img.mem[a - 1] == 0) && std::memcmp(&img.mem[a], z.data(), z.size()) == 0) {
            out.push_back(a);
        }
    }
    return out;
}

static bool inText32(const Image& img, u32 v) { return v >= img.text_off && v < img.text_off + img.text_size && (v & 3) == 0; }

// A function in the engine's tables: {name, 0, handler} (expression functions) or {name hash, name, handler}
// (script commands). 0 if missing or ambiguous.
static u32 level5Function(const Image& img, const std::string& name, bool command, std::string& why) {
    const std::vector<u64> names = cstrings(img, name);
    std::set<u32> found;
    const u64 lo = img.ro_off, hi = img.mem.size();
    for (u64 a = lo + 4; a + 12 <= hi; a += 4) {
        const u32 w = img.rd32(a);
        if (std::find(names.begin(), names.end(), static_cast<u64>(w)) == names.end()) continue;
        if (command) {
            if (img.rd32(a - 4) == level5::nameHash(name) && inText32(img, img.rd32(a + 4))) found.insert(img.rd32(a + 4));
        } else if (img.rd32(a + 4) == 0 && inText32(img, img.rd32(a + 8))) {
            found.insert(img.rd32(a + 8));
        }
    }
    if (found.size() == 1) return *found.begin();
    why = found.empty() ? name + " isn't in main's " + (command ? "script command" : "expression function") + " table"
                        : name + " has " + std::to_string(found.size()) + " handlers";
    return 0;
}

Result makeLevel5(const std::string& main_nso, const std::string& tid) {
    Result r;
    r.engine = "level5";
    const std::string text = level5::builtinRules(tid);
    if (text.empty()) {
        r.why = "no Level-5 trophy rules for this title";
        return r;
    }
    std::vector<level5::Rule> rules;
    if (!level5::parseRules(text, rules, r.why)) {
        r.why = "Level-5 rules: " + r.why;
        return r;
    }
    Image img;
    if (!loadImage(main_nso, img, r.why, true)) return r;
    if (!img.aarch32) {
        r.why = "the Level-5 trophy hook is for 32-bit mains";
        return r;
    }
    if (!buildId(img, r)) return r;
    std::string why;
    const u32 entry = level5Function(img, "RequestCheckTrophy", true, why);
    if (!entry) {
        r.why = why;
        return r;
    }
    addCheck(r, "trophy command", true, "RequestCheckTrophy's handler at main+" + hexOf(entry));
    level5::Table table;
    std::map<std::string, u32> handlers;
    std::string missing;
    const bool built = level5::buildTable(rules, [&](const std::string& f) -> u32 {
        auto it = handlers.find(f);
        if (it != handlers.end()) return it->second;
        std::string w;
        const u32 h = level5Function(img, f, false, w);
        if (!h && missing.empty()) missing = w;
        handlers[f] = h;
        return h;
    }, table, why);
    if (!built) {
        r.why = missing.empty() ? why : missing;
        addCheck(r, "condition functions", false, r.why);
        return r;
    }
    addCheck(r, "condition functions", true, std::to_string(table.handlers.size()) + " found in the expression table");
    // Where it runs: RequestCheckTrophy (the PlayStation scripts' trophy check; the Switch scripts may never call
    // it), and the condition functions themselves, which the game's own event and quest conditions call. Entries
    // whose first instruction can't be moved are left out.
    // Condition functions first: RequestCheckTrophy (never called by Ni no Kuni's Switch scripts) goes when room is short.
    std::vector<std::pair<std::string, u32>> places;
    for (size_t k = 0; k < table.handlers.size(); ++k) places.emplace_back(table.names[k], table.handlers[k]);
    places.emplace_back("RequestCheckTrophy", entry);
    std::vector<level5::Entry> entries;
    std::vector<std::string> entry_names;
    for (const auto& pl : places) {
        const u32 first = img.rd32(pl.second);
        if (level5::armPcRelative(first) || (first >> 28) != 0xE) {
            r.log.push_back(pl.first + ": first instruction " + hexOf(first) + " can't be moved, not hooked");
            continue;
        }
        u32 fn = 0xFF;
        for (size_t k = 0; k < table.handlers.size(); ++k) {
            if (table.handlers[k] == pl.second) fn = static_cast<u32>(k);
        }
        entries.push_back(level5::Entry{pl.second, first, fn});
        entry_names.push_back(pl.first);
    }
    if (entries.empty()) {
        r.why = "no entry point whose first instruction can be moved";
        addCheck(r, "first instruction", false, r.why);
        return r;
    }
    const u64 nbits = static_cast<u64>(table.max_bit) + 1;
    const RamPlan ram = planRam(img.end, img.mapped, false, nbits + 128);   // + busy, last tick, seen
    r.counter = ram.counter;
    r.bits = ram.bits;
    const u64 state = (r.bits + (nbits + 7) / 8 + 3) & ~3ull;
    if (!ramCheck(r, img.mapped, nbits + 128, false)) {
        r.why = "no free memory after .bss for the bit array";
        return r;
    }
    const std::vector<Region> regions = codeRegions(img, std::vector<GmFunc>(), 0x800, r.log);
    const u64 room = regions.empty() ? 0 : regions[0].hi - regions[0].lo;
    level5::Cave cave;
    while (!entries.empty()) {
        cave = level5::caveCode(regions.empty() ? 0 : regions[0].lo, r.counter, r.bits, state, table, entries);
        if (!cave.bytes.empty() && cave.bytes.size() <= room) break;
        r.log.push_back(entry_names.back() + ": no room left after .text, not hooked");
        entries.pop_back();
        entry_names.pop_back();
    }
    if (entries.empty()) {
        r.why = "no free space after .text for the hook code (" + std::to_string(room) + " bytes there)";
        addCheck(r, "code room", false, r.why);
        return r;
    }
    const u64 at = regions[0].lo;
    addCheck(r, "code room", true, std::to_string(cave.bytes.size()) + " of " + std::to_string(room) + " bytes after .text");
    const char magic[] = "IPS32";
    r.ips.assign(magic, magic + 5);
    for (size_t o = 0; o < cave.bytes.size(); o += 0x8000) {
        ipsRecord(r.ips, at + o, std::vector<u8>(cave.bytes.begin() + static_cast<long>(o),
                                                 cave.bytes.begin() + static_cast<long>(std::min(cave.bytes.size(), o + 0x8000))));
    }
    for (size_t k = 0; k < entries.size(); ++k) {
        std::vector<u8> branch;
        put32(branch, level5::armB(entries[k].address, cave.stubs[k]));
        ipsRecord(r.ips, entries[k].address, branch);
        Target t;
        t.method = entry_names[k] == "RequestCheckTrophy"
                       ? "RequestCheckTrophy (Level-5 script command): checks the PlayStation version's trophy conditions"
                       : entry_names[k] + " (Level-5 condition function): checks them, at most every 2 s, with the functions the game already called";
        t.address = entries[k].address;
        t.first_instruction = entries[k].first;
        t.cave = cave.stubs[k];
        r.hooks.push_back(t);
    }
    const char eof[] = "EEOF";
    r.ips.insert(r.ips.end(), eof, eof + 4);
    r.enum_name = "numbers (Sony trophy id, Level-5 trophy_config)";
    for (const auto& rule : rules) {
        char b[24];
        std::snprintf(b, sizeof(b), "TROPHY_%d", rule.trophy);
        r.achievements.push_back(Achievement{b, rule.trophy, "", "", false});
    }
    r.log.push_back("32-bit main: " + std::to_string(rules.size()) + " trophy conditions (" + std::to_string(table.count) +
                    " terms, " + std::to_string(table.handlers.size()) + " game functions) checked from " +
                    std::to_string(entries.size()) + " entry point(s), at most every 2 s; counter at main+" + hexOf(r.counter) +
                    ", bits at main+" + hexOf(r.bits) + ", gate at main+" + hexOf(state));
    r.ok = true;
    return r;
}

// The 32-bit patch's structure: every record in the code pages, the entry's b to the cave, the cave's b back.
void verifyLevel5(const Image& img, const Result& r, std::vector<std::string>& problems) {
    const u64 code_end = std::min<u64>((img.text_off + img.text_size + 0xFFF) & ~0xFFFull, img.ro_off);
    std::vector<u8> code(img.mem.begin(), img.mem.begin() + static_cast<long>(std::min<u64>(code_end, img.mem.size())));
    code.resize(static_cast<size_t>(code_end), 0);
    size_t p = 5;
    if (r.ips.size() < 9 || std::memcmp(r.ips.data(), "IPS32", 5) != 0) {
        problems.push_back("not an IPS32 patch");
        return;
    }
    while (true) {
        if (p + 4 > r.ips.size()) {
            problems.push_back("IPS without its end");
            return;
        }
        if (std::memcmp(&r.ips[p], "EEOF", 4) == 0) break;
        if (p + 6 > r.ips.size()) {
            problems.push_back("IPS record past the end");
            return;
        }
        const u64 off = (static_cast<u64>(r.ips[p]) << 24 | static_cast<u64>(r.ips[p + 1]) << 16 |
                         static_cast<u64>(r.ips[p + 2]) << 8 | r.ips[p + 3]) - 0x100;
        const size_t n = static_cast<size_t>(r.ips[p + 4]) << 8 | r.ips[p + 5];
        if (p + 6 + n > r.ips.size()) {
            problems.push_back("IPS record past the end");
            return;
        }
        if (off + n > code_end) {
            problems.push_back("record at " + hexOf(off) + " outside the code pages");
            return;
        }
        std::memcpy(&code[static_cast<size_t>(off)], &r.ips[p + 6], n);
        p += 6 + n;
    }
    auto word = [&](u64 a) {
        u32 w = 0;
        if (a + 4 <= code.size()) std::memcpy(&w, &code[static_cast<size_t>(a)], 4);
        return w;
    };
    for (const auto& h : r.hooks) {
        const u32 w = word(h.address);
        if (!level5::armIsB(w) || level5::armBTarget(w, h.address) != h.cave) {
            problems.push_back("the entry at " + hexOf(h.address) + " doesn't branch to its stub");
            continue;
        }
        if (img.rd32(h.address) != h.first_instruction) problems.push_back("the entry's instruction isn't the one the stub replays");
        // The stub: push {r12, lr}; mov r12, #fn; bl check; pop {r12, lr}; <first>; b entry + 4.
        const u32 bl = word(h.cave + 8);
        if (word(h.cave) != 0xE92D5000u || (word(h.cave + 4) & 0xFFFFFF00u) != 0xE3A0C000u ||
            (bl & 0xFF000000u) != 0xEB000000u || word(h.cave + 12) != 0xE8BD5000u ||
            word(h.cave + 16) != h.first_instruction || !level5::armIsB(word(h.cave + 20)) ||
            level5::armBTarget(word(h.cave + 20), h.cave + 20) != h.address + 4) {
            problems.push_back("the stub at " + hexOf(h.cave) + " doesn't replay the first instruction and branch back");
            continue;
        }
        const u64 check = level5::armBTarget(bl, h.cave + 8);
        if (check >= code_end || word(check) != 0xE92D5FFFu) problems.push_back("the stub's check routine isn't saved registers first");
    }
    u64 top = 0;
    for (const auto& a : r.achievements) top = std::max<u64>(top, static_cast<u64>(a.value));
    if (!r.bits || ((r.bits + (top + 1 + 7) / 8 + 3) & ~3ull) + 12 > img.mapped || r.counter < img.end) {
        problems.push_back("bit array or gate outside the free memory after .bss");
    }
}

} // namespace hook
