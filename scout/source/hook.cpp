// Unity (il2cpp) and Unreal hooks: make(), the game's resync, re-enabled calls.
#include "hook_internal.h"

namespace hook {

// ---- Resync: the game's own "send the achievements already earned" method ------------------------------------
// PC and console builds often resend every earned achievement when the save loads (Steam missed one, a new PC):
// that's why Goldberg shows old achievements. Some Switch ports keep that method but never call it (Cocoon's
// StartupSequence.SyncAchievementUnlockState). The hook then calls it itself: from a method of its parameter's
// type (whose x0 is the object it needs), on that method's 16th, 256th, 4096th... run, so after the save has
// loaded. Each unlock it resends goes through the unlock hooks, which set their bits as for a new one.

// Whether x0 may be read before it's written, on any path from `code` (conservative: unsure counts as read).
static bool readsX0(const Image& img, u64 code, int depth = 0) {
    std::vector<u64> todo{code};
    std::set<u64> seen;
    const u64 end = img.text_off + img.text_size;
    while (!todo.empty()) {
        u64 a = todo.back();
        todo.pop_back();
        for (int n = 0; n < 256; ++n, a += 4) {
            if (a < img.text_off || a >= end || !seen.insert(a).second) break;
            if (seen.size() > 2048) return true;
            const u32 i = img.rd32(a);
            const u32 rd = i & 31, rn = (i >> 5) & 31, rm = (i >> 16) & 31;
            if ((i & 0xFC000000u) == 0x14000000u) {                              // b
                todo.push_back(static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4));
                break;
            }
            if ((i & 0xFC000000u) == 0x94000000u) {                               // bl: x0 may be its argument
                const u64 t = static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4);
                if (depth >= 3 || readsX0(img, t, depth + 1)) return true;
                break;                                                            // and x0 is clobbered after it
            }
            if (i == 0xD65F03C0u) break;                                          // ret
            if ((i & 0xFE1F0000u) == 0xD61F0000u) return true;                    // br / blr
            if ((i & 0x7E000000u) == 0x34000000u || (i & 0x7E000000u) == 0x36000000u) {   // cbz / tbz ...
                if (rd == 0) return true;
                todo.push_back(condTarget(i, a));
                continue;
            }
            if ((i & 0xFF000010u) == 0x54000000u) {                               // b.cond
                todo.push_back(condTarget(i, a));
                continue;
            }
            if ((i & 0xFFC00000u) == 0xD5000000u) continue;                       // system, hints
            if ((i & 0x3B000000u) == 0x18000000u) {                               // ldr (literal)
                if (!((i >> 26) & 1) && rd == 0) break;
                continue;
            }
            if ((i & 0x0A000000u) == 0x08000000u) {                               // loads and stores
                const bool simd = (i >> 26) & 1;
                const bool pair = (i & 0x3A000000u) == 0x28000000u;
                const bool single = (i & 0x3A000000u) == 0x38000000u;          // ldr / str, every addressing form
                if (!pair && !single) return true;                              // exclusives: unsure
                if (single && (i & 0x3B200C00u) == 0x38200000u) return true;    // atomics: unsure
                const bool load = pair ? ((i >> 22) & 1) : ((i >> 22) & 3) != 0;
                if (rn == 0) return true;
                if ((i & 0x3B200C00u) == 0x38200800u && rm == 0) return true;   // register offset
                const u32 rt2 = (i >> 10) & 31;
                if (simd) continue;
                if (!load && (rd == 0 || (pair && rt2 == 0))) return true;
                if (load && (rd == 0 || (pair && rt2 == 0))) break;              // written
                continue;
            }
            if ((i & 0x1C000000u) == 0x10000000u) {                               // data processing, immediate
                if ((i & 0x1F000000u) == 0x10000000u) {                           // adr / adrp
                    if (rd == 0) break;
                    continue;
                }
                if ((i & 0x1F800000u) == 0x12800000u) {                           // movn / movz / movk
                    if (rd == 0) {
                        if (((i >> 29) & 3) == 3) return true;
                        break;
                    }
                    continue;
                }
                if (rn == 0) return true;
                if ((i & 0x1F800000u) == 0x13800000u && rm == 0) return true;   // extr
                const bool sets_flags_only = ((i & 0x1F000000u) == 0x11000000u || (i & 0x1F800000u) == 0x12000000u) &&
                                             ((i >> 29) & 1) && rd == 31;
                if (rd == 0 && !sets_flags_only) break;
                continue;
            }
            if ((i & 0x0E000000u) == 0x0A000000u) {                               // data processing, register
                if (rn == 0) return true;
                const bool one_source = (i & 0x5FE00000u) == 0x5AC00000u;
                const bool ccmp_imm = (i & 0x1FE00800u) == 0x1A400800u;
                const bool ccmp = (i & 0x1FE00000u) == 0x1A400000u;
                if (!one_source && !ccmp_imm && rm == 0) return true;
                if ((i & 0x1F000000u) == 0x1B000000u && ((i >> 10) & 31) == 0) return true;   // madd ... Ra
                if (rd == 0 && !ccmp) break;
                continue;
            }
            if ((i & 0x0E000000u) == 0x0E000000u) {                               // FP / SIMD
                if (rn == 0) return true;   // maybe from x0 (fmov, dup, ins): unsure
                continue;
            }
            return true;
        }
    }
    return false;
}

// Calls and tail calls reachable from `code` in its own body (branches followed, at most `limit` instructions).
static std::set<u64> callsFrom(const Image& img, u64 code, size_t limit) {
    std::set<u64> out, seen;
    std::vector<u64> todo{code};
    const u64 end = img.text_off + img.text_size;
    while (!todo.empty() && seen.size() < limit) {
        u64 a = todo.back();
        todo.pop_back();
        for (; a >= img.text_off && a < end && seen.insert(a).second && seen.size() < limit; a += 4) {
            const u32 i = img.rd32(a);
            if ((i & 0x7C000000u) == 0x14000000u) {
                const u64 t = static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4);
                if (i & 0x80000000u) {
                    out.insert(t);
                    continue;
                }
                if (t >= code && t < code + 0x4000) todo.push_back(t);   // a branch in the function
                else out.insert(t);                                      // a tail call
                break;
            }
            if ((i & 0xFE1F0000u) == 0xD61F0000u) break;                // ret / br
            if ((i & 0x7E000000u) == 0x34000000u || (i & 0x7E000000u) == 0x36000000u || (i & 0xFF000010u) == 0x54000000u) {
                todo.push_back(condTarget(i, a));
            }
        }
    }
    return out;
}

// The trigger's cave: count its runs in the u32 at `state`; on the 16th, 256th, 4096th... (not while the resync
// is running: the u32 at state + 4), save x0-x8, count the call (u32 at state + 8), call the resync with the
// arguments `moves` sets, restore. A resync that never returns (it threw, or crashed the game) leaves state + 4 at
// 1: the cave never calls it again, and the check shows calls started vs. returned.
static std::vector<u32> resyncCaveCode(u64 cave, u64 state, u64 resync, const std::vector<u32>& moves, u32 displaced, u64 back) {
    std::vector<u32> c;
    std::vector<size_t> to_done;
    auto at = [&] { return cave + c.size() * 4; };
    auto state_addr = [&] {
        c.push_back(adrpTo(at(), state, 9));
        c.push_back(0x91000000u | (static_cast<u32>(state & 0xFFF) << 10) | (9 << 5) | 9);   // add x9, x9, :lo12:state
    };
    state_addr();
    c.push_back(0xB9400000u | (1 << 10) | (9 << 5) | 10);    // ldr  w10, [x9, #4]
    to_done.push_back(c.size());
    c.push_back(0x35000000u | 10);                           // cbnz w10, done
    c.push_back(0xB9400000u | (9 << 5) | 10);                // ldr  w10, [x9]
    c.push_back(0x11000000u | (1 << 10) | (10 << 5) | 10);   // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                // str  w10, [x9]
    c.push_back(0x51000000u | (1 << 10) | (10 << 5) | 11);   // sub  w11, w10, #1
    c.push_back(0x6A000000u | (11 << 16) | (10 << 5) | 31);  // tst  w10, w11: a power of two
    to_done.push_back(c.size());
    c.push_back(0x54000000u | 1);                            // b.ne done
    c.push_back(0x7200E15Fu);                                // tst  w10, #0x11111111: of 16
    to_done.push_back(c.size());
    c.push_back(0x54000000u | 0);                            // b.eq done
    c.push_back(0x71000000u | (16 << 10) | (10 << 5) | 31);  // cmp  w10, #16
    to_done.push_back(c.size());
    c.push_back(0x54000000u | 3);                            // b.lo done
    c.push_back(0xA9800000u | (0x74u << 15) | (30 << 10) | (31 << 5) | 29);   // stp x29, x30, [sp, #-96]!
    c.push_back(0x910003FDu);                                                // mov x29, sp
    for (u32 k = 0; k < 4; ++k) {
        c.push_back(0xA9000000u | (((16 + 16 * k) / 8) << 15) | ((2 * k + 1) << 10) | (31 << 5) | (2 * k));   // stp x2k, x2k+1
    }
    c.push_back(0xF9000000u | (10 << 10) | (31 << 5) | 8);  // str  x8, [sp, #80]
    c.push_back(0xB9400000u | (2 << 10) | (9 << 5) | 10);    // ldr  w10, [x9, #8]
    c.push_back(0x11000400u | (10 << 5) | 10);               // add  w10, w10, #1
    c.push_back(0xB9000000u | (2 << 10) | (9 << 5) | 10);    // str  w10, [x9, #8]: calls started
    c.push_back(0x5280002Au);                                // mov  w10, #1
    c.push_back(0xB9000000u | (1 << 10) | (9 << 5) | 10);    // str  w10, [x9, #4]: running (stays 1 if it never returns)
    for (u32 m : moves) c.push_back(m);
    c.push_back(branchTo(at(), resync, 0x94000000u));        // bl   resync
    state_addr();
    c.push_back(0xB9000000u | (1 << 10) | (9 << 5) | 31);    // str  wzr, [x9, #4]
    for (u32 k = 0; k < 4; ++k) {
        c.push_back(0xA9400000u | (((16 + 16 * k) / 8) << 15) | ((2 * k + 1) << 10) | (31 << 5) | (2 * k));   // ldp x2k, x2k+1
    }
    c.push_back(0xF9400000u | (10 << 10) | (31 << 5) | 8);  // ldr  x8, [sp, #80]
    c.push_back(0xA8C00000u | (12u << 15) | (30 << 10) | (31 << 5) | 29);    // ldp x29, x30, [sp], #96
    const size_t done = c.size();
    for (size_t k : to_done) c[k] |= static_cast<u32>((done - k) & 0x7FFFF) << 5;
    appendMoved(c, cave, displaced, back - 4, back);
    return c;
}

// Il2CppMetadataRegistration {..., typesCount, types, methodSpecsCount, methodSpecs, fieldOffsetsCount, fieldOffsets,
// typeDefinitionsSizesCount, typeDefinitionsSizes, [metadataUsagesCount, metadataUsages up to v26]}, found by its two
// counts equal to the metadata's type count: the address of its typeDefinitionsSizes field, 0 when not found.
static u64 metadataRegistration(const Image& img, const Relocs& rel, u64 types) {
    if (types == 0) return 0;
    for (const auto& r : img.relative) {
        const u64 at = r.first;
        if (at >= 56 && img.rd64(at - 8) == types && img.rd64(at - 24) == types && rel.at(at - 16) && rel.at(at - 48)) return at;
    }
    return 0;
}

