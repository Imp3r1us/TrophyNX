// GameMaker: compiled scripts (YYC) and the bytecode runner.
#include "hook_internal.h"

namespace hook {

// GameMaker's function table, sorted by code (one entry per address: identical functions can be merged).
std::vector<GmFunc> gmTable(const Image& img) {
    const Relocs rel(img);
    const u64 text_end = img.text_off + img.text_size;
    std::vector<GmFunc> table;
    for (const auto& x : img.relative) {
        if (x.second < img.ro_off || x.second + 4 > img.ro_off + img.ro_size) continue;
        if (std::memcmp(&img.mem[x.second], "gml_", 4) != 0) continue;
        const u64 code = rel.at(x.first + 8);
        if (code <= img.text_off || code >= text_end) continue;   // .text starts at 0: 0 is no code
        table.push_back(GmFunc{cstrAt(img, x.second, 256), code});
    }
    std::sort(table.begin(), table.end(), [](const GmFunc& a, const GmFunc& b) {
        return a.code != b.code ? a.code < b.code : a.name < b.name;
    });
    table.erase(std::unique(table.begin(), table.end(), [](const GmFunc& a, const GmFunc& b) { return a.code == b.code; }),
                table.end());
    return table;
}

// GameMaker (YYC) script called with a string: gml_Script_x(self, other, result, argc, args), args[0] an RValue
// {RefString* at +0, kind at +12 (low 24 bits, 1 = string)}, RefString {const char* at +0}. FNV-1a over the bytes.
std::vector<u32> gmStringCaveCode(u64 cave, u64 counter, u64 bits, const std::vector<u32>& table, u32 displaced, u64 back,
                                  u64 report, const GmVmCall* vm) {
    std::vector<u32> c;
    const u32 bits_off = static_cast<u32>(bits - counter);   // 8
    auto at = [&]() { return static_cast<s64>(c.size()); };
    auto imm19 = [](s64 words) { return (static_cast<u32>(words) & 0x7FFFF) << 5; };
    std::vector<s64> to_done;   // branches to patch to "done"
    if (vm) {   // the runner's script entry runs every script: only scripts[index] goes on
        const s64 gpage = static_cast<s64>((vm->got & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
        c.push_back(0x90000000u | ((static_cast<u32>(gpage) & 3) << 29) | (((static_cast<u32>(gpage) >> 2) & 0x7FFFF) << 5) | 9);   // adrp x9, got
        c.push_back(0xF9400000u | (static_cast<u32>((vm->got & 0xFFF) / 8) << 10) | (9 << 5) | 9);   // ldr  x9, [x9, :lo12:got]
        to_done.push_back(at());
        c.push_back(0xB4000000u | 9);                                                    // cbz  x9, done
        c.push_back(0xF9400000u | ((vm->array_off / 8) << 10) | (9 << 5) | 9);          // ldr  x9, [x9, #array_off]
        to_done.push_back(at());
        c.push_back(0xB4000000u | 9);                                                    // cbz  x9, done
        if (vm->index * 8ull <= 32760) {
            c.push_back(0xF9400000u | (vm->index << 10) | (9 << 5) | 9);                // ldr  x9, [x9, #index * 8]
        } else {
            c.push_back(0x52800000u | ((vm->index & 0xFFFF) << 5) | 10);                 // mov  w10, #index
            c.push_back(0xF8605800u | (10 << 16) | (9 << 5) | 9);                        // ldr  x9, [x9, w10, uxtw #3]
        }
        c.push_back(0xEB000000u | (0 << 16) | (9 << 5) | 31);                           // cmp  x9, x0
        to_done.push_back(at());
        c.push_back(0x54000001u);                                                        // b.ne done
    }
    // adrp's page is relative to its own address: after the VM check it isn't the cave's first instruction, and
    // the cave's page may end in between (0.16.10 used the cave's page: a cave near a page end counted elsewhere).
    const s64 page = static_cast<s64>((counter & ~0xFFFull) - ((cave + c.size() * 4) & ~0xFFFull)) >> 12;
    c.push_back(0x90000000u | ((static_cast<u32>(page) & 3) << 29) | (((static_cast<u32>(page) >> 2) & 0x7FFFF) << 5) | 9);   // adrp x9, counter
    c.push_back(0x91000000u | (static_cast<u32>(counter & 0xFFF) << 10) | (9 << 5) | 9);  // add  x9, x9, :lo12:counter
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000400u | (10 << 5) | 10);                                           // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    to_done.push_back(at());
    c.push_back(0x34000000u | (vm ? 1u : 3u));                                           // cbz  w3 (VM: w1), done (argc)
    c.push_back(vm ? 0xAA0003E0u | (2 << 16) | 11                                        // VM:  mov x11, x2 (&args[0])
                   : 0xF9400000u | (4 << 5) | 11);                                       // YYC: ldr x11, [x4] (args[0])
    to_done.push_back(at());
    c.push_back(0xB4000000u | 11);                                                       // cbz  x11, done
    c.push_back(0xB9400000u | (3 << 10) | (11 << 5) | 10);                               // ldr  w10, [x11, #12] (kind)
    c.push_back(0x12000000u | (23 << 10) | (10 << 5) | 10);                              // and  w10, w10, #0xffffff
    c.push_back(0x71000400u | (10 << 5) | 31);                                           // cmp  w10, #1 (string)
    to_done.push_back(at());
    c.push_back(0x54000001u);                                                            // b.ne done
    c.push_back(0xF9400000u | (11 << 5) | 11);                                           // ldr  x11, [x11] (RefString*)
    to_done.push_back(at());
    c.push_back(0xB4000000u | 11);                                                       // cbz  x11, done
    c.push_back(0xF9400000u | (11 << 5) | 11);                                           // ldr  x11, [x11] (const char*)
    to_done.push_back(at());
    c.push_back(0xB4000000u | 11);                                                       // cbz  x11, done
    c.push_back(0x52800000u | (0x9DC5 << 5) | 12);                                      // mov  w12, #0x9dc5
    c.push_back(0x72A00000u | (0x811C << 5) | 12);                                      // movk w12, #0x811c, lsl #16
    c.push_back(0x52800000u | (0x0193 << 5) | 13);                                      // mov  w13, #0x193
    c.push_back(0x72A00000u | (0x0100 << 5) | 13);                                      // movk w13, #0x100, lsl #16
    const s64 loop = at();
    c.push_back(0x38400400u | (1 << 12) | (11 << 5) | 14);                               // loop: ldrb w14, [x11], #1
    const s64 cbz_end = at();
    c.push_back(0);                                                                      // cbz  w14, hashed
    c.push_back(0x4A000000u | (14 << 16) | (12 << 5) | 12);                              // eor  w12, w12, w14
    c.push_back(0x1B000000u | (13 << 16) | (31 << 10) | (12 << 5) | 12);                 // mul  w12, w12, w13
    c.push_back(0x14000000u | (static_cast<u32>(loop - at()) & 0x3FFFFFFu));             // b    loop
    const s64 hashed = at();
    c[static_cast<size_t>(cbz_end)] = 0x34000000u | imm19(hashed - cbz_end) | 14;
    if (bits_off >= 8) c.push_back(0xB9000000u | (1 << 10) | (9 << 5) | 12);            // str  w12, [x9, #4]
    const s64 adr = at();
    c.push_back(0);                                                                      // adr  x11, table
    c.push_back(0x52800000u | 10);                                                       // mov  w10, #0
    const s64 find = at();
    c.push_back(0x71000000u | (static_cast<u32>(table.size()) << 10) | (10 << 5) | 31);  // find: cmp w10, #N
    to_done.push_back(at());
    c.push_back(0x54000002u);                                                            // b.hs done
    c.push_back(0xB8605800u | (10 << 16) | (11 << 5) | 14);                              // ldr  w14, [x11, w10, uxtw #2]
    c.push_back(0x6B000000u | (12 << 16) | (14 << 5) | 31);                              // cmp  w14, w12
    c.push_back(0x54000000u | imm19(3));                                                 // b.eq found
    c.push_back(0x11000400u | (10 << 5) | 10);                                           // add  w10, w10, #1
    c.push_back(0x14000000u | (static_cast<u32>(find - at()) & 0x3FFFFFFu));             // b    find
    c.push_back(0x53037C00u | (10 << 5) | 13);                                           // found: lsr w13, w10, #3
    c.push_back(0x8B000000u | (13 << 16) | (9 << 5) | 9);                                // add  x9, x9, x13
    c.push_back(0x39400000u | (bits_off << 10) | (9 << 5) | 14);                         // ldrb w14, [x9, #8]
    c.push_back(0x12000800u | (10 << 5) | 15);                                           // and  w15, w10, #7
    c.push_back(0x52800000u | (1 << 5) | 13);                                            // mov  w13, #1
    c.push_back(0x1AC02000u | (15 << 16) | (13 << 5) | 13);                              // lsl  w13, w13, w15
    if (report) c.push_back(tstMask(14));                                                // tst  w14, w13
    c.push_back(0x2A000000u | (13 << 16) | (14 << 5) | 14);                              // orr  w14, w14, w13
    c.push_back(0x39000000u | (bits_off << 10) | (9 << 5) | 14);                         // strb w14, [x9, #8]
    appendReport(c, cave, report, bits_off);
    const s64 done = at();
    for (s64 b : to_done) c[static_cast<size_t>(b)] |= imm19(done - b);
    appendMoved(c, cave, displaced, back - 4, back);                                 // the moved instruction, b back
    if (c.size() % 2) c.push_back(0xD503201Fu);                                          // nop: table 8-aligned
    const s64 table_at = at();
    const s64 off = (table_at - adr) * 4;
    c[static_cast<size_t>(adr)] = 0x10000000u | ((static_cast<u32>(off) & 3) << 29) | (((static_cast<u32>(off) >> 2) & 0x7FFFF) << 5) | 11;
    for (u32 h : table) c.push_back(h);
    return c;
}

u32 bytesHash(const std::string& s) {
    u32 h = 0x811C9DC5u;
    for (unsigned char ch : s) h = (h ^ ch) * 0x01000193u;
    return h;
}

static bool adrpAt(const Image& img, u64 a, u32& reg, u64& page) {
    const u32 w = img.rd32(a);
    if ((w & 0x9F000000u) != 0x90000000u) return false;
    reg = w & 31;
    s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
    if (imm & (1 << 20)) imm -= 1 << 21;
    page = static_cast<u64>(static_cast<s64>(a & ~0xFFFull) + (imm << 12));
    return true;
}

// YoYo's Script_Data(index): a short leaf ending "adrp xB; ldr xB, [xB, :got:]; ldr xA, [xB, #off];
// ldr x0, [xA, wI, sxtw #3]; ret" (after a bounds check; uxtw when the compiler knows the index isn't negative). Gives the GOT slot and the array's offset.
static bool scriptDataShape(const Image& img, u64 f, u64& got, u32& array_off) {
    for (u64 a = f + 12; a < f + 4 * 24; a += 4) {
        const u32 w = img.rd32(a);
        if (w == 0xD65F03C0u) return false;   // ret before the load
        if ((w & 0xFFE07C1Fu) != 0xF8605800u) continue;   // ldr x0, [xN, wM, sxtw / uxtw #3]
        const u32 n = (w >> 5) & 31;
        const u32 p = img.rd32(a - 4), q = img.rd32(a - 8);
        if ((p & 0xFFC00000u) != 0xF9400000u || (p & 31) != n) return false;   // ldr xN, [xB, #off]
        const u32 b = (p >> 5) & 31;
        if ((q & 0xFFC00000u) != 0xF9400000u || (q & 31) != b || ((q >> 5) & 31) != b) return false;   // ldr xB, [xB, #lo]
        u32 reg = 0;
        u64 page = 0;
        if (!adrpAt(img, a - 12, reg, page) || reg != b) return false;
        if (img.rd32(a + 4) != 0xD65F03C0u) return false;
        got = page + ((q >> 10) & 0xFFF) * 8;
        array_off = ((p >> 10) & 0xFFF) * 8;
        return got >= img.data_off && got + 8 <= img.end;
    }
    return false;
}

static bool gmVmRunnerIn(const Image& img, GmVmRunner& out, std::string& why) {
    static const char kDoCall[] = "DoCall :: Execution Engine type error";
    u64 str = 0;
    for (u64 a = img.ro_off; a + sizeof(kDoCall) <= img.ro_off + img.ro_size; ++a) {
        if (img.mem[a] == 'D' && std::memcmp(&img.mem[a], kDoCall, sizeof(kDoCall)) == 0) {
            str = a;
            break;
        }
    }
    if (!str) {
        why = "no YoYo VM interpreter in main (no DoCall message)";
        return false;
    }
    const u64 text_end = img.text_off + img.text_size;
    std::vector<u64> refs;   // adrp + add of the message
    for (u64 a = img.text_off; a + 8 <= text_end; a += 4) {
        u32 reg = 0;
        u64 page = 0;
        if (!adrpAt(img, a, reg, page) || page != (str & ~0xFFFull)) continue;
        for (u64 b = a + 4; b < a + 32 && b < text_end; b += 4) {
            const u32 w = img.rd32(b);
            if ((w & 0xFF800000u) == 0x91000000u && ((w >> 5) & 31) == reg && ((w >> 10) & 0xFFF) == (str & 0xFFF)) {
                refs.push_back(a);
                break;
            }
        }
    }
    // Near DoCall's message: bl Script_Data, then (no other call) a tail call b T: the script entry.
    std::vector<u64> entries;
    for (u64 r : refs) {
        const u64 lo = r > img.text_off + 0x1000 ? r - 0x1000 : img.text_off, hi = std::min(text_end, r + 0x1000);
        for (u64 a = lo; a + 4 <= hi; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0xFC000000u) != 0x94000000u) continue;
            const u64 f = a + static_cast<u64>(branchOffset(w));
            u64 got = 0;
            u32 off = 0;
            if (f >= text_end || !scriptDataShape(img, f, got, off)) continue;
            for (u64 b = a + 4; b < a + 4 * 24 && b < hi; b += 4) {
                const u32 x = img.rd32(b);
                if ((x & 0xFC000000u) == 0x94000000u || x == 0xD65F03C0u) break;   // another call, or a return
                if ((x & 0xFC000000u) != 0x14000000u) continue;
                const u64 t = b + static_cast<u64>(branchOffset(x));
                if (t >= img.text_off && t < text_end) {
                    if (std::find(entries.begin(), entries.end(), t) == entries.end()) entries.push_back(t);
                    out.script_data = f;
                    out.got = got;
                    out.array_off = off;
                }
                break;
            }
        }
    }
    if (entries.size() != 1) {
        why = entries.empty() ? "no script call path found in the VM interpreter (Script_Data then a tail call)"
                              : std::to_string(entries.size()) + " possible script entries in the VM interpreter: not hooked";
        return false;
    }
    out.entry = entries[0];
    return true;
}

