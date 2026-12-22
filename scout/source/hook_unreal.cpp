// Unreal Engine: its reflection data in main, achievement enums, unlock sites.
#include "hook_internal.h"

namespace hook {

// ---- Unreal Engine: its reflection data, in main itself --------------------------------------------------------
// UHT writes, for every UENUM, an array of FEnumeratorParam {const char* NameUTF8 ("EAchievement::X"); int64 Value}
// and, for every class, FNameNativePtrPair {const char* NameUTF8; FNativeFuncPtr Pointer} mapping each UFUNCTION's
// name to its exec thunk (execFoo(UObject* Context, FFrame& Stack, void* Result)). The thunk reads the parameters
// from the script frame and calls the C++ function: for an enum parameter, a byte load into w1 (w0 when static)
// right before the call.

void unrealReflection(const Image& img, std::vector<UeEnum>& enums, std::vector<UeFunction>& functions) {
    std::vector<u64> slots;
    slots.reserve(img.relative.size());
    for (const auto& r : img.relative) slots.push_back(r.first);
    std::sort(slots.begin(), slots.end());
    auto relocated = [&](u64 at) { return std::binary_search(slots.begin(), slots.end(), at); };
    const u64 ro_end = img.ro_off + img.ro_size, text_end = img.text_off + img.text_size;
    for (const auto& r : img.relative) {
        if ((r.first & 7) || r.second < img.ro_off || r.second >= ro_end) continue;
        const std::string s = cstrAt(img, r.second, 160);
        if (s.size() < 3) continue;
        const size_t sep = s.find("::");
        bool ident = true;
        for (size_t i = 0; i < s.size() && ident; ++i) ident = identChar(s[i]) || (sep != std::string::npos && (i == sep || i == sep + 1));
        if (!ident) continue;
        if (sep != std::string::npos) {
            if (sep == 0 || sep + 2 >= s.size() || s.find("::", sep + 2) != std::string::npos || relocated(r.first + 8)) continue;
            const s64 v = static_cast<s64>(img.rd64(r.first + 8));
            if (v < -1 || v > (1 << 20)) continue;
            const std::string type = s.substr(0, sep), member = s.substr(sep + 2);
            auto it = std::find_if(enums.begin(), enums.end(), [&](const UeEnum& e) { return e.name == type; });
            if (it == enums.end()) {
                enums.push_back(UeEnum{type, {}});
                it = enums.end() - 1;
            }
            if (std::none_of(it->members.begin(), it->members.end(), [&](const il2cpp::EnumMember& m) { return m.name == member; })) {
                it->members.push_back(il2cpp::EnumMember{member, v});
            }
        } else if (relocated(r.first + 8)) {
            const u64 code = img.rd64(r.first + 8);
            if (code < img.text_off || code >= text_end) continue;
            const std::string l = lower(s);
            if (!analyzer::achievementWord(l) || !readsX1(img, code)) continue;
            if (std::none_of(functions.begin(), functions.end(), [&](const UeFunction& f) { return f.thunk == code; })) {
                functions.push_back(UeFunction{s, code});
            }
        }
    }
    // UENUMs of the plain C++ form (UEnum::ECppForm::Regular) name their members without "Type::" (GTA Trilogy's
    // Achievements: "FIRST_DAY_ON_THE_JOB", 91): they are read from UHT's FEnumParams {OuterFunc (code),
    // DisplayNameFunc (code or null), NameUTF8, CppTypeUTF8, EnumeratorParams, int32 NumEnumerators, ...}.
    std::vector<std::pair<u64, u64>> rel(img.relative.begin(), img.relative.end());
    std::sort(rel.begin(), rel.end());
    auto target = [&](u64 slot) -> u64 {
        auto it = std::lower_bound(rel.begin(), rel.end(), std::pair<u64, u64>(slot, 0));
        return it != rel.end() && it->first == slot ? it->second : 0;
    };
    auto plainIdent = [&](u64 at) {
        if (at < img.ro_off || at >= ro_end) return std::string();
        const std::string s = cstrAt(img, at, 160);
        if (s.empty() || (s[0] >= '0' && s[0] <= '9')) return std::string();
        for (char c : s) {
            if (!identChar(c)) return std::string();
        }
        return s;
    };
    for (const auto& r : rel) {
        if ((r.first & 7) || r.second < img.text_off || r.second >= text_end) continue;   // OuterFunc
        const u64 s = r.first;
        const u64 display = target(s + 8);
        if (display ? (display < img.text_off || display >= text_end) : img.rd64(s + 8) != 0) continue;
        const std::string name = plainIdent(target(s + 16));
        if (name.empty() || plainIdent(target(s + 24)).empty()) continue;
        const u64 arr = target(s + 32);
        const u32 n = img.rd32(s + 40);
        if (!arr || n < 2 || n > 4096 || relocated(s + 40)) continue;
        if (std::any_of(enums.begin(), enums.end(), [&](const UeEnum& e) { return e.name == name; })) continue;
        UeEnum e{name, {}};
        for (u32 i = 0; i < n; ++i) {
            const std::string member = plainIdent(target(arr + 16ull * i));
            const s64 v = static_cast<s64>(img.rd64(arr + 16ull * i + 8));
            if (member.empty() || relocated(arr + 16ull * i + 8) || v < -1 || v > (1 << 20)) {
                e.members.clear();
                break;
            }
            e.members.push_back(il2cpp::EnumMember{member, v});
        }
        if (e.members.size() == n) enums.push_back(e);
    }
}

// Addresses a function's first instructions build with adrp + add / ldr.
static std::vector<u64> codeRefs(const Image& img, u64 f, int n) {
    std::vector<u64> out;
    for (int k = 0; k < n; ++k) {
        const u64 a = f + 4ull * k;
        const u32 w = img.rd32(a);
        if ((w & 0x9F000000u) != 0x90000000u) continue;
        s64 imm = static_cast<s64>((((w >> 5) & 0x7FFFF) << 2) | ((w >> 29) & 3));
        if (imm & (1 << 20)) imm -= (1 << 21);
        const u64 page = (a & ~0xFFFull) + static_cast<u64>(imm << 12);
        const u32 rd = w & 31;
        for (int j = 1; j < 4; ++j) {
            const u32 x = img.rd32(a + 4ull * j);
            if ((x & 0xFFC00000u) == 0x91000000u && ((x >> 5) & 31) == rd) {
                out.push_back(page + ((x >> 10) & 0xFFF));
                break;
            }
            if ((x & 0xFFC00000u) == 0xF9400000u && ((x >> 5) & 31) == rd) {
                out.push_back(page + ((x >> 10) & 0xFFF) * 8);
                break;
            }
        }
    }
    return out;
}

// UHT's FFunctionParams for a UFUNCTION (found by its name string) has a
// PropertyArray of FPropertyParams {NameUTF8, ..., Z_Construct_UEnum_X for an enum}; that function builds the
// UEnum from FEnumParams, whose name is the enum's. Returns the parameter that has enum_name's type, or "".
std::string ueEnumParam(const Image& img, const Relocs& rel, const std::string& name, const std::string& enum_name) {
    const u64 text_end = img.text_off + img.text_size, ro_end = img.ro_off + img.ro_size;
    // Every copy of the name (the native pair and UHT's params may use different ones).
    std::vector<u64> copies;
    const std::string key = std::string(1, '\0') + name + std::string(1, '\0');
    const u8* begin = img.mem.data() + img.ro_off;
    const u8* end = begin + img.ro_size;
    for (const u8* p = begin; (p = std::search(p, end, key.begin(), key.end())) != end; ++p) {
        copies.push_back(static_cast<u64>(p - img.mem.data()) + 1);
    }
    for (const auto& r : rel.v) {
        if (std::find(copies.begin(), copies.end(), r.second) == copies.end()) continue;
        const u64 slot = r.first;
        const u64 next = rel.at(slot + 8);
        if (next && next >= img.text_off && next < text_end) continue;   // the native pair itself (.text starts at 0)
        for (int k = 1; k < 6; ++k) {
            const u64 arr = rel.at(slot + 8ull * k);   // UHT's tables live in .data.rel.ro (the end of .rodata)
            if (arr < img.ro_off || arr >= img.mapped || !rel.at(arr)) continue;
            for (int j = 0; j < 16; ++j) {
                const u64 prop = rel.at(arr + 8ull * j);
                if (!prop) break;
                const u64 pname = rel.at(prop);
                if (pname < img.ro_off || pname >= ro_end) break;
                for (int m = 1; m < 8; ++m) {
                    const u64 f = rel.at(prop + 8ull * m);
                    if (!f) continue;
                    if (f < img.text_off || f >= text_end) break;
                    for (u64 a : codeRefs(img, f, 48)) {
                        for (int e = 0; e < 12; ++e) {
                            const u64 str = rel.at(a + 8ull * e);
                            if (str >= img.ro_off && str < ro_end && cstrAt(img, str, 160) == enum_name) {
                                return cstrAt(img, pname, 160);
                            }
                        }
                    }
                    break;
                }
            }
            break;
        }
    }
    return std::string();
}

// The enums of achievement ids among Unreal's UENUMs: byte values, sentinels and markers dropped, condition
// kinds (most members named ..._COUNT) and states left out.
std::vector<UeEnum> ueAchievementEnums(const std::vector<UeEnum>& enums, std::vector<std::string>& log) {
    std::vector<UeEnum> out;
    for (const UeEnum& e : enums) {
        if (!analyzer::isAchievementEnumName(e.name)) continue;
        const std::string l = lower(e.name);
        std::vector<il2cpp::EnumMember> members;
        bool bytes = true;
        size_t counts = 0;
        s64 lo = INT64_MAX, hi = INT64_MIN;
        for (const auto& m : e.members) {
            lo = std::min(lo, m.value);
            hi = std::max(hi, m.value);
        }
        // A sentinel word alone (None, MAX) is a marker anywhere; as a prefix or suffix only at either end of the
        // values (NUM_ACHIEVEMENTS last), since achievements are named that way too (FIRST_DAY_ON_THE_JOB,
        // ALL_DRESSED_UP_FOR_SAN_FIERRO).
        auto marker = [&](const il2cpp::EnumMember& m) {
            if (!analyzer::isSentinelMember(m.name)) return false;
            const std::string ml = lower(m.name);
            const bool word = ml.find('_') == std::string::npos || ml.compare(0, 3, "max") == 0;
            return word || m.value == lo || m.value == hi;
        };
        for (const auto& m : e.members) {
            if (m.value > 255) bytes = false;
            const std::string ml = lower(m.name);
            if (contains(ml, "count") || contains(ml, "value") || contains(ml, "num")) ++counts;
            if (!marker(m) && !contains(ml, "_max") && m.value >= 0) members.push_back(m);
        }
        // Members after COUNT / MAX (VERIFY, REMOVE = 255) are markers, not achievements.
        s64 end = INT64_MAX;
        for (const auto& m : e.members) {
            const std::string ml = lower(m.name);
            auto ends = [&](const char* x) {
                const size_t n = std::strlen(x);
                return ml.size() >= n && ml.compare(ml.size() - n, n, x) == 0 && (ml.size() == n || ml[ml.size() - n - 1] == '_');
            };
            if (ends("count") || ends("max") || ends("num")) end = std::min(end, m.value);
        }
        members.erase(std::remove_if(members.begin(), members.end(), [&](const il2cpp::EnumMember& m) { return m.value >= end; }),
                      members.end());
        if (!bytes || members.size() < 2) continue;
        // Achievement ids, not the kinds of condition they track (OCTOPATH II: MAIN_STORY_CLEAR_COUNT...).
        if (counts * 4 > e.members.size()) {
            log.push_back("enum " + e.name + ": left out (" + std::to_string(counts) + " of " +
                            std::to_string(e.members.size()) + " members are counts: condition kinds, not achievements)");
            continue;
        }
        if (contains(l, "status") || contains(l, "state")) {
            log.push_back("enum " + e.name + ": left out (a state, not achievements)");
            continue;
        }
        out.push_back(UeEnum{e.name, members});
    }
    return out;
}

s64 branchOffset(u32 w) {
    s64 off = w & 0x3FFFFFF;
    if (off & 0x2000000) off -= 0x4000000;
    return off * 4;
}

// The C++ function an exec thunk calls with a byte (an enum) in w0 / w1: 0 when there's none.
u64 thunkTarget(const Image& img, u64 thunk, u32& reg) {
    int load_at = -100;
    u32 load_reg = 32;
    u64 found = 0;
    for (int k = 0; k < 128; ++k) {
        const u64 a = thunk + 4ull * k;
        const u32 w = img.rd32(a);
        if ((w & 0xFFE00C00u) == 0x38400000u || (w & 0xFFC00000u) == 0x39400000u) {   // ldurb / ldrb wN
            load_at = k;
            load_reg = w & 31;
        }
        const bool call = (w & 0xFC000000u) == 0x94000000u || (w & 0xFC000000u) == 0x14000000u;
        if (call && k - load_at <= 4 && load_reg <= 1) {
            const u64 t = a + branchOffset(w);
            if (t < thunk || t >= thunk + 512) {
                found = t;
                reg = load_reg;
            }
        }
        if (w == 0xD65F03C0u) break;   // ret
    }
    return found;
}

// Unreal 4.23+ / 5 names (FName = {u32 index, u32 number}) live in the name pool: entry = Blocks[index >> 16] +
// (index & 0xFFFF) * 2, a u16 header (bit 0 wide, length = header >> 6), then the characters. Every inlined
// lookup is `lsr xA, xI, #13; and xA, xA, #..fff8; add xT, xBase, xA; ldr xB, [xT, #K]` with xBase = adrp + add:
// &Blocks[0] = base + K. The address most of them agree on; 0 if they don't.
u64 ueNameBlocks(const Image& img, std::vector<std::string>& log) {
    std::map<u64, u32> votes;
    u64 val[32] = {};
    int at[32];
    for (int& x : at) x = -1000;
    const u64 text_end = img.text_off + img.text_size;
    int k = 0;
    for (u64 a = img.text_off; a + 4 <= text_end; a += 4, ++k) {
        const u32 w = img.rd32(a);
        if ((w & 0x9F000000u) == 0x90000000u) {   // adrp
            const s64 imm = static_cast<s64>((((w >> 5) & 0x7FFFF) << 2) | ((w >> 29) & 3));
            val[w & 31] = (a & ~0xFFFull) + static_cast<u64>((imm & (1 << 20) ? imm - (1 << 21) : imm) << 12);
            at[w & 31] = k;
            continue;
        }
        if ((w & 0xFFC00000u) == 0x91000000u && k - at[(w >> 5) & 31] < 40) {   // add xD, xS, #imm
            const u32 src = (w >> 5) & 31, dst = w & 31;
            val[dst] = val[src] + ((w >> 10) & 0xFFF);
            at[dst] = at[src];
            continue;
        }
        if ((w & 0xFFFFFC00u) != 0xD34DFC00u) continue;   // lsr xA, xI, #13
        const u32 ra = w & 31;
        u32 step = 0;
        u32 rt = 32;
        u64 base_value = 0;
        for (int j = 1; j <= 8 && step < 3; ++j) {
            const u32 x = img.rd32(a + 4ull * j);
            if (step == 0 && (x & 0xFF800000u) == 0x92000000u && (x & 31) == ra && ((x >> 5) & 31) == ra) step = 1;
            else if (step == 1 && (x & 0xFFE0FC00u) == 0x8B000000u && ((x >> 16) & 31) == ra) {
                const u32 base = (x >> 5) & 31;
                if (k - at[base] > 40) break;
                rt = x & 31;
                base_value = val[base];
                step = 2;
            } else if (step == 2 && (x & 0xFFC00000u) == 0xF9400000u && ((x >> 5) & 31) == rt) {
                const u64 blocks = base_value + ((x >> 10) & 0xFFF) * 8;
                if (blocks >= img.ro_off + img.ro_size && blocks < img.end) ++votes[blocks];
                step = 3;
            }
        }
    }
    u64 best = 0;
    u32 n = 0, total = 0;
    for (const auto& v : votes) {
        total += v.second;
        if (v.second > n) {
            n = v.second;
            best = v.first;
        }
    }
    if (n < 3 || n * 2 < total) {
        log.push_back("names: the name pool wasn't found (" + std::to_string(n) + " of " + std::to_string(total) +
                      " lookups agree)");
        return 0;
    }
    log.push_back("names: the name pool's blocks at main+" + hexOf(best) + " (" + std::to_string(n) + " of " +
                  std::to_string(total) + " inlined lookups agree)");
    return best;
}

// The C++ function an exec thunk ends with: the last bl before its first ret, when x2 is loaded from the frame
// right before it (UAchievementWriteCallbackProxy::WriteAchievementProgress(ctx, pc, FName x2, float s0, int w3)).
u64 thunkFinalCall(const Image& img, u64 thunk) {
    u64 found = 0;
    int x2_at = -100;
    for (int k = 0; k < 400; ++k) {
        const u64 a = thunk + 4ull * k;
        const u32 w = img.rd32(a);
        if ((w & 0xFFC00000u) == 0xF9400000u && (w & 31) == 2) x2_at = k;                       // ldr x2, [..]
        if ((w & 0xFFC00000u) == 0xA9400000u && ((w & 31) == 2 || ((w >> 10) & 31) == 2)) x2_at = k;   // ldp
        if ((w & 0xFFE00C00u) == 0xF8400000u && (w & 31) == 2) x2_at = k;                       // ldur x2
        if ((w & 0xFC000000u) == 0x94000000u) {
            const u64 t = a + branchOffset(w);
            found = k - x2_at <= 8 ? t : 0;
        }
        if (w == 0xD65F03C0u) break;
    }
    return found;
}

// An Unreal name (xN = FName) read from the name pool, lowercased, with "_<number-1>" when it has a number,
// hashed like stringHash and looked up in the table. Only temporaries (x9-x17, s16, flags) are used. progress:
// skip calls whose s0 is below 100.0 (WriteAchievementProgress's percentage).
std::vector<u32> ueNameCaveCode(u64 cave, u64 counter, u64 bits, u64 blocks, u32 n, bool progress,
                                const std::vector<u32>& table, u32 displaced, u64 back, u64 report) {
    std::vector<u32> c;
    auto at = [&]() { return static_cast<s64>(c.size()); };
    auto imm19 = [](s64 words) { return (static_cast<u32>(words) & 0x7FFFF) << 5; };
    auto adrp = [&](u64 target, u32 rd) {
        const s64 page = static_cast<s64>((target & ~0xFFFull) - ((cave + c.size() * 4) & ~0xFFFull)) >> 12;
        c.push_back(0x90000000u | ((static_cast<u32>(page) & 3) << 29) | (((static_cast<u32>(page) >> 2) & 0x7FFFF) << 5) | rd);
        c.push_back(0x91000000u | (static_cast<u32>(target & 0xFFF) << 10) | (rd << 5) | rd);
    };
    const u32 bits_off = static_cast<u32>(bits - counter);
    std::vector<s64> to_done;   // branches to fix up: (index), all conditional on imm19
    adrp(counter, 9);
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000400u | (10 << 5) | 10);                                           // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    if (progress) {
        c.push_back(0x52A00000u | (0x42C8 << 5) | 14);                                   // mov  w14, #100.0f
        c.push_back(0x1E270000u | (14 << 5) | 16);                                       // fmov s16, w14
        c.push_back(0x1E202000u | (16 << 16));                                           // fcmp s0, s16
        to_done.push_back(at());
        c.push_back(0x5400000Bu);                                                        // b.lt done
    }
    adrp(blocks, 11);                                                                    // x11 = &Blocks[0]
    c.push_back(0x53107C00u | (n << 5) | 10);                                            // lsr  w10, wN, #16
    c.push_back(0x12003000u | (10 << 5) | 10);                                           // and  w10, w10, #0x1fff (8192 blocks)
    c.push_back(0xF8607800u | (10 << 16) | (11 << 5) | 11);                              // ldr  x11, [x11, x10, lsl #3]
    to_done.push_back(at());
    c.push_back(0xB4000000u | 11);                                                       // cbz  x11, done
    c.push_back(0x12003C00u | (n << 5) | 10);                                            // and  w10, wN, #0xffff
    c.push_back(0x8B000000u | (10 << 16) | (1 << 10) | (11 << 5) | 11);                  // add  x11, x11, x10, lsl #1
    c.push_back(0x78400400u | (2 << 12) | (11 << 5) | 10);                               // ldrh w10, [x11], #2
    c.push_back(0x12000000u | (10 << 5) | 15);                                           // and  w15, w10, #1
    c.push_back(0x53067C00u | (10 << 5) | 10);                                           // lsr  w10, w10, #6
    c.push_back(0x52800000u | (0x9DC5 << 5) | 12);                                      // mov  w12, #0x9dc5
    c.push_back(0x72A00000u | (0x811C << 5) | 12);                                      // movk w12, #0x811c, lsl #16
    c.push_back(0x52800000u | (0x0193 << 5) | 13);                                      // mov  w13, #0x193
    c.push_back(0x72A00000u | (0x0100 << 5) | 13);                                      // movk w13, #0x100, lsl #16
    auto mix = [&]() {
        c.push_back(0x4A000000u | (14 << 16) | (12 << 5) | 12);                          // eor  w12, w12, w14
        c.push_back(0x1B007C00u | (13 << 16) | (12 << 5) | 12);                          // mul  w12, w12, w13
    };
    const s64 loop = at();
    c.push_back(0);                                                                      // loop: cbz w10, number
    c.push_back(0x37000000u | (3 << 5) | 15);                                            // tbnz w15, #0, wide
    c.push_back(0x38400400u | (1 << 12) | (11 << 5) | 14);                               // ldrb w14, [x11], #1
    c.push_back(0x14000002u);                                                            // b    lower
    c.push_back(0x78400400u | (2 << 12) | (11 << 5) | 14);                               // wide: ldrh w14, [x11], #2
    c.push_back(0x51000000u | (0x41 << 10) | (14 << 5) | 16);                            // lower: sub w16, w14, #'A'
    c.push_back(0x71000000u | (25 << 10) | (16 << 5) | 31);                              // cmp  w16, #25
    c.push_back(0x54000000u | imm19(2) | 8);                                             // b.hi +2
    c.push_back(0x11000000u | (32 << 10) | (14 << 5) | 14);                              // add  w14, w14, #32
    mix();
    c.push_back(0x51000400u | (10 << 5) | 10);                                           // sub  w10, w10, #1
    c.push_back(0x14000000u | (static_cast<u32>(loop - at()) & 0x3FFFFFFu));             // b    loop
    const s64 number = at();
    c[static_cast<size_t>(loop)] = 0x34000000u | imm19(number - loop) | 10;
    c.push_back(0xD360FC00u | (n << 5) | 10);                                            // lsr  x10, xN, #32
    const s64 no_number = at();
    c.push_back(0);                                                                      // cbz  w10, hashed
    c.push_back(0x51000400u | (10 << 5) | 10);                                           // sub  w10, w10, #1
    c.push_back(0x52800000u | (0x5F << 5) | 14);                                         // mov  w14, #'_'
    mix();
    c.push_back(0x52800020u | 16);                                                       // mov  w16, #1
    c.push_back(0x52800140u | 17);                                                       // mov  w17, #10
    const s64 pow = at();
    c.push_back(0x1B007C00u | (17 << 16) | (16 << 5) | 14);                              // pow: mul w14, w16, w17
    c.push_back(0x6B00001Fu | (10 << 16) | (14 << 5));                                   // cmp  w14, w10
    c.push_back(0x54000000u | imm19(3) | 8);                                             // b.hi digits
    c.push_back(0x2A0003E0u | (14 << 16) | 16);                                          // mov  w16, w14
    c.push_back(0x14000000u | (static_cast<u32>(pow - at()) & 0x3FFFFFFu));              // b    pow
    const s64 digits = at();
    c.push_back(0x1AC00800u | (16 << 16) | (10 << 5) | 14);                              // digits: udiv w14, w10, w16
    c.push_back(0x1B008000u | (16 << 16) | (10 << 10) | (14 << 5) | 10);                 // msub w10, w14, w16, w10
    c.push_back(0x11000000u | (0x30 << 10) | (14 << 5) | 14);                            // add  w14, w14, #'0'
    mix();
    c.push_back(0x1AC00800u | (17 << 16) | (16 << 5) | 16);                              // udiv w16, w16, w17
    c.push_back(0x35000000u | imm19(digits - at()) | 16);                                // cbnz w16, digits
    const s64 hashed = at();
    c[static_cast<size_t>(no_number)] = 0x34000000u | imm19(hashed - no_number) | 10;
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
    c.push_back(0x39400000u | (bits_off << 10) | (9 << 5) | 14);                         // ldrb w14, [x9, #bits]
    c.push_back(0x12000800u | (10 << 5) | 15);                                           // and  w15, w10, #7
    c.push_back(0x52800000u | (1 << 5) | 13);                                            // mov  w13, #1
    c.push_back(0x1AC02000u | (15 << 16) | (13 << 5) | 13);                              // lsl  w13, w13, w15
    if (report) c.push_back(tstMask(14));                                                // tst  w14, w13
    c.push_back(0x2A000000u | (13 << 16) | (14 << 5) | 14);                              // orr  w14, w14, w13
    c.push_back(0x39000000u | (bits_off << 10) | (9 << 5) | 14);                         // strb w14, [x9, #bits]
    appendReport(c, cave, report, bits_off);
    const s64 done = at();
    for (s64 i : to_done) c[static_cast<size_t>(i)] |= imm19(done - i);
    appendMoved(c, cave, displaced, back - 4, back);                                     // the moved instruction, b back
    if (c.size() % 2) c.push_back(0xD503201Fu);                                          // nop: table 8-aligned
    const s64 off = (at() - adr) * 4;
    c[static_cast<size_t>(adr)] = 0x10000000u | ((static_cast<u32>(off) & 3) << 29) | (((static_cast<u32>(off) >> 2) & 0x7FFFF) << 5) | 11;
    for (u32 h : table) c.push_back(h);
    return c;
}