// Offset of field `k` (in its type's own fields) of metadata type `t`, from fieldOffsets[t] (one int32 array per
// type, object header included); -1 when unknown.
static s32 fieldOffset(const Image& img, const Relocs& rel, u64 reg, size_t t, size_t k) {
    if (!reg) return -1;
    const u64 offsets = rel.at(reg - 16);
    const u64 p = offsets ? rel.at(offsets + 8ull * t) : 0;
    if (!p || p + 4ull * k + 4 > img.mem.size()) return -1;
    const s32 off = static_cast<s32>(img.rd32(p + 4ull * k));
    return off >= 16 && off < 0x10000 ? off : -1;
}

// The binary's Il2CppType `i`: its type byte (0x0E string) and attributes (0x10 static); false when unknown.
static bool binaryType(const Image& img, const Relocs& rel, u64 reg, s32 i, u8& kind, u16& attrs) {
    if (!reg || i < 0 || static_cast<u64>(i) >= img.rd64(reg - 56)) return false;
    const u64 e = rel.at(rel.at(reg - 48) + 8ull * static_cast<u64>(i));
    if (!e || e + 12 > img.mem.size()) return false;
    attrs = static_cast<u16>(img.rd32(e + 8) & 0xFFFF);
    kind = img.mem[e + 10];
    return true;
}

// Static value of x`reg` just before `at` (at most `n` instructions back): adrp (its page), add #imm, mov, a load of a
// relocated pointer (a GOT entry). With `slot`, the first load into `reg` gives its address instead (a slot filled at
// run time, not relocated). Calls end the search unless the register is callee-saved (x19-x28).
static bool valueBefore(const Image& img, const Relocs& rel, u64 at, u32 reg, int n, bool slot, int depth, u64& out) {
    if (depth > 4) return false;
    for (int k = 1; k <= n; ++k) {
        const u64 a = at - 4ull * k;
        if (a < img.text_off) return false;
        const u32 i = img.rd32(a);
        if ((i & 0xFE1F0000u) == 0xD61F0000u || (i & 0xFC000000u) == 0x14000000u) return false;   // ret / br / blr, b
        if ((i & 0xFC000000u) == 0x94000000u) {                                                      // bl
            if (reg < 19 || reg > 28) return false;
            continue;
        }
        const bool ldst = (i & 0x0A000000u) == 0x08000000u;
        if (ldst && (i & 0x3A400000u) == 0x28400000u && ((i >> 10) & 31) == reg) return false;   // ldp's second
        if ((i & 31) != reg) continue;
        if ((i & 0x9F000000u) == 0x90000000u) {                                                      // adrp
            if (slot) return false;
            s64 imm = static_cast<s64>((((i >> 5) & 0x7FFFF) << 2) | ((i >> 29) & 3));
            if (imm & (1 << 20)) imm -= (1 << 21);
            out = (a & ~0xFFFull) + static_cast<u64>(imm << 12);
            return true;
        }
        if ((i & 0xFFE0FFE0u) == 0xAA0003E0u) {                                                      // mov xd, xm
            return valueBefore(img, rel, a, (i >> 16) & 31, n - k, slot, depth + 1, out);
        }
        if ((i & 0xFFC00000u) == 0x91000000u && !slot) {                                             // add xd, xn, #imm
            u64 base;
            if (!valueBefore(img, rel, a, (i >> 5) & 31, n - k, false, depth + 1, base)) return false;
            out = base + ((i >> 10) & 0xFFF);
            return true;
        }
        if ((i & 0xFFC00000u) == 0xF9400000u && slot) {
            // A field read back after this function stored it ("str x8, [x19, #16] ... ldr x1, [x19, #16]": a
            // constructor setting this.key, then looking it up): the value stored.
            const u32 base_reg = (i >> 5) & 31, imm = (i >> 10) & 0xFFF;
            for (int j = k + 1; j <= n && base_reg != 31; ++j) {
                const u64 b = at - 4ull * j;
                if (b < img.text_off) break;
                const u32 w = img.rd32(b);
                if ((w & 0xFFC00000u) == 0xF9000000u && ((w >> 5) & 31) == base_reg && ((w >> 10) & 0xFFF) == imm) {
                    return valueBefore(img, rel, b, w & 31, n - j, true, depth + 1, out);
                }
                if ((w & 0xFE1F0000u) == 0xD61F0000u || (w & 0xFC000000u) == 0x14000000u) break;
                if ((w & 0xFC000000u) == 0x94000000u && (base_reg < 19 || base_reg > 28)) break;
                const bool st = (w & 0x0A000000u) == 0x08000000u && !(w & 0x00400000u);
                if (!st && (w & 31) == base_reg) break;   // the base changed
            }
        }
        if ((i & 0xFFC00000u) == 0xF9400000u) {                                                      // ldr xd, [xn, #imm]
            u64 base;
            if (!valueBefore(img, rel, a, (i >> 5) & 31, n - k, false, depth + 1, base)) return false;
            const u64 g = base + ((i >> 10) & 0xFFF) * 8;
            const u64 p = rel.at(g);
            if (slot) {
                if (p) return false;
                out = g;
                return true;
            }
            if (!p) return false;
            out = p;
            return true;
        }
        if (ldst && !(i & 0x00400000u)) continue;                                                     // a store
        if ((i & 0x7E000000u) == 0x34000000u || (i & 0x7E000000u) == 0x36000000u) continue;          // cbz / tbz
        return false;                                                                                 // written otherwise
    }
    return false;
}

// Literals a call passes as an id: no spaces or control characters, 2 to 80 bytes.
static bool idShapedLiteral(const std::string& s) {
    if (s.size() < 2 || s.size() > 80) return false;
    for (unsigned char c : s) {
        if (c <= 0x20 || c == 0x7F) return false;
    }
    return true;
}

// The C# string literals the game's code passes in x`reg` to `target` (calls and tail calls). il2cpp loads a
// literal from its own slot, filled on first use: "adrp; ldr x8, [GOT]; ldr x1, [x8]". Which literal a slot holds:
// v23 - v24 from the metadata's usage pairs and the binary's metadataUsages table (Il2CppMetadataRegistration's
// last {count, pointer}); from v27 the slot's initial value encodes it ((type << 29 | index << 1) | 1, type 5).
static std::vector<std::string> literalArgs(const Image& img, const Relocs& rel, const il2cpp::Metadata& md,
                                     const std::vector<std::pair<u64, u32>>& targets, std::vector<std::string>& log,
                                     size_t* calls_out = nullptr, size_t* resolved_out = nullptr) {
    std::vector<std::string> out;
    if (md.literalCount() == 0 || targets.empty()) return out;
    std::map<u64, u32> slot_lit;
    if (md.version() < 27) {
        // Il2CppMetadataRegistration ends with {fieldOffsetsCount, fieldOffsets, typeDefinitionsSizesCount,
        // typeDefinitionsSizes, metadataUsagesCount, metadataUsages}: both first counts are the type count. The
        // table has a slot per destination index of the pairs (its count field isn't that: SUPERHOT's is the
        // number of usage lists), as Il2CppDumper reads it.
        const auto pairs = md.usagePairs();
        const u64 types = md.typeCount();
        u64 n = 0;
        for (const auto& p : pairs) n = std::max<u64>(n, static_cast<u64>(p.first) + 1);
        const u64 at = metadataRegistration(img, rel, types);   // &typeDefinitionsSizes
        u64 table = at ? rel.at(at + 16) : 0;
        if (n == 0 || n > 10000000 || table < img.data_off || table + n * 8 > img.mem.size()) table = 0;
        if (!table) {
            log.push_back("literals: no metadataUsages table in main");
            return out;
        }
        for (const auto& p : pairs) {
            if ((p.second >> 29) != 5) continue;
            if (p.first >= n) continue;
            const u64 s = rel.at(table + 8ull * p.first);
            if (s) slot_lit[s] = p.second & 0x1FFFFFFFu;
        }
        log.push_back("literals: " + std::to_string(slot_lit.size()) + " string literal slots (metadataUsages: " +
                      std::to_string(n) + " at " + hexOf(table) + ")");
    }
    auto literalAt = [&](u64 slot, u32& idx) {
        if (md.version() < 27) {
            const auto it = slot_lit.find(slot);
            if (it == slot_lit.end()) return false;
            idx = it->second;
        } else {
            const u64 v = img.rd64(slot);
            if ((v >> 32) != 0 || !(v & 1) || ((v >> 29) & 7) != 5) return false;
            idx = static_cast<u32>((v & 0x1FFFFFFEu) >> 1);
        }
        return idx < md.literalCount();
    };
    std::map<u64, u32> reg_of(targets.begin(), targets.end());
    std::set<std::string> seen;
    size_t calls = 0, resolved = 0;
    const u64 end = img.text_off + img.text_size;
    for (u64 a = img.text_off; a + 4 <= end; a += 4) {
        const u32 i = img.rd32(a);
        if ((i & 0x7C000000u) != 0x14000000u) continue;   // b / bl
        const u64 t = static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4);
        const auto it = reg_of.find(t);
        if (it == reg_of.end()) continue;
        ++calls;
        u64 slot;
        u32 idx;
        if (!valueBefore(img, rel, a, it->second, 24, true, 0, slot) || !literalAt(slot, idx)) continue;
        ++resolved;
        const std::string s = md.literal(idx);
        if (idShapedLiteral(s) && seen.insert(s).second) out.push_back(s);
    }
    if (calls_out) *calls_out = calls;
    if (resolved_out) *resolved_out = resolved;
    log.push_back("literals passed to the hooked method(s): " + std::to_string(resolved) + " of " + std::to_string(calls) +
                  " calls, " + std::to_string(out.size()) + " different");
    return out;
}

std::vector<u32> resyncCave(u64 cave, u64 state, u64 resync, const std::vector<u32>& moves, u32 displaced, u64 back) {
    return resyncCaveCode(cave, state, resync, moves, displaced, back);
}

