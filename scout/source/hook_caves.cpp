// The code the hooks run (caves): the report, moved instructions, the bit setters, and the room they go in.
#include "hook_internal.h"

namespace hook {

std::vector<u32> reportCode(u64 at, const std::string& build_id_hex, u64 status) {
    std::vector<u32> c;
    if (build_id_hex.size() < 16) return c;
    u8 build[8];
    for (int i = 0; i < 8; ++i) build[i] = static_cast<u8>(std::stoul(build_id_hex.substr(static_cast<size_t>(i) * 2, 2), nullptr, 16));
    auto pc = [&] { return at + c.size() * 4; };
    auto str = [&](u32 rt, u32 off) { c.push_back(0xB9000000u | ((off / 4) << 10) | (10u << 5) | rt); };   // str wT, [x10, #off]
    auto mov = [&](u32 rd, u32 v) { c.push_back(0x52800000u | (v << 5) | rd); };                           // movz wD, #v
    std::vector<std::pair<size_t, u32>> lits;   // (instruction, data word index): ldr / adr to fix up
    // Horizon's kernel zeroes x8-x17 on the way back from every svc (Atmosphere's SvcHandler64): the mask (w13),
    // the offset, the session and the game's x8 (a method's indirect result address) live on the stack across them.
    // Frame: [sp] x0 x1, [sp+16] x8 x13 (mask), [sp+32] offset, [sp+40] session.
    c.push_back(0xA9BD07E0u);                                              // stp  x0, x1, [sp, #-48]!
    c.push_back(0xA90137E8u);                                              // stp  x8, x13, [sp, #16]
    // The status words (x11, recomputed after each svc): attempts, the connect's result, the send's result.
    auto statusPage = [&] {
        const s64 pg = static_cast<s64>((status & ~0xFFFull) - (pc() & ~0xFFFull)) / 4096;
        c.push_back(0x90000000u | ((static_cast<u32>(pg) & 3) << 29) | (((static_cast<u32>(pg) >> 2) & 0x7FFFF) << 5) | 11);
    };
    const u32 slo = static_cast<u32>(status & 0xFFF) / 4;
    auto statusStore = [&](u32 word) { c.push_back(0xB9000000u | ((slo + word) << 10) | (11u << 5) | 0); };   // str w0, [x11, #..]
    size_t latched = 0;   // cbnz w12, out: a run that already got LimitReached
    if (status) {
        statusPage();
        c.push_back(0xB9400000u | ((slo + 3) << 10) | (11u << 5) | 12);   // ldr  w12, [x11, #status + 12]: latched
        latched = c.size();
        c.push_back(0x3500000Cu);                                   // cbnz w12, out (no more connects this run)
        c.push_back(0xB9400000u | (slo << 10) | (11u << 5) | 12);   // ldr  w12, [x11, #status]
        c.push_back(0x1100058Cu);                                   // add  w12, w12, #1
        c.push_back(0xB9000000u | (slo << 10) | (11u << 5) | 12);   // str  w12, [x11, #status]
    }
    const s64 page = (0 - static_cast<s64>(pc() & ~0xFFFull)) / 4096;     // adrp x10, main (offset 0)
    c.push_back(0x90000000u | ((static_cast<u32>(page) & 3) << 29) | (((static_cast<u32>(page) >> 2) & 0x7FFFF) << 5) | 10);
    c.push_back(0xCB0A012Fu);                                              // sub  x15, x9, x10: the byte's main offset
    c.push_back(0xF90013EFu);                                              // str  x15, [sp, #32]
    lits.emplace_back(c.size(), 0);
    c.push_back(0x10000001u);                                              // adr  x1, "tnx:hook"
    c.push_back(0xD40003E1u);                                              // svc  0x1F ConnectToNamedPort
    if (status) {
        statusPage(), statusStore(1);                                      // its result
        // 0x10801 (LimitReached: the game has no session left): latched in the 4th word, so the rest of this run
        // sets its bits without a connect each (a resync's burst would otherwise try, and fail, once per bit).
        c.push_back(0x52810020u | 12);                                     // movz w12, #0x801
        c.push_back(0x72A0002Cu);                                          // movk w12, #1, lsl #16
        c.push_back(0x6B0C001Fu);                                          // cmp  w0, w12
        c.push_back(0x54000041u);                                          // b.ne +2
        statusStore(3);                                                    // str  w0, [x11, #status + 12]
    }
    const size_t cbnz = c.size();
    c.push_back(0x35000000u);                                              // cbnz w0, out (no port)
    c.push_back(0xF90017E1u);                                              // str  x1, [sp, #40]: the session
    c.push_back(0xD53BD06Au);                                              // mrs  x10, tpidrro_el0: the IPC buffer
    mov(11, 4); str(11, 0);                                                // type 4 (request)
    mov(11, 6); c.push_back(0x72B0000Bu); str(11, 4);                      // 6 data words, special header
    mov(11, 1); str(11, 8);                                                // send the process id
    str(31, 12); str(31, 16);                                              // (the kernel writes it)
    lits.emplace_back(c.size(), 3);
    c.push_back(0x1800000Bu); str(11, 20);                                 // ldr w11, 'TNXH'
    mov(11, 1); str(11, 24);                                               // version 1
    lits.emplace_back(c.size(), 4);
    c.push_back(0x1800000Bu); str(11, 28);                                 // build id 0-3
    lits.emplace_back(c.size(), 5);
    c.push_back(0x1800000Bu); str(11, 32);                                 // build id 4-7
    c.push_back(0xB94023EBu); str(11, 36);                                 // ldr w11, [sp, #32]: offset
    c.push_back(0xB9401BEBu); str(11, 40);                                 // ldr w11, [sp, #24]: mask
    c.push_back(0xF94017E0u);                                              // ldr  x0, [sp, #40]
    c.push_back(0xD4000421u);                                              // svc  0x21 SendSyncRequest
    if (status) statusPage(), statusStore(2);                              // its result
    c.push_back(0xF94017E0u);                                              // ldr  x0, [sp, #40]
    c.push_back(0xD40002C1u);                                              // svc  0x16 CloseHandle
    c[cbnz] |= (static_cast<u32>(c.size() - cbnz) & 0x7FFFF) << 5;
    if (latched) c[latched] |= (static_cast<u32>(c.size() - latched) & 0x7FFFF) << 5;
    c.push_back(0xF9400BE8u);                                              // out: ldr x8, [sp, #16]
    c.push_back(0xA8C307E0u);                                              // ldp  x0, x1, [sp], #48
    c.push_back(0xD65F03C0u);                                              // ret
    while (c.size() % 4) c.push_back(0xD503201Fu);
    const size_t data = c.size();
    c.push_back(0x3A786E74u);   // "tnx:"
    c.push_back(0x6B6F6F68u);   // "hook"
    c.push_back(0);             // NUL
    c.push_back(0x48584E54u);   // 'TNXH'
    u32 lo = 0, hi = 0;
    for (int i = 0; i < 4; ++i) lo |= static_cast<u32>(build[i]) << (8 * i), hi |= static_cast<u32>(build[4 + i]) << (8 * i);
    c.push_back(lo);
    c.push_back(hi);
    for (const auto& l : lits) {
        const u32 off = static_cast<u32>((data + l.second - l.first) * 4);
        if ((c[l.first] & 0x9F000000u) == 0x10000000u) c[l.first] |= ((off & 3) << 29) | (((off >> 2) & 0x7FFFF) << 5);   // adr
        else c[l.first] |= ((off / 4) & 0x7FFFF) << 5;                                                                 // ldr literal
    }
    while (c.size() * 4 < kReportSize) c.push_back(0xD503201Fu);
    return c;
}

void appendReport(std::vector<u32>& c, u64 cave, u64 report, u32 byte_off, s32 mask_imm) {
    if (!report) return;
    const u32 n = mask_imm >= 0 ? 6 : 5;   // past add, [mov], stp, bl, ldp
    c.push_back(0x54000001u | ((n & 0x7FFFF) << 5));                                    // b.ne past (was already set)
    c.push_back(0x91000000u | (byte_off << 10) | (9 << 5) | 9);                          // add  x9, x9, #byte
    if (mask_imm >= 0) c.push_back(0x52800000u | (static_cast<u32>(mask_imm) << 5) | 13);  // mov  w13, #mask
    c.push_back(0xA9BF7BFDu);                                                             // stp  x29, x30, [sp, #-16]!
    const u64 from = cave + c.size() * 4;
    c.push_back(0x94000000u | (static_cast<u32>((static_cast<s64>(report) - static_cast<s64>(from)) / 4) & 0x3FFFFFFu));   // bl report
    c.push_back(0xA8C17BFDu);                                                             // ldp  x29, x30, [sp], #16
}

// The function's first instruction, replayed in the cave and followed by the branch back. A PC-relative one is
// rebuilt for its new address: adrp (new page), adr (adrp + add), a literal load (adrp + ldr), b / bl (to the same
// target), and a conditional branch (cbz / cbnz / tbz / tbnz / b.cond) as "if taken skip the way back, b target".
// At most 3 instructions before the branch back.
u32 branchTo(u64 from, u64 to, u32 op) {   // b / bl
    return op | (static_cast<u32>((static_cast<s64>(to) - static_cast<s64>(from)) / 4) & 0x3FFFFFFu);
}

u32 adrpTo(u64 from, u64 target, u32 rd) {
    const s64 n = (static_cast<s64>(target & ~0xFFFull) - static_cast<s64>(from & ~0xFFFull)) / 4096;
    return 0x90000000u | ((static_cast<u32>(n) & 3) << 29) | (((static_cast<u32>(n) >> 2) & 0x7FFFF) << 5) | rd;
}

s64 signExtend(u64 v, u32 bits) {
    const u64 m = 1ull << (bits - 1);
    return static_cast<s64>((v ^ m) - m);
}

static bool isCondBranch(u32 i) {   // cbz / cbnz / tbz / tbnz / b.cond
    return (i & 0xFF000010u) == 0x54000000u || (i & 0x7E000000u) == 0x34000000u || (i & 0x7E000000u) == 0x36000000u;
}

// Where a conditional branch at `from` jumps to.
u64 condTarget(u32 i, u64 from) {
    if ((i & 0x7E000000u) == 0x36000000u) return static_cast<u64>(static_cast<s64>(from) + signExtend((i >> 5) & 0x3FFF, 14) * 4);
    return static_cast<u64>(static_cast<s64>(from) + signExtend((i >> 5) & 0x7FFFF, 19) * 4);
}

// Can `i` be replayed elsewhere?
bool movable(u32 i) {
    if (!pcRelative(i)) return true;
    if ((i & 0x1F000000u) == 0x10000000u) return true;                       // adr / adrp
    if ((i & 0x7C000000u) == 0x14000000u) return true;                       // b / bl
    if ((i & 0xFE1F0000u) == 0xD61F0000u) return true;                       // br / blr / ret: by register
    if (isCondBranch(i)) return true;
    // ldr wN / xN / ldrsw xN (literal): through the destination register.
    const u32 opc = i >> 30;
    return (i & 0x3B000000u) == 0x18000000u && ((i >> 26) & 1) == 0 && opc <= 2;
}

void appendMoved(std::vector<u32>& c, u64 cave, u32 i, u64 from, u64 back) {
    auto at = [&] { return cave + c.size() * 4; };
    const u32 rd = i & 31;
    if ((i & 0x9F000000u) == 0x90000000u) {                                  // adrp
        const s64 imm = signExtend(((i >> 29) & 3) | (((i >> 5) & 0x7FFFF) << 2), 21);
        c.push_back(adrpTo(at(), static_cast<u64>(static_cast<s64>(from & ~0xFFFull) + imm * 4096), rd));
    } else if ((i & 0x9F000000u) == 0x10000000u) {                           // adr
        const u64 target = static_cast<u64>(static_cast<s64>(from) + signExtend(((i >> 29) & 3) | (((i >> 5) & 0x7FFFF) << 2), 21));
        c.push_back(adrpTo(at(), target, rd));
        c.push_back(0x91000000u | (static_cast<u32>(target & 0xFFF) << 10) | (rd << 5) | rd);   // add xN, xN, #lo12
    } else if ((i & 0x7C000000u) == 0x14000000u) {                           // b / bl
        const u64 target = static_cast<u64>(static_cast<s64>(from) + signExtend(i & 0x3FFFFFFu, 26) * 4);
        c.push_back(branchTo(at(), target, i & 0xFC000000u));
        if (!(i & 0x80000000u)) return;                                       // b: never comes back
    } else if ((i & 0x3B000000u) == 0x18000000u && ((i >> 26) & 1) == 0) {   // ldr (literal)
        const u64 target = static_cast<u64>(static_cast<s64>(from) + signExtend((i >> 5) & 0x7FFFF, 19) * 4);
        const u32 opc = i >> 30;   // 0 ldr w, 1 ldr x, 2 ldrsw x
        c.push_back(adrpTo(at(), target, rd));
        c.push_back(0x91000000u | (static_cast<u32>(target & 0xFFF) << 10) | (rd << 5) | rd);   // add xN, xN, #lo12
        c.push_back((opc == 0 ? 0xB9400000u : opc == 1 ? 0xF9400000u : 0xB9800000u) | (rd << 5) | rd);   // ldr [xN]
    } else if (isCondBranch(i)) {                                             // taken: skip the way back
        const u64 target = condTarget(i, from);
        u32 k;
        if ((i & 0x7E000000u) == 0x36000000u) k = (i & ~(0x3FFFu << 5)) | (2u << 5);       // tbz / tbnz +8
        else k = (i & ~(0x7FFFFu << 5)) | (2u << 5);                                         // cbz / cbnz / b.cond +8
        c.push_back(k);
        c.push_back(branchTo(at(), back, 0x14000000u));
        c.push_back(branchTo(at(), target, 0x14000000u));
        return;
    } else {
        c.push_back(i);
    }
    c.push_back(branchTo(at(), back, 0x14000000u));
}

bool pcRelative(u32 i) {
    return (i & 0x1F000000u) == 0x10000000u ||   // ADR / ADRP
           (i & 0x7C000000u) == 0x14000000u ||   // B / BL
           (i & 0xFF000010u) == 0x54000000u ||   // B.cond
           (i & 0x7E000000u) == 0x34000000u ||   // CBZ / CBNZ
           (i & 0x7E000000u) == 0x36000000u ||   // TBZ / TBNZ
           (i & 0x3B000000u) == 0x18000000u ||   // LDR (literal)
           (i & 0xFE1F0000u) == 0xD61F0000u;     // BR / BLR / RET
}

// x9-x13 and the flags are free at a function's entry (AAPCS64 temporaries), so the cave needs no stack.
std::vector<u32> caveCode(u64 cave, u64 counter, u64 bits, u32 a, u32 limit, u32 displaced, u64 back, u64 report) {
    std::vector<u32> c;
    const s64 page = static_cast<s64>((counter & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
    const u32 immlo = static_cast<u32>(page) & 3, immhi = (static_cast<u32>(page) >> 2) & 0x7FFFF;
    const u32 bits_off = static_cast<u32>(bits - counter);   // 4
    c.push_back(0x90000000u | (immlo << 29) | (immhi << 5) | 9);                          // adrp x9, counter
    c.push_back(0x91000000u | (static_cast<u32>(counter & 0xFFF) << 10) | (9 << 5) | 9);  // add  x9, x9, :lo12:counter
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000000u | (1 << 10) | (10 << 5) | 10);                               // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    c.push_back(0x71000000u | (limit << 10) | (a << 5) | 31);                            // cmp  wA, #limit
    c.push_back(0x54000000u | ((report ? 15u : 9u) << 5) | 2);                           // b.hs done
    c.push_back(0x53000000u | (3 << 16) | (31 << 10) | (a << 5) | 10);                   // lsr  w10, wA, #3
    c.push_back(0x8B000000u | (10 << 16) | (9 << 5) | 9);                                // add  x9, x9, x10
    c.push_back(0x39400000u | (bits_off << 10) | (9 << 5) | 11);                         // ldrb w11, [x9, #4]
    c.push_back(0x12000800u | (a << 5) | 12);                                            // and  w12, wA, #7
    c.push_back(0x52800000u | (1 << 5) | 13);                                            // mov  w13, #1
    c.push_back(0x1AC02000u | (12 << 16) | (13 << 5) | 13);                              // lsl  w13, w13, w12
    if (report) c.push_back(tstMask(11));                                                // tst  w11, w13
    c.push_back(0x2A000000u | (13 << 16) | (11 << 5) | 11);                              // orr  w11, w11, w13
    c.push_back(0x39000000u | (bits_off << 10) | (9 << 5) | 11);                         // strb w11, [x9, #4]
    appendReport(c, cave, report, bits_off);
    appendMoved(c, cave, displaced, back - 4, back);                                 // the moved instruction, b back
    return c;
}

std::vector<u32> midCaveCode(u64 cave, u64 counter, u64 bits, u32 a, u32 limit, u32 displaced, u64 back, u64 report) {
    auto pair = [](u32 base, u32 r1, u32 off) { return base | ((off / 8) << 15) | ((r1 + 1) << 10) | (31u << 5) | r1; };
    std::vector<u32> c;
    c.push_back(0xD10183FFu);                                   // sub  sp, sp, #0x60
    for (u32 k = 0; k < 5; ++k) c.push_back(pair(0xA9000000u, 8 + 2 * k, 16 * k));   // stp x8+2k, x9+2k, [sp, #16k]
    c.push_back(0xD53B4209u);                                   // mrs  x9, nzcv
    c.push_back(0xF9000000u | (10u << 10) | (31u << 5) | 9);    // str  x9, [sp, #80]
    const size_t saved = c.size();
    // The plain cave, placed after the saves; its last two words (the moved instruction, b back) are replaced: its
    // "done" branch lands where they were, now the restores.
    std::vector<u32> body = caveCode(cave + saved * 4, counter, bits, a, limit, displaced, back, report);
    body.resize(body.size() - 2);
    c.insert(c.end(), body.begin(), body.end());
    c.push_back(0xF9400000u | (10u << 10) | (31u << 5) | 9);    // ldr  x9, [sp, #80]
    c.push_back(0xD51B4209u);                                   // msr  nzcv, x9
    for (u32 k = 5; k-- > 0;) c.push_back(pair(0xA9400000u, 8 + 2 * k, 16 * k));    // ldp
    c.push_back(0x910183FFu);                                   // add  sp, sp, #0x60
    appendMoved(c, cave, displaced, back - 4, back);            // the moved instruction, b back
    return c;
}

// FNV-1a over the UTF-16 code units of an id, as the string cave computes it from a System.String.
u32 stringHash(const std::string& utf8) {
    u32 h = 0x811C9DC5u;
    for (size_t i = 0; i < utf8.size();) {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        u32 cp = c, n = 1;
        if (c >= 0xF0 && i + 3 < utf8.size()) cp = ((c & 7u) << 18) | ((utf8[i + 1] & 0x3Fu) << 12) | ((utf8[i + 2] & 0x3Fu) << 6) | (utf8[i + 3] & 0x3Fu), n = 4;
        else if (c >= 0xE0 && i + 2 < utf8.size()) cp = ((c & 15u) << 12) | ((utf8[i + 1] & 0x3Fu) << 6) | (utf8[i + 2] & 0x3Fu), n = 3;
        else if (c >= 0xC0 && i + 1 < utf8.size()) cp = ((c & 31u) << 6) | (utf8[i + 1] & 0x3Fu), n = 2;
        i += n;
        auto unit = [&](u32 u) { h = (h ^ u) * 0x01000193u; };
        if (cp >= 0x10000) {
            cp -= 0x10000;
            unit(0xD800 + (cp >> 10));
            unit(0xDC00 + (cp & 0x3FF));
        } else {
            unit(cp);
        }
    }
    return h;
}

// String ids: x<a> is a System.String* (length at +0x10, UTF-16 at +0x14). Its hash is looked up in the table
// that follows the code; found at index i -> bit i. The last hash seen is kept at counter + 4 (to debug ids).
// Where the call counter (u32), the last name's hash (u32, by name only) and the bits go in the free memory after
// .bss (only up to the end of its page). Roomiest layout first: 16-byte aligned with the hash; then 4-byte
// aligned; then, by name, without the hash (a debugging aid: the check then can't name the last call). The
// first that holds every bit wins, else the most compact one, and the caller keeps what fits.
void addCheck(Result& r, const std::string& name, bool ok, const std::string& detail) {
    for (auto& c : r.checks) {
        if (c.name == name) {   // the latest word on it
            c.ok = ok;
            c.detail = detail;
            r.log.push_back(std::string("check ") + name + ": " + (ok ? "ok" : "FAILED") + ", " + detail);
            return;
        }
    }
    r.checks.push_back(Check{name, ok, detail});
    r.log.push_back(std::string("check ") + name + ": " + (ok ? "ok" : "FAILED") + ", " + detail);
}

void summarize(Result& r) {
    size_t pcrel = 0, uncalled = 0;
    for (const auto& l : r.log) {
        pcrel += l.find("starts with a PC-relative instruction") != std::string::npos;
        uncalled += l.find("nothing calls it on Switch") != std::string::npos;
    }
    if (pcrel) {
        addCheck(r, "first instruction", !r.hooks.empty(),
                 std::to_string(pcrel) + " candidate(s) left out: unsupported PC-relative first instruction (refused, not guessed)");
    }
    if (uncalled) addCheck(r, "callers", !r.hooks.empty(), std::to_string(uncalled) + " candidate(s) left out: 0 callers on Switch");
    if (!r.ok && r.why.find("after .text") != std::string::npos) addCheck(r, "code room", false, r.why);
    if (!r.ok && r.why.find(".bss") != std::string::npos) {
        bool have = false;
        for (const auto& c : r.checks) have |= c.name == "memory after .bss";
        if (!have) addCheck(r, "memory after .bss", false, r.why);
    }
    if (r.ok) {
        std::string where;
        for (const auto& h : r.hooks) where += (where.empty() ? "" : ", ") + hexOf(h.address);
        addCheck(r, "hook", true, std::to_string(r.hooks.size()) + " function(s) at " + where);
    }
}

// The memory check of a layout: bytes free after .bss, bytes needed.
bool ramCheck(Result& r, u64 mapped, u64 nbits, bool by_name) {
    const u64 need = (r.bits - r.counter) + (nbits + 7) / 8;
    const u64 have = mapped > r.counter ? mapped - r.counter : 0;
    const bool ok = need <= have;
    addCheck(r, "memory after .bss", ok,
             std::to_string(have) + " bytes free, " + std::to_string(need) + " needed (counter" +
                 (r.bits - r.counter >= 8 && by_name ? " + last-name hash" : "") + " + " + std::to_string(nbits) + " bits)");
    return ok;
}
RamPlan planRam(u64 bss_end, u64 mapped, bool by_name, u64 nbits) {
    const u64 a16 = (bss_end + 15) & ~15ull, a4 = (bss_end + 3) & ~3ull;
    struct Opt {
        u64 start;
        bool hash;
        const char* note;
    };
    std::vector<Opt> opts = {{a16, by_name, ""}};
    if (a4 != a16) opts.push_back({a4, by_name, "tight memory after .bss: counter on a 4-byte boundary"});
    if (by_name) opts.push_back({a4, false, "tight memory after .bss: counter on a 4-byte boundary, no last-name hash"});
    RamPlan best;
    for (const auto& o : opts) {
        RamPlan p;
        p.counter = o.start;
        p.hash = o.hash;
        p.bits = o.start + (o.hash ? 8 : 4);
        p.room_bits = mapped > p.bits ? (mapped - p.bits) * 8 : 0;
        p.note = o.note;
        best = p;
        if (p.room_bits >= nbits) break;
    }
    return best;
}

std::vector<u32> stringCaveCode(u64 cave, u64 counter, u64 bits, u32 a, const std::vector<u32>& table, u32 displaced,
                                u64 back, s32 field, s32 require_true, u64 report) {
    std::vector<u32> c;
    const s64 page = static_cast<s64>((counter & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
    const u32 immlo = static_cast<u32>(page) & 3, immhi = (static_cast<u32>(page) >> 2) & 0x7FFFF;
    const u32 bits_off = static_cast<u32>(bits - counter);   // 8
    auto at = [&]() { return static_cast<s64>(c.size()); };
    auto imm19 = [](s64 words) { return (static_cast<u32>(words) & 0x7FFFF) << 5; };
    c.push_back(0x90000000u | (immlo << 29) | (immhi << 5) | 9);                          // adrp x9, counter
    c.push_back(0x91000000u | (static_cast<u32>(counter & 0xFFF) << 10) | (9 << 5) | 9);  // add  x9, x9, :lo12:counter
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000400u | (10 << 5) | 10);                                           // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    s64 cbz_object = -1, too_long = -1, cbz_false = -1;
    if (require_true >= 0) {   // OnAcquired(bool): only when it's true
        cbz_false = at();
        c.push_back(0x34000000u | static_cast<u32>(require_true));                       // cbz  wR, done
    }
    if (field >= 0) {   // an object: its id string from the field (x16 is free at a function's entry)
        cbz_object = at();
        c.push_back(0);                                                                  // cbz  xA, done
        c.push_back(0xF9400000u | ((static_cast<u32>(field) / 8) << 10) | (a << 5) | 16); // ldr  x16, [xA, #field]
        a = 16;
    }
    const s64 cbz_null = at();
    c.push_back(0);                                                                      // cbz  xA, done
    c.push_back(0xB9400000u | (4 << 10) | (a << 5) | 10);                                // ldr  w10, [xA, #0x10]
    if (field >= 0) {   // not a string after all: no endless loop
        c.push_back(0x71000000u | (256 << 10) | (10 << 5) | 31);                         // cmp  w10, #256
        too_long = at();
        c.push_back(0);                                                                  // b.hi done
    }
    c.push_back(0x91000000u | (0x14 << 10) | (a << 5) | 11);                             // add  x11, xA, #0x14
    c.push_back(0x52800000u | (0x9DC5 << 5) | 12);                                      // mov  w12, #0x9dc5
    c.push_back(0x72A00000u | (0x811C << 5) | 12);                                      // movk w12, #0x811c, lsl #16
    c.push_back(0x52800000u | (0x0193 << 5) | 13);                                      // mov  w13, #0x193
    c.push_back(0x72A00000u | (0x0100 << 5) | 13);                                      // movk w13, #0x100, lsl #16
    const s64 loop = at();
    c.push_back(0);                                                                      // loop: cbz w10, hashed
    c.push_back(0x78400400u | (2 << 12) | (11 << 5) | 14);                               // ldrh w14, [x11], #2
    c.push_back(0x4A000000u | (14 << 16) | (12 << 5) | 12);                              // eor  w12, w12, w14
    c.push_back(0x1B000000u | (13 << 16) | (31 << 10) | (12 << 5) | 12);                 // mul  w12, w12, w13
    c.push_back(0x51000400u | (10 << 5) | 10);                                           // sub  w10, w10, #1
    c.push_back(0x14000000u | (static_cast<u32>(loop - at()) & 0x3FFFFFFu));             // b    loop
    const s64 hashed = at();
    c[static_cast<size_t>(loop)] = 0x34000000u | imm19(hashed - loop) | 10;
    if (bits_off >= 8) c.push_back(0xB9000000u | (1 << 10) | (9 << 5) | 12);            // str  w12, [x9, #4]
    const s64 adr = at();
    c.push_back(0);                                                                      // adr  x11, table
    c.push_back(0x52800000u | 10);                                                       // mov  w10, #0
    const s64 find = at();
    c.push_back(0x71000000u | (static_cast<u32>(table.size()) << 10) | (10 << 5) | 31);  // find: cmp w10, #N
    const s64 bhs = at();
    c.push_back(0);                                                                      // b.hs done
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
    c[static_cast<size_t>(cbz_null)] = 0xB4000000u | imm19(done - cbz_null) | a;
    if (cbz_object >= 0) c[static_cast<size_t>(cbz_object)] = 0xB4000000u | imm19(done - cbz_object) | (c[static_cast<size_t>(cbz_object) + 1] >> 5 & 31);
    if (too_long >= 0) c[static_cast<size_t>(too_long)] = 0x54000008u | imm19(done - too_long);
    if (cbz_false >= 0) c[static_cast<size_t>(cbz_false)] |= imm19(done - cbz_false);
    c[static_cast<size_t>(bhs)] = 0x54000002u | imm19(done - bhs);
    appendMoved(c, cave, displaced, back - 4, back);                                 // the moved instruction, b back
    if (c.size() % 2) c.push_back(0xD503201Fu);                                          // nop: table 8-aligned
    const s64 table_at = at();
    const s64 off = (table_at - adr) * 4;
    c[static_cast<size_t>(adr)] = 0x10000000u | ((static_cast<u32>(off) & 3) << 29) | (((static_cast<u32>(off) >> 2) & 0x7FFFF) << 5) | 11;
    for (u32 h : table) c.push_back(h);
    return c;
}

// Debug, Cheat, Test or Dbg as a whole word of the name (DebugDraw, CheatManager, Tests; not TextEditor, Latest).
bool spareWord(const std::string& name) {
    const std::string l = lower(name);
    for (const char* w : {"debug", "cheat", "test", "dbg"}) {
        const size_t n = std::strlen(w);
        for (size_t at = l.find(w); at != std::string::npos; at = l.find(w, at + 1)) {
            const bool starts = at == 0 || !std::isalpha(static_cast<unsigned char>(name[at - 1])) ||
                                (name[at] >= 'A' && name[at] <= 'Z');
            const size_t e = at + n;
            const bool ends = e >= name.size() || !(name[e] >= 'a' && name[e] <= 'z') ||
                              (name[e] == 's' && (e + 1 >= name.size() || !(name[e + 1] >= 'a' && name[e + 1] <= 'z')));
            if (starts && ends) return true;
        }
    }
    return false;
}

// Room for hook code: after .text, then outdated scripts nothing calls ("old" as a word of the name, not a
// dialogue: scripts can still be run by index, dialogues are), largest first, until `need` bytes are found.
std::vector<Region> codeRegions(const Image& img, const std::vector<GmFunc>& table, u64 need, std::vector<std::string>& log,
                                const std::map<u64, SpareName>* names) {
    std::vector<Region> out;
    const u64 text_end = img.text_off + img.text_size;
    const u64 after = (text_end + 15) & ~15ull;
    u64 have = 0;
    if (img.ro_off > after + 64) {
        out.push_back(Region{after, img.ro_off, 0});
        have += img.ro_off - after;
    }
    if (have >= need) return out;
    std::vector<std::pair<u64, u64>> branches;   // (target, source) of every b / bl
    for (u64 a = img.text_off; a + 4 <= text_end; a += 4) {
        const u32 w = img.rd32(a);
        if ((w & 0x7C000000u) == 0x14000000u) branches.emplace_back(a + static_cast<u64>(branchOffset(w)), a);
    }
    std::sort(branches.begin(), branches.end());
    std::vector<std::pair<u64, size_t>> dead;   // size, table index
    for (size_t k = 0; k + 1 < table.size(); ++k) {
        const std::string l = lower(table[k].name);
        if (l.rfind("gml_script_", 0) != 0 || !contains(l + "_", "_old_") || contains(l, "dialogue")) continue;
        const u64 a = table[k].code, size = table[k + 1].code - a;
        if (size < 256) continue;
        size_t ptrs = 0, from_outside = 0;
        for (const auto& x : img.relative) ptrs += x.second >= a && x.second < a + size;
        for (auto it = std::lower_bound(branches.begin(), branches.end(), std::pair<u64, u64>(a, 0));
             it != branches.end() && it->first < a + size; ++it) {
            from_outside += it->second < a || it->second >= a + size;
        }
        if (ptrs == 1 && from_outside == 0) dead.emplace_back(size, k);
    }
    std::sort(dead.rbegin(), dead.rend());
    for (const auto& d : dead) {
        if (have >= need) break;
        const GmFunc& f = table[d.second];
        out.push_back(Region{f.code + 16, f.code + d.first, f.code});
        have += d.first - 16;
        log.push_back("code in " + f.name + " (" + hexOf(d.first) + " bytes, never called)");
    }
    if (have >= need || !names || names->empty()) return out;
    // Any engine with names (Unity methods, C# port methods, native symbols, Unreal functions): debug, cheat,
    // editor and test functions nothing branches to and at most one pointer refers to (a method table's). A
    // function ends where the next named one or the next branch target starts. Its entry becomes a ret, so a call
    // nobody expected returns at once.
    std::vector<u64> starts;
    for (const auto& n : *names) starts.push_back(n.first);
    for (const auto& b : branches) starts.push_back(b.first);
    std::vector<u64> ptr_targets;
    for (const auto& x : img.relative) {
        if (x.second >= img.text_off && x.second < text_end) ptr_targets.push_back(x.second);
    }
    std::sort(ptr_targets.begin(), ptr_targets.end());
    starts.insert(starts.end(), ptr_targets.begin(), ptr_targets.end());   // functions only pointed to start too
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    std::vector<std::tuple<u64, u64, std::string>> spare;   // size, start, name
    for (const auto& n : *names) {
        if (!spareWord(n.second.name)) continue;
        const u64 a = n.first;
        if (a < img.text_off || a >= text_end) continue;
        auto next = std::upper_bound(starts.begin(), starts.end(), a);
        const u64 end = next == starts.end() ? text_end : *next;
        if (end - a < 256 || end - a > 0x100000) continue;
        // The last instruction before the next start must end the function (ret or b): no fall-through.
        const u32 last = img.rd32(end - 4);
        if (last != 0xD65F03C0u && (last & 0xFC000000u) != 0x14000000u && last != 0xD503201Fu) continue;
        size_t from_outside = 0;
        for (auto it = std::lower_bound(branches.begin(), branches.end(), std::pair<u64, u64>(a, 0));
             it != branches.end() && it->first < end; ++it) {
            from_outside += it->second < a || it->second >= end;
        }
        const size_t ptrs = static_cast<size_t>(std::lower_bound(ptr_targets.begin(), ptr_targets.end(), end) -
                                                std::lower_bound(ptr_targets.begin(), ptr_targets.end(), a));
        if (from_outside == 0 && ptrs <= n.second.pointers) spare.emplace_back(end - a, a, n.second.name);
    }
    std::sort(spare.rbegin(), spare.rend());
    for (const auto& sp : spare) {
        if (have >= need) break;
        const u64 size = std::get<0>(sp), a = std::get<1>(sp);
        out.push_back(Region{a + 16, a + size, a});
        have += size - 16;
        log.push_back("code in " + std::get<2>(sp) + " (" + hexOf(size) + " bytes, debug code never called)");
    }
    return out;
}

bool buildId(const Image& img, Result& r) {
    int n = 32;
    while (n > 8 && img.build_id[n - 1] == 0) --n;
    char b[3];
    for (int i = 0; i < n; ++i) {
        std::snprintf(b, sizeof(b), "%02X", img.build_id[i]);
        r.build_id_full += b;
        if (i < 8) r.build_id += b;
    }
    return true;
}

} // namespace hook