// The table hash of an id for ueNameCaveCode: lowercase ASCII, then stringHash.
u32 ueNameHash(std::string id) {
    for (char& ch : id) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
    }
    return stringHash(id);
}

std::vector<NamedEnum> unrealAchievementEnums(const std::string& main_nso, std::string& why) {
    std::vector<NamedEnum> out;
    Image img;
    if (!loadImage(main_nso, img, why)) return out;
    std::vector<UeEnum> enums;
    std::vector<UeFunction> functions;
    unrealReflection(img, enums, functions);
    std::vector<std::string> log;
    for (auto& e : ueAchievementEnums(enums, log)) out.push_back(NamedEnum{e.name, e.members});
    return out;
}

// Unreal C++ games whose achievement enum no UFUNCTION takes (GTA Trilogy: the game's code queues the value, a
// per-frame function unlocks it): the code that turns the value into its name looks the UEnum up by name
// (FindObject<UEnum>(ANY_PACKAGE, TEXT("Achievements"))) and checks the value against the enum's last one
// (cmp w19, #134; b.gt). The hook goes on the in-range path, inside that function, by number (register wV).
// Functions are taken as the code between two prologues (stp ..., [sp, #-N]!) around the name's use.
std::vector<Target> ueRangeSites(const Image& img, const std::string& enum_name, s64 max_value,
                                        std::vector<std::string>& log) {
    std::vector<Target> out;
    if (max_value < 1 || max_value >= static_cast<s64>(kMaxValue)) return out;
    const u64 text_end = img.text_off + img.text_size;
    // The name as a whole UTF-16 literal.
    std::vector<u8> key(2, 0);
    for (char ch : enum_name) {
        key.push_back(static_cast<u8>(ch));
        key.push_back(0);
    }
    key.push_back(0);
    key.push_back(0);
    std::set<u64> names;
    const u8* begin = img.mem.data() + img.ro_off;
    const u8* end = begin + img.ro_size;
    for (const u8* p = begin; (p = std::search(p, end, key.begin(), key.end())) != end; ++p) {
        const u64 at = static_cast<u64>(p - img.mem.data()) + 2;
        if (!(at & 1)) names.insert(at);
    }
    if (names.empty()) return out;
    // adrp + add to one of them.
    std::vector<u64> refs;
    for (u64 a = img.text_off; a + 4 <= text_end; a += 4) {
        const u32 w = img.rd32(a);
        if ((w & 0x9F000000u) != 0x90000000u) continue;
        s64 imm = static_cast<s64>((((w >> 5) & 0x7FFFF) << 2) | ((w >> 29) & 3));
        if (imm & (1 << 20)) imm -= (1 << 21);
        const u64 page = (a & ~0xFFFull) + static_cast<u64>(imm << 12);
        const u32 rd = w & 31;
        for (int j = 1; j < 8; ++j) {
            const u32 x = img.rd32(a + 4ull * j);
            if ((x & 0xFFC00000u) == 0x91000000u && ((x >> 5) & 31) == rd) {
                if (names.count(page + ((x >> 10) & 0xFFF))) refs.push_back(a);
                break;
            }
        }
    }
    auto prologue = [&](u64 a) {   // stp xA, xB, [sp, #-N]!
        const u32 w = img.rd32(a);
        return (w & 0xFFC003E0u) == 0xA98003E0u && ((w >> 21) & 1);
    };
    std::set<u64> seen;
    for (u64 ref : refs) {
        u64 lo = ref;
        while (lo > img.text_off && ref - lo < 0x8000 && !prologue(lo)) lo -= 4;
        u64 hi = ref + 4;
        while (hi < text_end && hi - ref < 0x8000 && !prologue(hi)) hi += 4;
        for (u64 a = lo; a + 8 <= hi; a += 4) {
            const u32 w = img.rd32(a), b = img.rd32(a + 4);
            if ((w & 0x7FC0001Fu) != 0x7100001Fu || (b & 0xFF000010u) != 0x54000000u) continue;   // cmp wV/xV, #imm; b.cond
            const s64 imm = (w >> 10) & 0xFFF;
            const u32 v = (w >> 5) & 31, cond = b & 0xF;
            u64 site = 0;
            // Out of range taken (b.gt / b.hi #max, b.ge / b.hs #max+1): the next instruction is in range.
            if (((cond == 0xC || cond == 0x8) && imm == max_value) || ((cond == 0xA || cond == 0x2) && imm == max_value + 1)) site = a + 8;
            // In range taken (b.le / b.ls #max, b.lt / b.lo #max+1): its target is.
            if (((cond == 0xD || cond == 0x9) && imm == max_value) || ((cond == 0xB || cond == 0x3) && imm == max_value + 1))
                site = condTarget(b, a + 4);
            if (!site || site >= text_end || !seen.insert(site).second) continue;
            const u32 first = img.rd32(site);
            const std::string what = "range check of " + enum_name + " in w" + std::to_string(v) + " at " + hexOf(a) +
                                     " (function at " + hexOf(lo) + ", uses its name at " + hexOf(ref) + ")";
            if (pcRelative(first)) {
                log.push_back("  left out the " + what + ": its in-range path starts with a PC-relative instruction");
                continue;
            }
            if ((v >= 9 && v <= 13) || v == 31) {
                log.push_back("  left out the " + what + ": the value is in x9-x13, the hook's own registers");
                continue;
            }
            Target t;
            t.method = enum_name + " in-range path (" + hexOf(lo) + "+" + hexOf(site - lo) + ")";
            t.address = site;
            t.arg_register = v;
            t.first_instruction = first;
            t.mid = true;
            log.push_back("  candidate " + what + ": hooked at " + hexOf(site) + ", inside the function");
            out.push_back(t);
        }
    }
    if (out.empty()) {
        log.push_back("  no code checks a value against " + enum_name + "'s last one (" + std::to_string(max_value) + ") where it looks " +
                      enum_name + " up by name (" + std::to_string(refs.size()) + " uses of the name)");
    }
    return out;
}

} // namespace hook