// Emptied achievement classes: on Switch a port often swaps its achievement class for a "No" / "Null" / "Dummy" one
// whose overrides are all a bare ret (Ultimate Chicken Horse: NoAchievementChecker : AchievementChecker). The base
// class still has the real checks: each empty override becomes a branch to the base's method of the same name, and
// what they end in (the hooked sink, SetAchievement) does the rest. Only for a class that derives from the base
// (its parent in the metadata), with at least 3 empty methods that have a real base version and few with code.
static void addReenable(const Image& img, const il2cpp::Metadata& md, Result& r) {
    std::set<u64> hooked;
    for (const auto& h : r.hooks) hooked.insert(h.address);
    std::map<s32, size_t> type_of;   // type table index -> type definition
    for (size_t t = 0; t < md.typeCount(); ++t) type_of.emplace(md.type(t).byval_type, t);
    for (size_t t = 0; t < md.typeCount(); ++t) {
        const il2cpp::TypeDef n = md.type(t);
        const std::string ln = lower(n.name);
        if (!contains(ln, "achiev") && !contains(ln, "troph")) continue;
        const auto up = type_of.find(n.parent_type);
        if (up == type_of.end()) continue;
        for (size_t bt : {up->second}) {
            const il2cpp::TypeDef b = md.type(bt);
            std::vector<std::pair<u64, u64>> moves;   // empty override -> base code
            std::vector<std::string> names;
            size_t empty = 0, real = 0;
            for (u32 k = 0; k < n.method_count; ++k) {
                const il2cpp::MethodDef m = md.method(static_cast<size_t>(n.method_start) + k);
                if (m.name.empty() || m.name[0] == '.' || m.name[0] == '<' || (m.flags & 0x10)) continue;
                std::string why;
                const u64 at = unityCodeOf(img, md, m, why);
                if (!at) continue;
                if (img.rd32(at) != 0xD65F03C0u) {   // not empty: the class isn't only a stub
                    real += 1;
                    continue;
                }
                ++empty;
                if (hooked.count(at)) continue;      // the sink: hooked
                for (u32 j = 0; j < b.method_count; ++j) {
                    const il2cpp::MethodDef bm = md.method(static_cast<size_t>(b.method_start) + j);
                    if (bm.name != m.name || bm.param_count != m.param_count || (bm.flags & 0x400)) continue;
                    const u64 to = unityCodeOf(img, md, bm, why);
                    if (!to || img.rd32(to) == 0xD65F03C0u) continue;
                    moves.push_back({at, to});
                    names.push_back(m.name);
                    break;
                }
            }
            // A bare ret is often one body the linker shares between many empty functions: only an entry that one
            // method table slot points to and no bl reaches is this method's alone.
            if (!moves.empty()) {
                std::map<u64, u32> refs;
                for (const auto& mv : moves) refs[mv.first] = 0;
                for (const auto& x : img.relative) {
                    const auto it = refs.find(x.second);
                    if (it != refs.end()) ++it->second;
                }
                for (u64 a = img.text_off; a + 4 <= img.text_off + img.text_size; a += 4) {
                    const u32 i = img.rd32(a);
                    if ((i & 0xFC000000u) != 0x94000000u && (i & 0xFC000000u) != 0x14000000u) continue;
                    const auto it = refs.find(static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4));
                    if (it != refs.end()) it->second += 2;
                }
                size_t kept = 0;
                for (size_t k = 0; k < moves.size(); ++k) {
                    if (refs[moves[k].first] > 1) continue;   // shared
                    moves[kept] = moves[k];
                    names[kept++] = names[k];
                }
                if (kept < moves.size()) {
                    r.log.push_back("re-enable: " + n.full() + ": " + std::to_string(moves.size() - kept) +
                                    " empty method(s) share their code with others, left alone");
                }
                moves.resize(kept);
                names.resize(kept);
            }
            if (moves.size() < 3 || real > empty / 4) {
                if (!moves.empty()) {
                    r.log.push_back("re-enable: " + n.full() + " left alone (" + std::to_string(moves.size()) + " empty override(s), " +
                                    std::to_string(real) + " with code)");
                }
                continue;
            }
            std::string list;
            for (size_t k = 0; k < moves.size(); ++k) {
                std::vector<u8> branch;
                put32(branch, branchTo(moves[k].first, moves[k].second, 0x14000000u));
                ipsRecord(r.ips, moves[k].first, branch);
                if (k < 6) list += (k ? ", " : "") + names[k];
            }
            r.reenabled += (r.reenabled.empty() ? "" : "; ") + n.full() + " -> " + b.full() + " (" + std::to_string(moves.size()) + " methods)";
            r.log.push_back("re-enable: " + n.full() + " is an emptied " + b.full() + ": its " + std::to_string(moves.size()) +
                            " empty methods run the base's code again (" + list + (moves.size() > 6 ? ", ..." : "") + ")");
            break;
        }
    }
}

// After the unlock hooks: the resync methods nothing calls that reach one of them, each called from a method of
// the object it needs. Adds its cave and branch to r.ips (before EEOF) and moves `next` past it.
bool resyncName(const std::string& name) {
    static const char* const kVerbs[] = {"sync", "restore", "reapply", "resend", "retry", "refresh", "reconcile", "catchup", "missed", "verify"};
    static const char* const kNot[] = {"debug", "cheat", "test", "reset", "clear", "delete", "remove", "wipe"};
    const std::string l = lower(name);
    if (!contains(l, "achiev") && !contains(l, "troph")) return false;
    bool verb = false, bad = false;
    for (const char* w : kVerbs) verb |= contains(l, w);
    for (const char* w : kNot) bad |= contains(l, w);
    return verb && !bad;
}

static void addResync(const Image& img, const il2cpp::Metadata& md, Result& r, u64& next, u64 cave_end, u64 ram_end, u32 nbits) {
    std::vector<size_t> named;
    for (size_t i = 0; i < md.methodCount(); ++i) {
        const il2cpp::MethodDef m = md.method(i);
        if (m.declaring_type < 0 || m.param_count > 1 || (m.flags & 0x400)) continue;
        if (resyncName(m.name)) named.push_back(i);
    }
    if (named.empty()) return;
    std::set<u64> hooked;
    for (const auto& h : r.hooks) hooked.insert(h.address);
    std::map<u64, u32> callers;   // bl sites per target, all of .text
    for (u64 a = img.text_off; a + 4 <= img.text_off + img.text_size; a += 4) {
        const u32 i = img.rd32(a);
        if ((i & 0xFC000000u) == 0x94000000u) ++callers[static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4)];
    }
    // After the bits, and after the direct report's status words when there are some (before 0.16.7 both could
    // start at the same 16-byte boundary: a failed connect's result then read as "resync running", for good).
    const u64 state = r.report_status ? r.report_status + 16 : (r.bits + (nbits + 7) / 8 + 7) & ~7ull;
    for (size_t idx : named) {
        const il2cpp::MethodDef m = md.method(idx);
        const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
        std::string what = owner.full() + "." + m.name + "(";
        il2cpp::ParamDef p;
        if (m.param_count) {
            p = md.param(static_cast<size_t>(m.param_start));
            what += p.name;
        }
        what += ")";
        std::string reason;
        const u64 code = unityCodeOf(img, md, m, reason);
        if (!code) {
            r.log.push_back("resync: left out " + what + ": " + reason);
            continue;
        }
        if (callers.count(code)) {
            r.log.push_back("resync: " + what + " is called by the game (" + std::to_string(callers[code]) + " site(s)): it runs already");
            continue;
        }
        // It must reach an unlock hook, in its body or one call down.
        bool reaches = false;
        for (u64 t : callsFrom(img, code, 4096)) {
            if (hooked.count(t)) reaches = true;
            for (u64 u : reaches ? std::set<u64>() : callsFrom(img, t, 1024)) reaches |= hooked.count(u) > 0;
            if (reaches) break;
        }
        if (!reaches) {
            r.log.push_back("resync: left out " + what + ": doesn't reach an unlock hook");
            continue;
        }
        const bool is_static = m.flags & 0x10;
        const bool uses_this = !is_static && readsX0(img, code);
        // The trigger's type: the parameter's (its x0 is the argument), else the method's own (its x0 is `this`).
        s32 trigger_type = -1;
        if (m.param_count) {
            if (uses_this) {
                r.log.push_back("resync: left out " + what + ": needs both its object and its argument");
                continue;
            }
            for (size_t t = 0; t < md.typeCount() && trigger_type < 0; ++t) {
                if (md.type(t).byval_type == p.type) trigger_type = static_cast<s32>(t);
            }
            if (trigger_type < 0) {
                r.log.push_back("resync: left out " + what + ": its parameter isn't a class of the game");
                continue;
            }
        } else {
            trigger_type = m.declaring_type;
        }
        const il2cpp::TypeDef tt = md.type(static_cast<size_t>(trigger_type));
        u64 trigger = 0;
        u32 best_calls = 0;
        std::string trigger_name;
        for (u32 k = 0; k < tt.method_count; ++k) {
            const il2cpp::MethodDef c = md.method(static_cast<size_t>(tt.method_start) + k);
            if ((c.flags & 0x10) || (c.flags & 0x400) || c.name.empty() || c.name[0] == '.' || c.name[0] == '<' ||
                c.name == "Finalize") {
                continue;
            }
            std::string why2;
            const u64 at = unityCodeOf(img, md, c, why2);
            if (!at || at == code || hooked.count(at) || !movable(img.rd32(at))) continue;
            const auto it = callers.find(at);
            const u32 n = it == callers.end() ? 0 : it->second;
            if (n >= 2 && n > best_calls) {
                best_calls = n;
                trigger = at;
                trigger_name = tt.full() + "." + c.name;
            }
        }
        if (!trigger) {
            r.log.push_back("resync: left out " + what + ": no method of " + tt.full() + " runs often enough to call it from");
            continue;
        }
        if (state + 16 > ram_end) {
            r.log.push_back("resync: left out " + what + ": no room after the bits for its run counter");
            return;
        }
        // Arguments: static (arg, MethodInfo); instance (this, arg, MethodInfo).
        std::vector<u32> moves;
        if (m.param_count && is_static) {
            moves = {0xAA1F03E1u};                              // x0 = the object; x1 = 0
        } else if (m.param_count) {
            moves = {0xAA0003E1u, 0xAA1F03E0u, 0xAA1F03E2u};    // x1 = the object; x0 = 0 (unused); x2 = 0
        } else if (is_static) {
            moves = {0xAA1F03E0u};                              // x0 = 0
        } else {
            moves = {0xAA1F03E1u};                              // x0 = this; x1 = 0
        }
        const u64 cave = next;
        const std::vector<u32> cc = resyncCaveCode(cave, state, code, moves, img.rd32(trigger), trigger + 4);
        if (cave + cc.size() * 4 > cave_end) {
            r.log.push_back("resync: left out " + what + ": no room after .text");
            return;
        }
        std::vector<u8> bytes, branch;
        for (u32 w : cc) put32(bytes, w);
        ipsRecord(r.ips, cave, bytes);
        put32(branch, 0x14000000u | (static_cast<u32>((static_cast<s64>(cave) - static_cast<s64>(trigger)) / 4) & 0x3FFFFFFu));
        ipsRecord(r.ips, trigger, branch);
        next = (cave + cc.size() * 4 + 15) & ~15ull;
        r.resync = what + " at " + hexOf(code) + ", from " + trigger_name + " at " + hexOf(trigger);
        r.resync_state = state;
        r.log.push_back("resync: " + what + " at " + hexOf(code) + ": nothing calls it on Switch and it reaches an unlock hook; "
                        "called from " + trigger_name + " at " + hexOf(trigger) + " (" + std::to_string(best_calls) +
                        " callers) on its 16th, 256th, 4096th... run; run counter at main+" + hexOf(state));
        return;   // one is enough
    }
}

// The registers one instruction reads and the one it writes (-1 none), for the common data-processing, load / store,
// move and compare-and-branch forms; others read and write nothing as far as this knows. stop: a branch, call or return.
static void regAccess(u32 i, std::vector<unsigned>& reads, int& write, bool& stop) {
    const unsigned rd = i & 31, rn = (i >> 5) & 31, rm = (i >> 16) & 31, rt2 = (i >> 10) & 31;
    reads.clear();
    write = -1;
    stop = false;
    if ((i & 0x7C000000u) == 0x14000000u || (i & 0xFFFFFC1Fu) == 0xD65F0000u || (i & 0xFE000000u) == 0xD6000000u) {
        stop = true;   // b / bl / ret / br / blr
    } else if ((i & 0x1F000000u) == 0x0A000000u || (i & 0x1F000000u) == 0x0B000000u) {   // logical / add-sub, register
        reads = {rn, rm};   // mov wD, wM is orr wD, wzr, wM: register 31 is never counted
        write = static_cast<int>(rd);
    } else if ((i & 0x1F000000u) == 0x11000000u || (i & 0x1F800000u) == 0x12000000u || (i & 0x1F800000u) == 0x13000000u) {
        reads = {rn};   // add / sub immediate, logical immediate, bitfield (sxtw, lsl)
        write = static_cast<int>(rd);
    } else if ((i & 0x1F800000u) == 0x12800000u) {   // movn / movz / movk
        if (((i >> 29) & 3) == 3) reads = {rd};
        write = static_cast<int>(rd);
    } else if ((i & 0x1F000000u) == 0x10000000u) {   // adr / adrp
        write = static_cast<int>(rd);
    } else if ((i & 0x1F000000u) == 0x1B000000u) {   // madd / msub ...
        reads = {rn, rm, rt2};
        write = static_cast<int>(rd);
    } else if ((i & 0x1FE00000u) == 0x1A800000u) {   // csel ...
        reads = {rn, rm};
        write = static_cast<int>(rd);
    } else if ((i & 0x7E000000u) == 0x34000000u || (i & 0x7E000000u) == 0x36000000u) {   // cbz / cbnz / tbz / tbnz
        reads = {rd};
    } else if ((i & 0x3A000000u) == 0x28000000u) {   // load / store pair (general registers only)
        reads = {rn};
        if ((i & (1u << 26)) == 0) {
            if (i & (1u << 22)) write = static_cast<int>(rd);   // (the second register: rarely the one asked about)
            else reads.insert(reads.end(), {rd, rt2});
        }
    } else if ((i & 0x3B000000u) == 0x39000000u || (i & 0x3B200000u) == 0x38000000u || (i & 0x3B200C00u) == 0x38200800u) {
        const bool vector = (i & (1u << 26)) != 0;
        const bool load = ((i >> 22) & 3) != 0;
        reads = {rn};
        if ((i & 0x3B200C00u) == 0x38200800u) reads.push_back(rm);
        if (!vector) {
            if (load) write = static_cast<int>(rd);
            else reads.push_back(rd);
        }
    }
}