static Result makeGameMakerVM(const Image& img, Result r, const std::vector<std::string>& string_ids, const gmvm::Script& vm) {
    GmVmRunner run;
    std::string why;
    if (!gmVmRunnerIn(img, run, why)) {
        r.why = why;
        return r;
    }
    r.log.push_back("VM runner: Script_Data at main+" + hexOf(run.script_data) + " (scripts through the GOT slot main+" +
                    hexOf(run.got) + ", array at +" + std::to_string(run.array_off) + "), script entry at main+" +
                    hexOf(run.entry));
    if (!movable(img.rd32(run.entry))) {
        r.why = "the VM's script entry starts with a PC-relative instruction";
        return r;
    }
    std::vector<std::string> ids;
    // The game's own trophy table (vm.order) lists every name the script can get: with it, strings found elsewhere in
    // the game (gml_Script_trophy_init, trophy_install_dot...) would only be unnamed rows in the list.
    const std::vector<std::string> none;
    for (const auto& v : {vm.ids, vm.order, vm.order.empty() ? string_ids : none}) {
        for (const auto& s : v) {
            if (!s.empty() && s.size() < 256 && std::find(ids.begin(), ids.end(), s) == ids.end()) ids.push_back(s);
        }
    }
    if (ids.size() > 4000) ids.resize(4000);
    const RamPlan ram = planRam(img.end, img.mapped, true, ids.size());
    r.counter = ram.counter;
    r.bits = ram.bits;
    if (!ram.note.empty()) r.log.push_back(ram.note);
    if (ram.room_bits < ids.size() && ram.room_bits > 0) {
        r.log.push_back("only " + std::to_string(ram.room_bits) + " of " + std::to_string(ids.size()) +
                        " names fit in the free memory after .bss");
        ids.resize(static_cast<size_t>(ram.room_bits));
    }
    if (!ramCheck(r, img.mapped, ids.size(), true)) {
        r.why = "no free memory after .bss for the bit array";
        return r;
    }
    std::vector<u32> hashes;
    for (const auto& s : ids) hashes.push_back(bytesHash(s));
    Target t;
    t.method = "gml_Script_" + vm.name + "(name) via the VM's script entry";
    t.address = run.entry;
    t.first_instruction = img.rd32(run.entry);
    t.arg_register = 2;
    std::vector<Target> targets{t};
    GmVmCall call;
    call.got = run.got;
    call.array_off = run.array_off;
    call.index = static_cast<u32>(vm.index);
    const std::vector<Region> regions = codeRegions(img, std::vector<GmFunc>(), 64 * 4 + hashes.size() * 4 + 64, r.log);
    size_t fit = 0;
    placeHooks(r, targets, regions, [&](size_t, u64 cave, u64 report) {
        return gmStringCaveCode(cave, r.counter, r.bits, hashes, t.first_instruction, t.address + 4, report, &call);
    }, fit);
    if (!fit) {
        r.why = "no free space after .text for the hook code";
        return r;
    }
    r.by_name = true;
    r.enum_name = "names (GameMaker string)";
    for (size_t i = 0; i < ids.size(); ++i) r.achievements.push_back(Achievement{ids[i], static_cast<s64>(i), "", "", false});
    r.log.push_back("hooked " + vm.name + " (script " + std::to_string(vm.index) + ", bytecode " +
                    std::to_string(vm.bytecode) + ") by name: " + std::to_string(ids.size()) + " names from " +
                    std::to_string(vm.calls) + " call site(s) in game.win; counter at main+" + hexOf(r.counter) +
                    ", bits at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

bool gmVmRunner(const std::string& main_nso, GmVmRunner& out, std::string& why) {
    Image img;
    return loadImage(main_nso, img, why) && gmVmRunnerIn(img, out, why);
}

// A GameMaker game's own achievement script (Katana ZERO 1.0.5: trigger_steam_achievement("ACH_CAT"), an empty
// stub on Switch): hooked by name, like Unity's. Without one, the recording hook.
Result makeGameMaker(const std::string& main_nso, const std::vector<std::string>& string_ids,
                     const gmvm::Script* vm) {
    Result r;
    r.engine = "gamemaker";
    Image img;
    if (!loadImage(main_nso, img, r.why)) return r;
    buildId(img, r);
    const std::vector<GmFunc> table = gmTable(img);
    if (table.empty()) {
        if (vm) {
            for (const auto& l : vm->log) r.log.push_back("game.win: " + l);
            if (vm->found()) return makeGameMakerVM(img, r, string_ids, *vm);
            r.why = "bytecode game (YoYo VM runner): " + (vm->why.empty() ? std::string("game.win's scripts weren't read") : vm->why);
            return r;
        }
        r.why = "no GameMaker function table in main (not a YYC game; bytecode games need game.win's scripts)";
        return r;
    }
    const GmFunc* script = nullptr;
    for (const GmFunc& f : table) {
        const std::string l = lower(f.name);
        if (l.rfind("gml_script_", 0) != 0 || (!analyzer::achievementWord(l))) continue;
        if (!gmvm::unlockScriptName(l)) {
            r.log.push_back("  left out " + f.name);
            continue;
        }
        if (!movable(img.rd32(f.code))) {
            r.log.push_back("  " + f.name + ": starts with a PC-relative instruction");
            continue;
        }
        r.log.push_back("candidate " + f.name + " at main+" + hexOf(f.code));
        if (!script) script = &f;
    }
    if (!script) {
        r.log.push_back("no achievement script: recording instead");
        Result rec = makeRecord(main_nso);
        rec.log.insert(rec.log.begin(), r.log.begin(), r.log.end());
        return rec;
    }
    std::vector<std::string> ids;
    for (const auto& s : string_ids) {
        if (!s.empty() && s.size() < 256 && std::find(ids.begin(), ids.end(), s) == ids.end()) ids.push_back(s);
    }
    if (ids.empty()) {
        r.why = "the game unlocks by name (" + script->name + "), but no names are known: add its PC list (tools/fetch_steam.py)";
        return r;
    }
    if (ids.size() > 4000) ids.resize(4000);
    const RamPlan ram = planRam(img.end, img.mapped, true, ids.size());
    r.counter = ram.counter;
    r.bits = ram.bits;
    if (!ram.note.empty()) r.log.push_back(ram.note);
    if (ram.room_bits < ids.size() && ram.room_bits > 0) {
        r.log.push_back("only " + std::to_string(ram.room_bits) + " of " + std::to_string(ids.size()) +
                        " names fit in the free memory after .bss (the PC list's first)");
        ids.resize(static_cast<size_t>(ram.room_bits));
    }
    if (!ramCheck(r, img.mapped, ids.size(), true)) {
        r.why = "no free memory after .bss for the bit array";
        return r;
    }
    std::vector<u32> hashes;
    for (const auto& s : ids) hashes.push_back(bytesHash(s));
    Target t;
    t.method = script->name + "(name)";
    t.address = script->code;
    t.first_instruction = img.rd32(script->code);
    t.arg_register = 4;
    std::vector<Target> targets{t};
    const std::vector<Region> regions = codeRegions(img, table, 64 * 4 + hashes.size() * 4, r.log);
    size_t fit = 0;
    placeHooks(r, targets, regions, [&](size_t, u64 cave, u64 report) {
        return gmStringCaveCode(cave, r.counter, r.bits, hashes, t.first_instruction, t.address + 4, report);
    }, fit);
    if (!fit) {
        r.why = "no free space after .text and no unused old script for the hook code";
        return r;
    }
    r.by_name = true;
    r.enum_name = "names (GameMaker string)";
    for (size_t i = 0; i < ids.size(); ++i) r.achievements.push_back(Achievement{ids[i], static_cast<s64>(i), "", "", false});
    r.log.push_back("hooked " + script->name + " by name: " + std::to_string(ids.size()) + " names; counter at main+" +
                    hexOf(r.counter) + ", last name's hash at main+" + hexOf(r.counter + 4) + ", bits at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

} // namespace hook