// Which comes first in a function's straight-line start for register x<reg> / w<reg>: a read ('r'), a write ('w'),
// or neither (0) before the first call, return or unconditional branch (at most 32 instructions).
static char firstAccess(const Image& img, u64 addr, unsigned reg) {
    const u64 end = img.text_off + img.text_size;
    std::vector<unsigned> reads;
    int write;
    bool stop;
    for (int n = 0; n < 32 && addr + 4 <= end; ++n, addr += 4) {
        regAccess(img.rd32(addr), reads, write, stop);
        if (stop) return 0;
        for (unsigned x : reads) {
            if (x == reg && x != 31) return 'r';
        }
        if (write == static_cast<int>(reg)) return 'w';
    }
    return 0;
}

// Old il2cpp (Unity 2018 and earlier) compiles a static method with an unused first parameter (__this, always null):
// its arguments start one register later. Seen from the code: the expected register isn't read first and the next
// one is (Phoenix Wright Trilogy: TrophyCtrl.set_tropthy(int) reads w1, its callers zero x0).
static u32 staticArgRegister(const Image& img, u64 addr, u32 reg) {
    return firstAccess(img, addr, reg) != 'r' && firstAccess(img, addr, reg + 1) == 'r' ? reg + 1 : reg;
}

// Does the function at addr set a flag array's element at the index in w<reg> to 1 (array[id] = true): sxtw of the
// id (or a copy of it), added to the array, then a strb / str of a register holding 1 at the element data (+0x20 in a
// managed array)? How a game records an unlock in its own trophy table (Phoenix Wright Trilogy: TrophyCtrl.set_tropthy
// sets trophy_work[id], skips one already set). Scans to the first ret, at most 400 instructions.
static bool setsFlagByParam(const Image& img, u64 addr, u32 reg) {
    const u64 end = img.text_off + img.text_size;
    u32 id = 1u << reg, index = 0, element = 0, one = 0;
    for (int n = 0; n < 400 && addr + 4 <= end; ++n, addr += 4) {
        const u32 i = img.rd32(addr);
        const unsigned rd = i & 31, rn = (i >> 5) & 31, rm = (i >> 16) & 31;
        if (i == 0xD65F03C0u) break;
        if ((i & 0x7C000000u) == 0x14000000u && (i >> 31)) {   // a call: the scratch registers are lost
            const u32 keep = 0xFFF80000u;                         // x19 and up survive
            id &= keep, index &= keep, element &= keep, one &= keep;
            continue;
        }
        const u32 bit = rd < 31 ? 1u << rd : 0;
        auto clear = [&]() { id &= ~bit, index &= ~bit, element &= ~bit, one &= ~bit; };
        if ((i & 0x7FE0FFE0u) == 0x2A0003E0u) {   // mov wD, wM
            const bool from_id = (id >> rm) & 1;
            clear();
            if (from_id) id |= bit;
        } else if ((i & 0xFFFFFC00u) == 0x93407C00u) {   // sxtw xD, wN
            const bool from_id = (id >> rn) & 1;
            clear();
            if (from_id) index |= bit;
        } else if ((i & 0xFFE0FC00u) == 0x8B000000u) {   // add xD, xN, xM
            const bool ok = ((index >> rm) & 1) || ((index >> rn) & 1);
            clear();
            if (ok) element |= bit;
        } else if (i == (0x320003E0u | rd) || i == (0x52800020u | rd)) {   // orr wD, wzr, #1 / mov wD, #1
            clear();
            one |= bit;
        } else if ((i & 0xFFC00000u) == 0x39000000u && ((i >> 10) & 0xFFF) == 0x20) {   // strb wT, [xN, #0x20]
            if (((element >> rn) & 1) && ((one >> rd) & 1)) return true;
        } else if ((i & 0xFFC00000u) == 0xB9000000u && ((i >> 10) & 0xFFF) == 0x8) {   // str wT, [xN, #0x20]
            if (((element >> rn) & 1) && ((one >> rd) & 1)) return true;
        } else {
            std::vector<unsigned> reads;
            int write;
            bool stop;
            regAccess(i, reads, write, stop);
            if (write >= 0 && write < 31) {
                const u32 w = 1u << write;
                id &= ~w, index &= ~w, element &= ~w, one &= ~w;   // anything else writing the register
            }
        }
    }
    return false;
}

Result make(const std::string& main_nso, const std::vector<u8>& metadata, const std::vector<std::string>& string_ids, size_t list_ids) {
    Result r;
    r.engine = metadata.empty() ? "unreal" : "unity";
    Image img;
    if (!loadImage(main_nso, img, r.why)) return r;
    {
        int n = 32;
        while (n > 8 && img.build_id[n - 1] == 0) --n;
        char b[3];
        for (int i = 0; i < n; ++i) {
            std::snprintf(b, sizeof(b), "%02X", img.build_id[i]);
            r.build_id_full += b;
            if (i < 8) r.build_id += b;
        }
    }
    r.log.push_back("main: build " + r.build_id_full + ", " + std::to_string(img.relative.size()) +
                    " relocations, .text ends " + hexOf(img.text_off + img.text_size) + ", .bss ends " + hexOf(img.end));

    // Free space: code after .text (up to .rodata), the counter + bit array after .bss (up to the page end).
    u64 cave_start = (img.text_off + img.text_size + 15) & ~15ull;
    u64 cave_end = img.ro_off;
    u64 spare_entry = 0;   // a debug function giving its bytes to the hook code (its entry becomes a ret), 0 none
    const u64 ram_end = img.mapped;

    struct Candidate {
        Target t;
        int rank = 0;
    };
    // The platform layer first (the last call before the console's own service), then plain unlock verbs.
    auto rankOf = [](const std::string& name, const std::string& owner) {
        const std::string l = lower(name);
        const int platform = (contains(lower(owner), "platform") ? 4 : 0) - (otherPlatform(owner) ? 8 : 0);
        return platform + (contains(l, "unlock") || contains(l, "trigger") || contains(l, "award") || contains(l, "grant") ? 2 : 1) +
               (analyzer::achievementWord(l) ? 1 : 0);
    };
    std::vector<Candidate> best;
    std::vector<il2cpp::EnumMember> best_members;
    std::string best_enum;
    std::vector<std::string> ids;

    u64 name_blocks = 0;   // Unreal names: the name pool's blocks (the hooks read an FName)
    il2cpp::Metadata md;
    if (metadata.empty()) {
        // Unreal Engine: UFUNCTIONs that unlock and take an achievement enum, from the reflection data in main.
        std::vector<UeEnum> enums;
        std::vector<UeFunction> functions;
        unrealReflection(img, enums, functions);
        for (const UeEnum& e : ueAchievementEnums(enums, r.log)) {
            r.log.push_back("enum " + e.name + ": " + std::to_string(e.members.size()) + " achievements");
            if (e.members.size() > best_members.size()) {
                best_members = e.members;
                best_enum = e.name;
            }
        }
        if (best_enum.empty()) {
            // The engine's own Blueprint node WriteAchievementProgress(ctx, pc, FName name, float percent, tag): its
            // C++ function, from its exec thunk; the name is read from the name pool in the hook.
            for (const UeFunction& f : functions) {
                if (f.name != "WriteAchievementProgress") continue;
                const u64 addr = thunkFinalCall(img, f.thunk);
                if (!addr || addr < img.text_off || addr >= img.text_off + img.text_size) {
                    r.log.push_back("  left out WriteAchievementProgress: its thunk (" + hexOf(f.thunk) + ") ends with no call taking x2");
                    continue;
                }
                const u32 first = img.rd32(addr);
                if (!movable(first) || first == 0xD65F03C0u) {
                    r.log.push_back("  left out WriteAchievementProgress at " + hexOf(addr) + ": its first instruction can't be moved");
                    continue;
                }
                if (std::any_of(best.begin(), best.end(), [&](const Candidate& b) { return b.t.address == addr; })) continue;
                Candidate cand;
                cand.t.method = "UAchievementWriteCallbackProxy::WriteAchievementProgress(AchievementName)";
                cand.t.address = addr;
                cand.t.arg_register = 2;
                cand.t.first_instruction = first;
                cand.rank = 3;
                r.log.push_back("  candidate " + cand.t.method + " at " + hexOf(addr) + " (thunk " + hexOf(f.thunk) + ", x2)");
                best.push_back(cand);
            }
            if (!best.empty()) {
                name_blocks = ueNameBlocks(img, r.log);
                for (const auto& s : string_ids) {
                    if (!s.empty() && s.size() < 256 && std::find(ids.begin(), ids.end(), s) == ids.end()) ids.push_back(s);
                }
                if (!name_blocks) {
                    best.clear();
                    ids.clear();
                } else if (ids.empty()) {
                    r.log.push_back("WriteAchievementProgress unlocks by name, but no names are known: add its PC list (tools/fetch_steam.py)");
                    best.clear();
                    name_blocks = 0;
                } else {
                    r.log.push_back("string ids: " + std::to_string(ids.size()) + " known names (PC list and ids found in the game)");
                }
            }
        }
        if (best_enum.empty() && !name_blocks) {
            // Any engine: exported symbols, or the known ids passed as strings.
            Result n = makeNative(main_nso, string_ids);
            n.log.insert(n.log.begin(), functions.empty() && enums.empty()
                                            ? "no Unreal reflection data and no global-metadata.dat: looking for any engine's unlock"
                                            : "no achievement enum in the game's Unreal reflection data: looking for any engine's unlock");
            n.log.insert(n.log.begin(), r.log.begin(), r.log.end());
            return n;
        }
        if (!name_blocks) {
        // Each thunk's callee; then how often each callee is called or pointed to (ICF can merge empty functions).
        std::vector<std::pair<UeFunction, std::pair<u64, u32>>> calls;
        for (const UeFunction& f : functions) {
            std::string reason;
            if (!unlockingName(f.name, std::string(), reason)) {
                r.log.push_back("  left out " + f.name + ": " + reason);
                continue;
            }
            u32 reg = 0;
            const u64 target = thunkTarget(img, f.thunk, reg);
            if (!target || target < img.text_off || target >= img.text_off + img.text_size) {
                r.log.push_back("  left out " + f.name + ": its thunk (" + hexOf(f.thunk) + ") passes no byte to a function");
                continue;
            }
            calls.push_back({f, {target, reg}});
        }
        std::vector<std::pair<u64, u32>> refs;
        for (const auto& c : calls) refs.push_back({c.second.first, 0});
        std::sort(refs.begin(), refs.end());
        auto bump = [&](u64 t) {
            auto it = std::lower_bound(refs.begin(), refs.end(), std::make_pair(t, 0u));
            if (it != refs.end() && it->first == t) ++it->second;
        };
        for (u64 a = img.text_off; !refs.empty() && a < img.text_off + img.text_size; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0x7C000000u) == 0x14000000u) bump(a + branchOffset(w));
        }
        for (const auto& rel : img.relative) {
            if (rel.second >= img.text_off && rel.second < img.text_off + img.text_size) bump(rel.second);
        }
        const Relocs sorted(img);
        for (const auto& c : calls) {
            const u64 addr = c.second.first;
            const u32 n = std::lower_bound(refs.begin(), refs.end(), std::make_pair(addr, 0u))->second;
            const std::string what = c.first.name + "(" + best_enum + ")";   // renamed below with the parameter
            if (n > 2) {
                r.log.push_back("  left out " + what + ": its code at " + hexOf(addr) + " is reached from " +
                                std::to_string(n) + " places (shared)");
                continue;
            }
            // Its parameter must be of the achievement enum (UHT's parameter list says so).
            const std::string param = ueEnumParam(img, sorted, c.first.name, best_enum);
            if (param.empty()) {
                r.log.push_back("  left out " + c.first.name + ": no parameter of type " + best_enum);
                continue;
            }
            const u32 first = img.rd32(addr);
            if (!movable(first)) {
                r.log.push_back("  left out " + what + ": starts with a PC-relative instruction");
                continue;
            }
            Candidate cand;
            cand.t.method = c.first.name + "(" + param + ")";
            cand.t.address = addr;
            cand.t.arg_register = c.second.second;
            cand.t.first_instruction = first;
            cand.rank = rankOf(c.first.name, std::string());
            if (std::any_of(best.begin(), best.end(), [&](const Candidate& b) { return b.t.address == addr; })) continue;
            r.log.push_back("  candidate " + what + " at " + hexOf(addr) + " (thunk " + hexOf(c.first.thunk) + ", w" +
                            std::to_string(cand.t.arg_register) + ")" + (first == 0xD65F03C0u ? ", an empty stub on Switch" : ""));
            best.push_back(cand);
        }
        if (best.empty()) {
            // No UFUNCTION takes it: the game's own C++ code unlocks by number (a range check where it names it).
            s64 last = 0;
            for (const auto& m : best_members) last = std::max(last, m.value);
            for (const Target& t : ueRangeSites(img, best_enum, last, r.log)) {
                Candidate cand;
                cand.t = t;
                cand.rank = 2;
                best.push_back(cand);
            }
        }
        if (best.empty()) {
            r.why = "no Unreal function that unlocks passes an achievement enum (see the log)";
            return r;
        }
        }   // !name_blocks
    } else {
    if (!md.load(metadata, r.why)) return r;
    if (!md.tokensUsable() && !md.methodIndexUsable()) {
        r.why = "metadata v" + std::to_string(md.version()) + ": its methods couldn't be read";
        return r;
    }

    // Where a method's code is: v24.2+ per image (CodeGenModule, row = token), before one table for all.
    Module global;
    if (md.methodIndexUsable()) {
        s32 top = -1;
        for (size_t i = 0; i < md.methodCount(); ++i) top = std::max(top, md.method(i).method_index);
        if (!findGlobalTable(img, static_cast<u32>(top + 1), global)) {
            r.why = "metadata v" + std::to_string(md.version()) + ": the method pointer table (" +
                    std::to_string(top + 1) + " methods) wasn't found in main";
            return r;
        }
        r.log.push_back("method pointers: one table of " + std::to_string(global.count) + " at main+" + hexOf(global.pointers));
    }
    std::vector<std::pair<std::string, Module>> modules;
    // 0 = no code; out-of-range / shared code give a reason.
    auto codeOf = [&](const il2cpp::MethodDef& m, std::string& reason) -> u64 {
        Module mod;
        u64 slot;
        if (md.methodIndexUsable()) {
            if (m.method_index < 0 || static_cast<u32>(m.method_index) >= global.count) {
                reason = "no code on Switch";
                return 0;
            }
            mod = global;
            slot = static_cast<u32>(m.method_index);
        } else {
            const std::string image = md.imageOfType(m.declaring_type);
            auto it = std::find_if(modules.begin(), modules.end(), [&](const auto& p) { return p.first == image; });
            if (it != modules.end()) {
                mod = it->second;
            } else {
                findModule(img, image, mod);
                modules.emplace_back(image, mod);
            }
            const u32 row = m.token & 0xFFFFFF;
            if (mod.count == 0 || row == 0 || row > mod.count) {
                reason = "no method table for " + image;
                return 0;
            }
            slot = row - 1;
        }
        const u64 addr = img.rd64(mod.pointers + slot * 8);
        if (addr == 0 || addr < img.text_off || addr >= img.text_off + img.text_size) {
            reason = "no code on Switch";
            return 0;
        }
        size_t shared = 0;
        for (u32 k = 0; k < mod.count; ++k) shared += img.rd64(mod.pointers + k * 8ull) == addr;
        if (shared > 1) {
            reason = "its code is shared with other methods";
            return 0;
        }
        if (!movable(img.rd32(addr))) {
            char hx[16];
            std::snprintf(hx, sizeof(hx), "%08X", img.rd32(addr));
            reason = std::string("starts with a PC-relative instruction (") + hx + ")";
            return 0;
        }
        return addr;
    };

    // Goldberg-like: another platform's unlock (SteamAchievements.Unlock, PS4Trophies.Award...) is kept when the
    // game's own code calls it on Switch (a b / bl from a method of a class that isn't another platform's: the port
    // runs that backend over a Switch stub). Calls only from other platforms' code or an SDK's sample scripts (SIGNALIS:
    // the Xbox GDK wrapper, called by UnlockAchievementSampleLogic) are dead on Switch. Those kept rank after every other candidate.
    std::map<u64, std::vector<u64>> callers;   // target -> call sites
    std::vector<std::pair<u64, std::string>> owner_at;   // method code address -> its class, sorted
    bool callers_known = false;
    auto ensureCallers = [&]() {
        if (!callers_known) {
            callers_known = true;
            for (u64 a = img.text_off; a + 4 <= img.text_off + img.text_size; a += 4) {
                const u32 i = img.rd32(a);
                if ((i & 0x7C000000u) == 0x14000000u) {
                    callers[static_cast<u64>(static_cast<s64>(a) + signExtend(i & 0x3FFFFFFu, 26) * 4)].push_back(a);
                }
            }
            for (size_t k = 0; k < md.methodCount(); ++k) {
                const il2cpp::MethodDef x = md.method(k);
                if (x.declaring_type < 0) continue;
                std::string why;
                const u64 at = codeOf(x, why);
                if (at) owner_at.emplace_back(at, md.type(static_cast<size_t>(x.declaring_type)).full());
            }
            std::sort(owner_at.begin(), owner_at.end());
        }
    };
    // An empty method (just ret) that no code calls or jumps to, and not virtual: the compiler dropped the calls to it
    // (Phoenix Wright Trilogy's TrophyManager.UnlockTrophy, emptied on Switch): a hook there never runs. Virtual ones
    // stay (called through the vtable: Ultimate Chicken Horse's NoAchievementChecker).
    auto deadStub = [&](const il2cpp::MethodDef& m, u64 addr) {
        if (img.rd32(addr) != 0xD65F03C0u || (m.flags & 0x40)) return false;
        ensureCallers();
        return callers.find(addr) == callers.end();
    };
    // The register of parameter k (0-based): x(k+1) after `this`; static methods from x(k), or x(k+1) for old il2cpp.
    auto argOf = [&](const il2cpp::MethodDef& m, u64 addr, u32 k) -> u32 {
        return (m.flags & 0x10) ? staticArgRegister(img, addr, k) : k + 1;
    };
    auto unlocks = [&](const il2cpp::MethodDef& m, const std::string& owner, std::string& reason) {
        if (unlockingName(m.name, owner, reason)) return true;
        if (reason != "other platform's code") return false;
        ensureCallers();
        std::string why;
        const u64 addr = codeOf(m, why);
        const auto it = addr ? callers.find(addr) : callers.end();
        if (it == callers.end()) return false;
        for (u64 site : it->second) {
            auto o = std::upper_bound(owner_at.begin(), owner_at.end(), std::make_pair(site, std::string("\xff")));
            if (o == owner_at.begin()) continue;
            --o;
            const std::string lo = lower(o->second);
            if (otherPlatform(o->second) || contains(lo, "sample") || contains(lo, "example") || contains(lo, "demo") ||
                contains(lo, "test")) {
                continue;   // an SDK's sample scripts call it, not the game
            }
            r.log.push_back("  kept " + owner + "." + m.name + ": another platform's code, called by " + o->second);
            reason.clear();
            return true;
        }
        return false;
    };

    // Does this metadata belong to this main? Most property accessors are a load or store through x0 and a ret: at
    // the right slots far more of them are than one or two slots off. A base game's metadata with an update's main
    // (the update's RomFS couldn't be read) gives no such peak: the hooks would patch other functions.
    {
        auto slotCode = [&](const il2cpp::MethodDef& m, s64 d) -> u64 {
            Module mod;
            s64 slot;
            if (md.methodIndexUsable()) {
                if (m.method_index < 0) return 0;
                mod = global;
                slot = m.method_index + d;
            } else {
                const std::string image = md.imageOfType(m.declaring_type);
                auto it = std::find_if(modules.begin(), modules.end(), [&](const auto& p) { return p.first == image; });
                if (it != modules.end()) {
                    mod = it->second;
                } else {
                    findModule(img, image, mod);
                    modules.emplace_back(image, mod);
                }
                slot = static_cast<s64>(m.token & 0xFFFFFF) - 1 + d;
            }
            if (mod.count == 0 || slot < 0 || slot >= static_cast<s64>(mod.count)) return 0;
            return img.rd64(mod.pointers + static_cast<u64>(slot) * 8);
        };
        auto accessor = [&](u64 a) {
            if (a < img.text_off || a + 8 > img.text_off + img.text_size) return false;
            const u32 w = img.rd32(a);
            return img.rd32(a + 4) == 0xD65F03C0u && (w & 0x3B000000u) == 0x39000000u && ((w >> 5) & 31) == 0;
        };
        size_t at[5] = {}, sampled = 0;
        for (size_t i = 0; i < md.methodCount() && sampled < 4000; ++i) {
            const il2cpp::MethodDef m = md.method(i);
            if (m.name.compare(0, 4, "get_") != 0 && m.name.compare(0, 4, "set_") != 0) continue;
            ++sampled;
            for (s64 d = -2; d <= 2; ++d) at[d + 2] += accessor(slotCode(m, d));
        }
        // Exact when the tables are known: one slot per method index (v24.0 / 24.1), per method of each image
        // (later). Otherwise the accessors' peak at their own slot.
        std::string mismatch;
        bool counted = false;
        if (md.methodIndexUsable()) {
            s32 top = -1;
            for (size_t i = 0; i < md.methodCount(); ++i) top = std::max(top, md.method(i).method_index);
            counted = true;
            if (static_cast<u64>(top) + 1 != global.count)
                mismatch = std::to_string(top + 1) + " method indexes in the metadata, " + std::to_string(global.count) + " in main";
        } else {
            std::map<std::string, size_t> per_image;
            for (size_t i = 0; i < md.methodCount(); ++i) ++per_image[md.imageOfType(md.method(i).declaring_type)];
            for (const auto& im : per_image) {
                Module mod;
                if (im.first.empty() || !findModule(img, im.first, mod) || mod.count == 0) continue;
                counted = true;
                if (mod.count != im.second && mismatch.empty())
                    mismatch = im.first + ": " + std::to_string(im.second) + " methods in the metadata, " +
                               std::to_string(mod.count) + " in main";
            }
        }
        const size_t off = std::max({at[0], at[1], at[3], at[4]});
        if (counted) {
            addCheck(r, "metadata", mismatch.empty(), mismatch.empty() ? "method counts match main" : "method count mismatch: " + mismatch);
        } else if (sampled >= 200) {
            addCheck(r, "metadata", !(at[2] * 10 < off * 11),
                     std::to_string(at[2]) + " of " + std::to_string(sampled) + " accessors at their slot, " + std::to_string(off) +
                         " off (no method table to count)");
        }
        r.log.push_back("metadata check: " + std::to_string(at[2]) + " of " + std::to_string(sampled) +
                        " property accessors are one load / store at their slot, " + std::to_string(off) + " at most one or two off" +
                        (counted ? mismatch.empty() ? "; method counts match" : "; " + mismatch : ""));
        if ((counted && !mismatch.empty()) || (!counted && sampled >= 200 && at[2] * 10 < off * 11)) {
            r.why = "global-metadata.dat doesn't match main (probably the base game's, with the update's main): start the "
                    "game, open TrophyNX from the album, then Scout > Tools > Check the running game to take it from the game's memory, then analyze again";
            return r;
        }
    }

    // 1. Methods taking an achievement enum.
    for (const il2cpp::Enum& e : md.enums()) {
        const std::string full = e.ns.empty() ? e.name : e.ns + "." + e.name;
        if (!analyzer::isAchievementEnumName(e.name) && !analyzer::isAchievementEnumName(e.ns)) continue;
        std::vector<il2cpp::EnumMember> members;
        for (const auto& m : e.members) {
            if (!analyzer::isSentinelMember(m.name) && m.value >= 0 && m.value <= kMaxValue) members.push_back(m);
        }
        if (members.size() < 2) continue;
        const s32 byval = md.type(static_cast<size_t>(e.type_index)).byval_type;
        r.log.push_back("enum " + full + ": " + std::to_string(members.size()) + " achievements");

        std::vector<Candidate> found;
        for (size_t i = 0; i < md.methodCount(); ++i) {
            const il2cpp::MethodDef m = md.method(i);
            if (m.param_count < 1 || md.param(static_cast<size_t>(m.param_start)).type != byval) continue;
            const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
            Candidate c;
            c.t.method = owner.full() + "." + m.name + "(" + md.param(static_cast<size_t>(m.param_start)).name + ")";
            std::string reason;
            if (!unlocks(m, owner.full(), reason)) {
                r.log.push_back("  left out " + c.t.method + ": " + reason);
                continue;
            }
            if (m.flags & 0x400) {
                r.log.push_back("  left out " + c.t.method + ": abstract");
                continue;
            }
            const u64 addr = codeOf(m, reason);
            if (!addr) {
                r.log.push_back("  left out " + c.t.method + ": " + reason);
                continue;
            }
            if (deadStub(m, addr)) {
                r.log.push_back("  left out " + c.t.method + ": empty and never called (the calls to it were compiled away)");
                continue;
            }
            c.t.address = addr;
            c.t.arg_register = argOf(m, addr, 0);   // instance methods get `this` in x0
            c.t.first_instruction = img.rd32(addr);
            c.rank = rankOf(m.name, owner.full());
            r.log.push_back("  candidate " + c.t.method + " at " + hexOf(addr) +
                            ((m.flags & 0x10) && c.t.arg_register ? " (static, after an unused x0)" : ""));
            found.push_back(c);
        }
        if (found.size() > best.size() || (!found.empty() && found.size() == best.size() && members.size() > best_members.size())) {
            best = found;
            best_members = members;
            best_enum = full;
        }
    }

    // Names for by-name / by-object hooks. Besides the PC list's ids, the C# literals the game's code passes: to the
    // hooked methods (`hooked`) and to every method of an achievement class whose first parameter is a string named
    // like an id or a key (lookups like SUPERHOT's SystemAchievementManager.get_Item(key): only read, never hooked).
    // When the game passes names of its own and none is a PC id (SUPERHOT: "bullet_to_bullet", Steam
    // ACH_BULLET_SHOT), those are the names: the PC entries are matched to them afterwards, by words.
    auto takeNames = [&](std::vector<std::pair<u64, u32>> targets) {
        s32 str_type = -1;
        for (size_t t = 0; t < md.typeCount() && str_type < 0; ++t) {
            const il2cpp::TypeDef td = md.type(t);
            if (td.name == "String" && td.ns == "System") str_type = td.byval_type;
        }
        for (size_t i = 0; i < md.methodCount() && str_type >= 0; ++i) {
            const il2cpp::MethodDef m = md.method(i);
            if (m.param_count < 1 || m.param_count > 2 || (m.flags & 0x400) || m.declaring_type < 0) continue;
            const il2cpp::ParamDef p = md.param(static_cast<size_t>(m.param_start));
            const std::string pl = lower(p.name);
            if (p.type != str_type || !(idLikeParam(p.name) || pl == "key" || endsWith(pl, "key") || pl == "name")) continue;
            const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
            if (!analyzer::achievementWord(lower(owner.full() + "." + m.name))) continue;
            std::string why;
            const u64 addr = codeOf(m, why);
            if (addr) targets.emplace_back(addr, (m.flags & 0x10) ? 0 : 1);
        }
        std::sort(targets.begin(), targets.end());
        targets.erase(std::unique(targets.begin(), targets.end(), [](const auto& a, const auto& b) { return a.first == b.first; }),
                      targets.end());
        size_t calls = 0, resolved = 0;
        std::vector<std::string> passed = literalArgs(img, Relocs(img), md, targets, r.log, &calls, &resolved);
        // A name set, not a few stray literals (SIGNALIS: "bad", "die", "gun" in 4 of 20 calls): 4 names or more,
        // from at least half the calls.
        if (passed.size() < 4 || resolved * 2 < calls) {
            if (!passed.empty()) r.log.push_back("  too few to be the game's names: not used");
            passed.clear();
        }
        // The PC ids anywhere in the game's literals (SIGNALIS passes 3 literals itself, its 13 Steam ids otherwise):
        // then they are the game's names, and the literals passed only add to them.
        bool pc_in_game = false, any_pc = false;
        {
            std::set<std::string> want;
            for (const auto& x : string_ids) {
                if (!x.empty()) want.insert(x);
            }
            any_pc = !want.empty();
            for (size_t k = 0; k < md.literalCount() && !want.empty() && !pc_in_game; ++k) {
                pc_in_game = want.count(md.literal(static_cast<u32>(k))) != 0;
            }
        }
        if (passed.size() >= 2 && !pc_in_game) {
            ids = passed;
            std::string some;
            for (size_t k = 0; k < passed.size() && k < 4; ++k) some += (k ? ", " : "") + passed[k];
            r.log.push_back("the game passes its own names (" + some + (passed.size() > 4 ? ", ..." : "") + ")" +
                            (any_pc ? ", not the PC list's ids: hooked by those" : ""));
            return;
        }
        for (const auto& x : string_ids) {
            if (!x.empty() && x.size() < 256 && std::find(ids.begin(), ids.end(), x) == ids.end()) ids.push_back(x);
        }
        if (ids.empty()) ids = passed;
    };

    // 1b. Methods taking an achievement object whose id is a string field (TKoU's UnlockAchievement(AchievementData),
    //     DAVE THE DIVER), or such an object's own Unlock(): the field from its getter (get_Id: ldr x0, [x0, #off]).
    //     Taken over an enum whose methods don't say unlock / award / grant (DAVE's event-trigger enum).
    std::vector<Candidate> by_object;
    {
        std::map<s32, size_t> type_of;
        s32 bool_type = -2;
        for (size_t t = 0; t < md.typeCount(); ++t) {
            const il2cpp::TypeDef td = md.type(t);
            type_of.emplace(td.byval_type, t);
            if (td.name == "Boolean" && td.ns == "System") bool_type = td.byval_type;
        }
        std::map<size_t, s32> field_of;   // type -> id field offset (-1: none)
        const Relocs rel_obj(img);
        u64 md_reg = 0;         // Il2CppMetadataRegistration, looked up on first need
        bool md_reg_known = false;
        auto idField = [&](size_t t) -> s32 {
            const auto it = field_of.find(t);
            if (it != field_of.end()) return it->second;
            static const char* const kIdNames[] = {"get_Id", "get_ID", "get_ApiName", "get_ApiId", "get_AchievementId",
                                                   "get_AchievementID", "get_SteamId", "get_SteamID", "get_Key",
                                                   "get_PlatformId", "get_Identifier", "get_InternalName"};
            const size_t kNamed = sizeof(kIdNames) / sizeof(kIdNames[0]);
            s32 best_off = -1;
            size_t best_rank = 99;
            // The type, then its base classes (Nine Sols: AchievementData : GameFlagDescriptable : GameFlagBase).
            std::vector<size_t> chain{t};
            for (int g = 0; g < 6; ++g) {
                const auto up = type_of.find(md.type(chain.back()).parent_type);
                if (up == type_of.end() || md.type(up->second).ns == "UnityEngine" || md.type(up->second).ns == "System") break;
                chain.push_back(up->second);
            }
            for (size_t tt : chain) {
            const il2cpp::TypeDef td = md.type(tt);
            for (u32 k = 0; k < td.method_count; ++k) {
                const il2cpp::MethodDef g = md.method(static_cast<size_t>(td.method_start) + k);
                if (g.param_count || (g.flags & 0x10)) continue;
                for (size_t n = 0; n <= kNamed; ++n) {
                    const bool named = n < kNamed && g.name == kIdNames[n];
                    const bool ends_id = n == kNamed && g.name.rfind("get_", 0) == 0 && g.name.size() > 6 &&
                                         (endsWith(g.name, "Id") || endsWith(g.name, "ID"));   // get_GetSaveID: last
                    if (!(named || ends_id) || n >= best_rank) continue;
                    std::string why;
                    const u64 at = codeOf(g, why);
                    if (!at) continue;
                    const u32 ld = img.rd32(at);
                    if ((ld & 0xFFC003FFu) != 0xF9400000u || img.rd32(at + 4) != 0xD65F03C0u) continue;   // ldr x0, [x0, #off]; ret
                    best_off = static_cast<s32>(((ld >> 10) & 0xFFF) * 8);
                    best_rank = n;
                }
            }
            }
            // No getter: a plain string field with such a name (SUPERHOT's SystemAchievement.Key, the platform
            // object every unlock reaches), its offset from the binary's fieldOffsets.
            if (best_off < 0) {
                if (!md_reg_known) {
                    md_reg_known = true;
                    md_reg = metadataRegistration(img, rel_obj, md.typeCount());
                }
                static const char* const kFieldNames[] = {"id", "key", "apiname", "apiid", "achievementid", "steamid",
                                                          "platformid", "identifier", "internalname", "achievementkey"};
                // Then another platform's id for it (SteamId, XboxAch_ID, GogAchievementName...): the same names
                // on every store, so a PC or console list matches them.
                auto platformId = [](std::string l) {
                    l.erase(std::remove(l.begin(), l.end(), '_'), l.end());
                    static const char* const kStores[] = {"steam", "xbox", "xbl", "gdk", "psn", "ps4", "ps5", "ps", "gog",
                                                          "galaxy", "epic", "eos", "stadia"};
                    for (const char* st : kStores) {
                        if (l.rfind(st, 0) != 0) continue;
                        std::string rest = l.substr(std::string(st).size());
                        for (const char* mid : {"achievement", "trophy", "ach", "api", ""}) {
                            if (rest.rfind(mid, 0) == 0) {
                                const std::string end = rest.substr(std::string(mid).size());
                                if (end == "id" || end == "name" || end == "key") return true;
                            }
                        }
                    }
                    return false;
                };
                for (int pass = 0; pass < 2 && best_off < 0; ++pass)
                for (size_t tt : chain) {
                    const il2cpp::TypeDef td = md.type(tt);
                    for (u16 k = 0; k < td.field_count && td.field_start >= 0 && best_off < 0; ++k) {
                        const il2cpp::FieldDef f = md.field(static_cast<size_t>(td.field_start) + k);
                        std::string l = lower(f.name);
                        if (l.size() > 1 && (l[0] == '_' || l.rfind("m_", 0) == 0)) l = l.substr(l[0] == '_' ? 1 : 2);
                        const bool named = std::find_if(std::begin(kFieldNames), std::end(kFieldNames),
                                                        [&](const char* x) { return l == x; }) != std::end(kFieldNames);
                        if (pass == 0 ? !named : !platformId(l)) continue;
                        u8 kind = 0;
                        u16 attrs = 0;
                        if (!binaryType(img, rel_obj, md_reg, f.type, kind, attrs) || kind != 0x0E || (attrs & 0x10)) continue;
                        best_off = fieldOffset(img, rel_obj, md_reg, tt, k);
                    }
                    if (best_off >= 0) break;
                }
            }
            field_of[t] = best_off;
            return best_off;
        };
        for (size_t i = 0; i < md.methodCount(); ++i) {
            const il2cpp::MethodDef m = md.method(i);
            if (m.declaring_type < 0 || (m.flags & 0x400)) continue;
            const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
            std::string reason;
            const bool acquired = contains(lower(m.name), "acquire");   // OnAcquired(bool): a flag-change handler
            if (!analyzer::achievementWord(lower(owner.full() + "." + m.name)) ||
                (!unlocks(m, owner.full(), reason) && !acquired)) {
                continue;
            }
            s32 field = -1, require = -1;
            u32 reg = 0;
            std::string obj;
            const il2cpp::ParamDef p0 = m.param_count ? md.param(static_cast<size_t>(m.param_start)) : il2cpp::ParamDef();
            const auto p0t = m.param_count ? type_of.find(p0.type) : type_of.end();
            if (p0t != type_of.end() && analyzer::achievementWord(lower(md.type(p0t->second).name))) {
                field = idField(p0t->second);
                reg = (m.flags & 0x10) ? 0 : 1;
                obj = p0.name;
            } else if (!(m.flags & 0x10) && analyzer::achievementWord(lower(owner.name)) &&
                       (m.param_count == 0 || (m.param_count == 1 && p0.type == bool_type))) {
                field = idField(static_cast<size_t>(m.declaring_type));   // the object's own Unlock() / OnAcquired(bool)
                obj = "this";
                if (m.param_count == 1) require = 1;
            }
            if (field < 0) continue;
            Candidate c;
            c.t.method = owner.full() + "." + m.name + "(" + obj + ")";
            const u64 addr = codeOf(m, reason);
            if (!addr) {
                r.log.push_back("  left out " + c.t.method + ": " + reason);
                continue;
            }
            c.t.address = addr;
            c.t.arg_register = reg;
            c.t.id_field = field;
            c.t.require_true = require;
            c.t.first_instruction = img.rd32(addr);
            c.rank = rankOf(m.name, owner.full());
            // The console's own layer (SUPERHOT's SystemAchievement / SwitchAchievement): every unlock reaches it.
            const std::string on = lower(owner.name);
            if (!contains(lower(owner.full()), "platform") &&
                (contains(on, "system") || contains(on, "switch") || contains(on, "nintendo"))) {
                c.rank += 4;
            }
            r.log.push_back("  candidate " + c.t.method + " at " + hexOf(addr) + " (achievement object, id string at +" +
                            hexOf(static_cast<u64>(field)) + ")");
            by_object.push_back(c);
        }
        bool strong = false;
        for (const auto& b : best) {
            const std::string l = lower(b.t.method);
            strong |= contains(l, "unlock") || contains(l, "award") || contains(l, "grant");
        }
        if (!by_object.empty() && (best.empty() || !strong)) {
            if (!best.empty()) r.log.push_back("the enum's methods don't unlock by name: the achievement objects' ids instead");
            best = by_object;
            best_members.clear();
            best_enum.clear();
            takeNames({});
            if (ids.empty()) {
                r.why = "the game unlocks achievement objects by their id, but no ids are known: add its PC list (tools/fetch_steam.py)";
                return r;
            }
            r.log.push_back("string ids: " + std::to_string(ids.size()) + " known names (PC list, ids found in the game, names its code passes)");
        }
    }

    // 2. Otherwise methods taking the achievement's name (System.String): UnlockAchievement("ACH_X"), as PC ports do.
    if (best.empty()) {
        s32 string_type = -1;
        std::map<s32, size_t> type_of;
        for (size_t t = 0; t < md.typeCount(); ++t) {
            const il2cpp::TypeDef td = md.type(t);
            type_of.emplace(td.byval_type, t);
            if (td.name == "String" && td.ns == "System") string_type = td.byval_type;
        }
        // A parameter in one x register for sure: a class (not a struct, enum, float or generic instance).
        auto oneRegister = [&](s32 type) {
            const auto it = type_of.find(type);
            if (it == type_of.end()) return false;
            const il2cpp::TypeDef td = md.type(it->second);
            const auto up = type_of.find(td.parent_type);
            if (up == type_of.end()) return td.ns == "System" && td.name == "Object";
            const il2cpp::TypeDef p = md.type(up->second);
            return !(p.ns == "System" && (p.name == "ValueType" || p.name == "Enum"));
        };
        for (size_t i = 0; i < md.methodCount() && string_type >= 0; ++i) {
            const il2cpp::MethodDef m = md.method(i);
            // The id: the string parameter named like one (SetAchievement(saveData, achievement)), else the first.
            // Only while every earlier parameter takes one x register (a class): then the string is in x(j+1).
            int k = -1;
            for (u16 j = 0; j < m.param_count && j < 7; ++j) {
                const il2cpp::ParamDef pj = md.param(static_cast<size_t>(m.param_start) + j);
                if (pj.type == string_type &&
                    (k < 0 || (idLikeParam(pj.name) && !idLikeParam(md.param(static_cast<size_t>(m.param_start + k)).name)))) {
                    k = j;
                }
                if (pj.type != string_type && !oneRegister(pj.type)) break;
            }
            if (k < 0) continue;
            const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
            const std::string where = lower(owner.full() + "." + m.name);
            if (!analyzer::achievementWord(where)) continue;
            Candidate c;
            c.t.method = owner.full() + "." + m.name + "(" + md.param(static_cast<size_t>(m.param_start + k)).name + ")";
            std::string reason;
            if (!unlocks(m, owner.full(), reason)) continue;   // too many to log
            if (m.flags & 0x400) {
                r.log.push_back("  left out " + c.t.method + ": abstract");
                continue;
            }
            const u64 addr = codeOf(m, reason);
            if (!addr) {
                r.log.push_back("  left out " + c.t.method + ": " + reason);
                continue;
            }
            if (deadStub(m, addr)) {
                r.log.push_back("  left out " + c.t.method + ": empty and never called (the calls to it were compiled away)");
                continue;
            }
            c.t.address = addr;
            c.t.arg_register = argOf(m, addr, static_cast<u32>(k));
            c.t.first_instruction = img.rd32(addr);
            c.rank = rankOf(m.name, owner.full());
            r.log.push_back("  candidate " + c.t.method + " at " + hexOf(addr) + " (string id" +
                            (k ? ", x" + std::to_string(c.t.arg_register) : std::string()) + ")");
            best.push_back(c);
        }
        // 3. Otherwise methods taking a plain number (System.Int32): Unlock(int trophyId), OnTrophyUnlock(int id).
        //    The achievements are numbers 0..N: N from the PC list when there is one, else 64.
        if (best.empty()) {
            s32 int_type = -1;
            for (size_t t = 0; t < md.typeCount() && int_type < 0; ++t) {
                const il2cpp::TypeDef td = md.type(t);
                if (td.name == "Int32" && td.ns == "System") int_type = td.byval_type;
            }
            std::string param_name;
            for (size_t i = 0; i < md.methodCount() && int_type >= 0; ++i) {
                const il2cpp::MethodDef m = md.method(i);
                if (m.param_count < 1 || m.param_count > 2) continue;
                const il2cpp::ParamDef p = md.param(static_cast<size_t>(m.param_start));
                if (p.type != int_type || !idLikeParam(p.name)) continue;
                const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
                if (!analyzer::achievementWord(lower(owner.full() + "." + m.name))) continue;
                Candidate c;
                c.t.method = owner.full() + "." + m.name + "(" + p.name + ")";
                std::string reason;
                if (!unlocks(m, owner.full(), reason)) continue;
                if (m.flags & 0x400) {
                    r.log.push_back("  left out " + c.t.method + ": abstract");
                    continue;
                }
                const u64 addr = codeOf(m, reason);
                if (!addr) {
                    r.log.push_back("  left out " + c.t.method + ": " + reason);
                    continue;
                }
                if (deadStub(m, addr)) {
                    r.log.push_back("  left out " + c.t.method + ": empty and never called (the calls to it were compiled away)");
                    continue;
                }
                c.t.address = addr;
                c.t.arg_register = argOf(m, addr, 0);
                c.t.first_instruction = img.rd32(addr);
                c.rank = rankOf(m.name, owner.full());
                r.log.push_back("  candidate " + c.t.method + " at " + hexOf(addr) + " (number id in w" +
                                std::to_string(c.t.arg_register) + ")");
                if (param_name.empty()) param_name = p.name;
                best.push_back(c);
            }
            // None left: a called method of a trophy / achievement class that takes one number and sets that element of
            // a flag array to 1, whatever its name (Phoenix Wright Trilogy: TrophyCtrl.set_tropthy(int), reached by
            // every trophy, after TrophyManager.UnlockTrophy was emptied).
            if (best.empty()) {
                ensureCallers();
                for (size_t i = 0; i < md.methodCount() && int_type >= 0; ++i) {
                    const il2cpp::MethodDef m = md.method(i);
                    if (m.param_count != 1 || m.declaring_type < 0 || m.name.find('<') != std::string::npos) continue;
                    const il2cpp::ParamDef p = md.param(static_cast<size_t>(m.param_start));
                    if (p.type != int_type) continue;
                    const il2cpp::TypeDef owner = md.type(static_cast<size_t>(m.declaring_type));
                    if (!analyzer::achievementWord(lower(owner.full()))) continue;
                    const std::string l = lower(m.name);
                    if (l.rfind("get", 0) == 0 || l.rfind("is", 0) == 0 || l.rfind("has", 0) == 0 || contains(l, "reset") ||
                        contains(l, "clear") || contains(l, "debug") || contains(l, "copy")) {
                        continue;
                    }
                    std::string reason;
                    const u64 addr = codeOf(m, reason);
                    if (!addr || callers.find(addr) == callers.end()) continue;
                    const u32 reg = argOf(m, addr, 0);
                    if (!setsFlagByParam(img, addr, reg)) continue;
                    Candidate c;
                    c.t.method = owner.full() + "." + m.name + "(" + p.name + ")";
                    c.t.address = addr;
                    c.t.arg_register = reg;
                    c.t.first_instruction = img.rd32(addr);
                    c.rank = rankOf(m.name, owner.full());
                    r.log.push_back("  candidate " + c.t.method + " at " + hexOf(addr) + " (number id in w" + std::to_string(reg) +
                                    ": sets that element of a flag array to 1, called " +
                                    std::to_string(callers[addr].size()) + " time(s))");
                    if (param_name.empty()) param_name = p.name;
                    best.push_back(c);
                }
            }
            if (best.empty()) {
                r.why = "no method with code on Switch takes an achievement enum, name or number and unlocks (see the log)";
                return r;
            }
            // Slots: the PC list's count (only its ids: the ids found in the game's files are other names), or its top
            // number + 1 when its ids are numbered (Steam's SUMMARY_ACHIEVEMENTS_01..30: ids up to 30, 31 slots).
            size_t n = 0;
            long long top = -1;
            bool numbered = true;
            std::string prefix;
            for (size_t k = 0; k < string_ids.size() && k < list_ids; ++k) {
                const std::string& id = string_ids[k];
                if (id.empty()) continue;
                ++n;
                size_t d = id.size();
                while (d > 0 && std::isdigit(static_cast<unsigned char>(id[d - 1]))) --d;
                if (d == id.size() || id.size() - d > 6 || (n > 1 && id.compare(0, d, prefix) != 0) || (n > 1 && d != prefix.size())) {
                    numbered = false;
                } else {
                    if (n == 1) prefix = id.substr(0, d);
                    top = std::max(top, std::atoll(id.c_str() + d));
                }
            }
            if (numbered && n >= 2 && top >= static_cast<long long>(n) && top < 1000) n = static_cast<size_t>(top) + 1;
            if (n < 2 || n > 1000) n = 64;
            best_enum = "System.Int32 " + param_name;
            for (size_t k = 0; k < n; ++k) best_members.push_back(il2cpp::EnumMember{"ACHIEVEMENT_" + std::to_string(k), static_cast<s64>(k)});
            r.log.push_back("number ids: " + std::to_string(n) + " (" +
                            (n == 64 && std::min(string_ids.size(), list_ids) < 2 ? "no PC list: 0 to 63"
                             : numbered && top + 1 == static_cast<long long>(n) ? "the PC list's top number + 1"
                                                                                 : "the PC list's count") + ")");
        } else {
            std::vector<std::pair<u64, u32>> targets;
            for (const auto& c : best) targets.emplace_back(c.t.address, c.t.arg_register);
            takeNames(targets);
            if (ids.empty()) {
                r.why = "the game unlocks by name, but no names are known: add its PC list (tools/fetch_steam.py)";
                return r;
            }
            r.log.push_back("string ids: " + std::to_string(ids.size()) + " known names (PC list, ids found in the game, names its code passes)");
        }
    }
    }   // il2cpp
    std::stable_sort(best.begin(), best.end(), [](const Candidate& a, const Candidate& b) { return a.rank > b.rank; });
    if (best.size() > kMaxIl2cppHooks) best.resize(kMaxIl2cppHooks);
    const bool by_name = !ids.empty();

    // Memory: counter (u32) [+ last hash (u32)] + one bit per achievement.
    u32 nbits;
    if (by_name) {
        const RamPlan ram = planRam(img.end, ram_end, true, ids.size());
        r.counter = ram.counter;
        r.bits = ram.bits;
        if (!ram.note.empty()) r.log.push_back(ram.note);
        const u64 room = ram.room_bits;
        if (ids.size() > room && room > 0) {
            r.log.push_back("only " + std::to_string(room) + " of " + std::to_string(ids.size()) +
                            " names fit in the free memory after .bss (the PC list's first)");
            ids.resize(static_cast<size_t>(room));
        }
        nbits = static_cast<u32>(std::min<size_t>(ids.size(), kMaxValue));
    } else {
        s64 max_value = 0;
        for (const auto& m : best_members) max_value = std::max(max_value, m.value);
        nbits = static_cast<u32>(max_value) + 1;
        const RamPlan ram = planRam(img.end, ram_end, false, nbits);
        r.counter = ram.counter;
        r.bits = ram.bits;
        if (!ram.note.empty()) r.log.push_back(ram.note);
    }
    if (!ramCheck(r, ram_end, nbits, by_name)) {
        r.why = "no free memory after .bss for the bit array (" + std::to_string(ram_end - r.bits) + " bytes, " +
                std::to_string((nbits + 7) / 8) + " needed)";
        return r;
    }
    // Code: per hook its cave; by name, the hash table makes each cave longer, so as many ids as fit.
    std::vector<u32> table;
    if (by_name) {
        const u64 room = cave_end > cave_start ? cave_end - cave_start : 0;
        // Short plain words found in the game ("run", "steam", "epic") last: real ids have capitals, digits or "_".
        std::stable_partition(ids.begin(), ids.end(), [](const std::string& id) {
            return id.size() > 8 || std::any_of(id.begin(), id.end(), [](char ch) { return !(ch >= 'a' && ch <= 'z'); });
        });
        // The code of one hook without its table, measured (its moved instruction at worst 4 words), 16-aligned.
        u64 per_hook_code = 112 * 4;
        if (!name_blocks) {
            per_hook_code = 0;
            for (const auto& b : best) {
                const u64 n = stringCaveCode(cave_start, r.counter, r.bits, b.t.arg_register, {}, 0xD503201Fu, cave_start + 4,
                                             b.t.id_field, b.t.require_true).size();
                per_hook_code = std::max<u64>(per_hook_code, (n + 4) * 4 + 16);
            }
        }
        size_t fit = 0;
        if (room > best.size() * per_hook_code) fit = static_cast<size_t>((room / best.size() - per_hook_code) / 4);
        u64 lo = 0, hi = 0, dead = 0;
        if (fit < ids.size() && !metadata.empty() &&
            spareRoom(img, metadata, best.size() * per_hook_code + ids.size() * 8, lo, hi, dead, r.log) && hi - lo > room) {
            cave_start = lo;   // Nine Sols: no room after .text, but debug code nothing calls
            cave_end = hi;
            spare_entry = dead;
            const u64 more = hi - lo;
            fit = more > best.size() * per_hook_code ? static_cast<size_t>((more / best.size() - per_hook_code) / 4) : 0;
        }
        if (fit < ids.size()) {
            while (best.size() > 1 && fit < ids.size()) {   // fewer hooks, more ids
                best.pop_back();
                fit = room > best.size() * per_hook_code ? static_cast<size_t>((room / best.size() - per_hook_code) / 4) : 0;
            }
            if (fit < ids.size()) {
                r.log.push_back("only " + std::to_string(fit) + " of " + std::to_string(ids.size()) + " names fit after .text");
                ids.resize(fit);
            }
        }
        if (ids.size() < 1) {
            r.why = "no free space after .text for the hook code";
            return r;
        }
        nbits = static_cast<u32>(ids.size());
        for (const auto& s : ids) table.push_back(name_blocks ? ueNameHash(s) : stringHash(s));
    } else if (cave_start + best.size() * kCaveStride > cave_end) {
        r.why = "no free space after .text for the hook code";
        return r;
    }

    // IPS32: per hook, the branch at the method's entry and its cave. First with the direct report (its routine at
    // the start of the room, longer caves); when that doesn't fit what the plain caves fit, without it.
    const std::vector<Target> chosen = [&] { std::vector<Target> v; for (const auto& b : best) v.push_back(b.t); return v; }();
    const size_t log_before = r.log.size();
    bool placed = false;
    for (int pass = 0; pass < 2 && !placed; ++pass) {
        const bool with_report = pass == 0 && directReport() && r.build_id.size() >= 16;
        if (pass == 0 && !with_report) continue;
        r.log.resize(log_before);
        r.hooks.clear();
        r.resync.clear();
        r.resync_state = 0;
        r.reenabled.clear();
        const u64 report = with_report ? cave_start : 0;
        // The report's status words after the bits, when they fit in the free memory after .bss.
        const u64 status = (r.bits + (nbits + 7) / 8 + 15) & ~15ull;
        r.report_status = report && status + 16 <= ram_end ? status : 0;
        const char magic[] = "IPS32";
        r.ips.assign(magic, magic + 5);
        if (spare_entry) {
            std::vector<u8> ret;
            put32(ret, 0xD65F03C0u);
            ipsRecord(r.ips, spare_entry, ret);
        }
        u64 next = cave_start;
        if (report) {
            std::vector<u8> bytes;
            for (u32 w : reportCode(report, r.build_id, r.report_status)) put32(bytes, w);
            ipsRecord(r.ips, report, bytes);
            next += kReportSize;
        }
        bool fits = true;
        for (size_t i = 0; i < chosen.size(); ++i) {
            Target t = chosen[i];
            t.cave = next;
            const std::vector<u32> code =
                name_blocks ? ueNameCaveCode(t.cave, r.counter, r.bits, name_blocks, t.arg_register, true, table, t.first_instruction,
                                             t.address + 4, report)
                : by_name ? stringCaveCode(t.cave, r.counter, r.bits, t.arg_register, table, t.first_instruction, t.address + 4, t.id_field,
                                           t.require_true, report)
                        : t.mid ? midCaveCode(t.cave, r.counter, r.bits, t.arg_register, nbits, t.first_instruction, t.address + 4, report)
                        : caveCode(t.cave, r.counter, r.bits, t.arg_register, nbits, t.first_instruction, t.address + 4, report);
            next = (t.cave + code.size() * 4 + 15) & ~15ull;
            if (next > cave_end) {
                fits = false;
                break;
            }
            std::vector<u8> bytes;
            for (u32 w : code) put32(bytes, w);
            for (size_t o = 0; o < bytes.size(); o += 0xFFF0) {   // IPS records hold at most 64 KB
                ipsRecord(r.ips, t.cave + o, std::vector<u8>(bytes.begin() + static_cast<long>(o),
                                                             bytes.begin() + static_cast<long>(std::min(bytes.size(), o + 0xFFF0))));
            }
            std::vector<u8> branch;
            put32(branch, 0x14000000u | (static_cast<u32>((static_cast<s64>(t.cave) - static_cast<s64>(t.address)) / 4) & 0x3FFFFFFu));
            ipsRecord(r.ips, t.address, branch);
            r.hooks.push_back(t);
        }
        if (!fits) {
            if (report) continue;
            r.why = "no free space after .text for the hook code";
            return r;
        }
        if (!metadata.empty() && md.methodCount()) {
            addReenable(img, md, r);
            addResync(img, md, r, next, cave_end, ram_end, nbits);
            if (report && r.resync.empty() &&
                std::any_of(r.log.begin() + static_cast<long>(log_before), r.log.end(),
                            [](const std::string& l) {
                                return l.rfind("resync: left out", 0) == 0 && l.find(": no room after .text") != std::string::npos;
                            }))
                continue;   // the report took the resync's room: the resync matters more
        }
        if (report) r.log.push_back("direct report: routine at " + hexOf(report) + " (TrophyNX's tnx:hook port; the bits stay)");
        placed = true;
    }
    const char eof[] = "EEOF";
    r.ips.insert(r.ips.end(), eof, eof + 4);

    if (by_name) {
        r.by_name = true;
        r.enum_name = name_blocks ? "names (Unreal FName)" : "names (System.String)";
        for (size_t i = 0; i < ids.size(); ++i) {
            r.achievements.push_back(Achievement{ids[i], static_cast<s64>(i), std::string(), std::string(), false});
        }
    } else {
        r.enum_name = best_enum;
        for (const auto& m : best_members) r.achievements.push_back(Achievement{m.name, m.value, std::string(), std::string(), false});
    }
    r.log.push_back("hooked " + std::to_string(r.hooks.size()) + " method(s); counter at main+" + hexOf(r.counter) +
                    (by_name ? ", last name's hash at main+" + hexOf(r.counter + 4) : std::string()) +
                    ", bits at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

} // namespace hook
