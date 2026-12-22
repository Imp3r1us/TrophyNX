// Native code: exported symbols, stores' functions, script commands, id strings, Sony's trophy library.
#include "hook_internal.h"

namespace hook {

// Any engine: a C string (or UTF-16, wide) in x<a>; FNV-1a over its bytes (units), as bytesHash (stringHash) give.
std::vector<u32> cstrCaveCode(u64 cave, u64 counter, u64 bits, u32 a, bool wide, const std::vector<u32>& table,
                              u32 displaced, u64 back, u64 report, const NameArg& arg) {
    std::vector<u32> c;
    const s64 page = static_cast<s64>((counter & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
    const u32 immlo = static_cast<u32>(page) & 3, immhi = (static_cast<u32>(page) >> 2) & 0x7FFFF;
    const u32 bits_off = static_cast<u32>(bits - counter);   // 8
    auto at = [&]() { return static_cast<s64>(c.size()); };
    auto imm19 = [](s64 words) { return (static_cast<u32>(words) & 0x7FFFF) << 5; };
    std::vector<s64> to_done;
    c.push_back(0x90000000u | (immlo << 29) | (immhi << 5) | 9);                          // adrp x9, counter
    c.push_back(0x91000000u | (static_cast<u32>(counter & 0xFFF) << 10) | (9 << 5) | 9);  // add  x9, x9, :lo12:counter
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000400u | (10 << 5) | 10);                                           // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    if (arg.percent >= 0) {   // a progress call: only the full amount unlocks
        c.push_back(0x71000000u | (100u << 10) | (static_cast<u32>(arg.percent) << 5) | 31);   // cmp  wP, #100
        to_done.push_back(at());
        c.push_back(0x54000003u);                                                        // b.lo done
    }
    c.push_back(0xAA0003E0u | (a << 16) | 11);                                           // mov  x11, xA
    to_done.push_back(at());
    c.push_back(0xB4000000u | 11);                                                       // cbz  x11, done
    if (arg.list >= 0) {   // xA is a structure holding an array of names: its first one
        c.push_back(0xF9400000u | (static_cast<u32>(arg.list / 8) << 10) | (11 << 5) | 11);   // ldr  x11, [x11, #list]
        to_done.push_back(at());
        c.push_back(0xB4000000u | 11);                                                   // cbz  x11, done
        c.push_back(0xF9400000u | (11 << 5) | 11);                                       // ldr  x11, [x11]
        to_done.push_back(at());
        c.push_back(0xB4000000u | 11);                                                   // cbz  x11, done
    }
    c.push_back(0x52800000u | (0x9DC5 << 5) | 12);                                      // mov  w12, #0x9dc5
    c.push_back(0x72A00000u | (0x811C << 5) | 12);                                      // movk w12, #0x811c, lsl #16
    c.push_back(0x52800000u | (0x0193 << 5) | 13);                                      // mov  w13, #0x193
    c.push_back(0x72A00000u | (0x0100 << 5) | 13);                                      // movk w13, #0x100, lsl #16
    const s64 loop = at();
    c.push_back(wide ? 0x78400400u | (2 << 12) | (11 << 5) | 14                         // loop: ldrh w14, [x11], #2
                     : 0x38400400u | (1 << 12) | (11 << 5) | 14);                        //    or ldrb w14, [x11], #1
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
    const s64 off = (at() - adr) * 4;
    c[static_cast<size_t>(adr)] = 0x10000000u | ((static_cast<u32>(off) & 3) << 29) | (((static_cast<u32>(off) >> 2) & 0x7FFFF) << 5) | 11;
    for (u32 h : table) c.push_back(h);
    return c;
}

// The first parameter of an Itanium-mangled function: _ZN[K]<len><id>...E<param> or _Z<len><id><param>.
bool demangleFirst(const std::string& m, NativeName& out) {
    out = NativeName();
    if (m.compare(0, 2, "_Z") != 0) return false;
    size_t p = 2;
    std::vector<std::string> parts;
    auto ident = [&]() {
        size_t n = 0;
        while (p < m.size() && m[p] >= '0' && m[p] <= '9') n = n * 10 + static_cast<size_t>(m[p++] - '0');
        if (n == 0 || p + n > m.size()) return false;
        parts.push_back(m.substr(p, n));
        p += n;
        return true;
    };
    if (p < m.size() && m[p] == 'N') {
        out.nested = true;
        ++p;
        while (p < m.size() && (m[p] == 'K' || m[p] == 'V' || m[p] == 'r' || m[p] == 'R' || m[p] == 'O')) ++p;
        while (p < m.size() && m[p] != 'E') {
            if (!ident()) return false;   // templates, substitutions, constructors: not handled
        }
        if (p >= m.size()) return false;
        ++p;
    } else if (!ident()) {
        return false;
    }
    if (parts.empty()) return false;
    out.name = parts.back();
    for (size_t i = 0; i + 1 < parts.size(); ++i) out.scope += (i ? "::" : "") + parts[i];
    const std::string rest = m.substr(p);
    if (rest.empty() || rest[0] == 'v') out.kind = 0;
    else if (std::string("cahstijlmxy").find(rest[0]) != std::string::npos) out.kind = 'i';
    else if (rest[0] == 'N' || (rest[0] >= '1' && rest[0] <= '9')) out.kind = 'e';   // a named type by value: an enum
    else if (rest.compare(0, 3, "PKc") == 0 || rest.compare(0, 2, "Pc") == 0) out.kind = 's';
    else if (rest.compare(0, 4, "PKDs") == 0 || rest.compare(0, 3, "PDs") == 0) out.kind = 'w';
    return true;
}

struct Xrefs {
    std::vector<std::pair<u64, u64>> calls;   // (target, site) of every bl / b, sorted
    std::vector<u64> pointers;                // relocated pointers' targets, sorted
    explicit Xrefs(const Image& img) {
        for (u64 a = img.text_off; a + 4 <= img.text_off + img.text_size; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0x7C000000u) == 0x14000000u) calls.emplace_back(a + static_cast<u64>(branchOffset(w)), a);
        }
        std::sort(calls.begin(), calls.end());
        for (const auto& x : img.relative) pointers.push_back(x.second);
        std::sort(pointers.begin(), pointers.end());
    }
    std::vector<u64> sites(u64 f) const {
        std::vector<u64> out;
        for (auto it = std::lower_bound(calls.begin(), calls.end(), std::pair<u64, u64>(f, 0)); it != calls.end() && it->first == f; ++it)
            out.push_back(it->second);
        return out;
    }
    size_t pointed(u64 f) const {
        return static_cast<size_t>(std::upper_bound(pointers.begin(), pointers.end(), f) - std::lower_bound(pointers.begin(), pointers.end(), f));
    }
};

// Which of w0..w3 the callers set just before calling (mov wN, #imm, or adrp + add for a string): the parameter's
// register, and the largest constant passed.
static u32 voteRegister(const Image& img, const std::vector<u64>& sites, bool string, u32 fallback, s64& max_value) {
    size_t votes[4] = {};
    max_value = -1;
    for (u64 s : sites) {
        for (u64 a = s >= 24 ? s - 24 : 0; a < s; a += 4) {
            const u32 w = img.rd32(a);
            const u32 d = w & 31;
            if (d > 3) continue;
            if (!string && ((w & 0x7F800000u) == 0x52800000u)) {   // movz wN / xN, #imm
                ++votes[d];
                max_value = std::max<s64>(max_value, (w >> 5) & 0xFFFF);
            } else if (string && (w & 0xFF800000u) == 0x91000000u && (img.rd32(a - 4) & 0x9F00001Fu) == (0x90000000u | ((w >> 5) & 31))) {
                ++votes[d];   // adrp xK + add xN, xK, #lo12
            }
        }
    }
    u32 best = fallback;
    for (u32 k = 0; k < 4; ++k) {
        if (votes[k] > votes[best]) best = k;
    }
    return best;
}

static std::string idOf(const std::string& s) {   // a printable identifier, as achievement ids are
    if (s.size() < 3 || s.size() > 128) return std::string();
    for (char ch : s) {
        if (ch <= ' ' || ch > '~') return std::string();
    }
    return s;
}

// Any engine (C++ with its symbols, or ids passed as strings): see hook.h.
// MonoGame "BRUTE" C# ports keep a method table for reflection: {L"Name", ..., invoke stub}; the stub's first
// call is the method itself. Returns method address -> name (identifier names only).
std::map<u64, std::string> managedMethodNames(const Image& img) {
    std::map<u64, std::string> out;
    const u64 text_end = img.text_off + img.text_size;
    auto page = [](u64 at, u32 w) {
        s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
        if (imm & (1 << 20)) imm -= 1 << 21;
        return (at & ~0xFFFull) + static_cast<u64>(imm << 12);
    };
    for (u64 a = img.text_off; a + 8 <= text_end; a += 4) {
        const u32 w = img.rd32(a), x = img.rd32(a + 4);
        if ((w & 0x9F000000u) != 0x90000000u || (x & 0xFFC00000u) != 0x91000000u || ((x >> 5) & 31) != (w & 31)) continue;
        const u64 at = page(a, w) + ((x >> 10) & 0xFFF);
        if (at < img.ro_off || at + 2 > img.ro_off + img.ro_size || (at & 1) || img.mem[at + 1] != 0) continue;
        std::string t;
        for (u64 b = at; b + 1 < img.ro_off + img.ro_size && t.size() < 66 && img.mem[b] && img.mem[b + 1] == 0; b += 2) {
            t += static_cast<char>(img.mem[b]);
        }
        if (t.size() < 3 || t.size() > 64 || !((t[0] >= 'A' && t[0] <= 'Z') || (t[0] >= 'a' && t[0] <= 'z'))) continue;
        bool ident = true;
        for (char ch : t) ident = ident && identChar(ch);
        if (!ident) continue;
        for (u64 c = a + 8; c < a + 64 && c + 8 <= text_end; c += 4) {   // the stub's address, stored next
            const u32 y = img.rd32(c), z = img.rd32(c + 4);
            if ((y & 0x9F000000u) != 0x90000000u || (z & 0xFFC00000u) != 0x91000000u || ((z >> 5) & 31) != (y & 31)) continue;
            const u64 stub = page(c, y) + ((z >> 10) & 0xFFF);
            if (stub < img.text_off || stub >= text_end) break;
            for (u64 d = stub; d < stub + 32 && d + 4 <= text_end; d += 4) {
                const u32 v = img.rd32(d);
                if ((v & 0xFC000000u) == 0x94000000u) {
                    out.emplace(d + static_cast<u64>(branchOffset(v)), t);
                    break;
                }
                if (v == 0xD65F03C0u) break;
            }
            break;
        }
    }
    return out;
}

// A name that asks rather than does: IsAchievementUnlocked, HasTrophy, GetAchievement...
bool queryName(const std::string& name) {
    const std::string l = lower(name);
    for (const char* p : {"is", "has", "get", "can", "check", "show", "display", "draw", "render", "load", "save", "reset",
                          "clear", "lock", "should", "was", "did", "count", "find"}) {
        const size_t n = std::strlen(p);
        // a whole first word: isUnlocked, Is_Unlocked, IsAchievement (not "island", "showdown")
        if (name.size() > n && l.compare(0, n, p) == 0 && !(name[n] >= 'a' && name[n] <= 'z')) return true;
    }
    return contains(l, "isunlocked") || contains(l, "isachiev") || contains(l, "unlocked");
}

// Sony NP Trophy ports (PS3 / Vita / PS4 / PS5 code built for Switch, usually stripped): see sonyTrophy below.
static u64 sPage(u64 at, u32 w) {   // adrp's page
    s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
    if (imm & (1 << 20)) imm -= 1 << 21;
    return (at & ~0xFFFull) + static_cast<u64>(imm << 12);
}
static bool sBl(u32 w) { return (w & 0xFC000000u) == 0x94000000u; }
static bool sB(u32 w) { return (w & 0xFC000000u) == 0x14000000u; }
static bool sRet(u32 w) { return (w & 0xFFFFFC1Fu) == 0xD65F0000u; }
static bool sBr(u32 w) { return (w & 0xFE1F0000u) == 0xD61F0000u; }   // br / blr / ret
static bool sStack(u32 base) { return base == 31 || base == 29; }

// Whether an instruction writes general register `reg` (data processing and loads; stores and branches don't,
// bl writes x30). Approximate: SIMD loads count as writing their register number.
static bool sWrites(u32 w, u32 reg) {
    if ((w & 0x3B000000u) == 0x18000000u) return (w & 31) == reg;                     // ldr (literal)
    if ((w & 0x0A000000u) == 0x08000000u) {                                          // loads and stores
        if ((w & 0x3A000000u) == 0x28000000u) return ((w >> 22) & 1) && ((w & 31) == reg || ((w >> 10) & 31) == reg);
        return ((w >> 22) & 3) != 0 && (w & 31) == reg;                             // opc 00: a store
    }
    if ((w & 0x1C000000u) == 0x14000000u) return sBl(w) && reg == 30;                // branches, system
    return (w & 31) == reg;
}

static bool sTestsW0(u32 y) {   // cbz / cbnz / tbz / tbnz / cmp on w0 or x0
    return (y & 0x7E00001Fu) == 0x34000000u || (y & 0x7E00001Fu) == 0x36000000u || (y & 0x7F0003FFu) == 0x7100001Fu ||
           ((y & 0x7F2003FFu) == 0x6B00001Fu);
}

// "troph" starting a word: trophy.c, psn_trophy, netTrophy (camelCase), TROPHY_TASK; not atrophy, apostrophe,
// catastrophe (a lowercase letter before it).
static bool trophyWordAt(const std::string& s) {
    const std::string l = lower(s);
    for (size_t p = l.find("troph"); p != std::string::npos; p = l.find("troph", p + 1)) {
        if (p == 0) return true;
        const char c = s[p - 1];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return true;
        if (c >= 'a' && c <= 'z' && s[p] == 'T') return true;
    }
    return false;
}

// A source file path (__FILE__ in asserts, allocators, logs) with a component named for trophies.
static bool trophySourcePath(const std::string& s) {
    if (s.size() < 5 || s.size() > 260) return false;
    const size_t slash = s.find_last_of("/\\"), dot = s.rfind('.');
    if (slash == std::string::npos || dot == std::string::npos || dot < slash) return false;
    const std::string ext = lower(s.substr(dot + 1));
    if (ext != "c" && ext != "cc" && ext != "cpp" && ext != "cxx" && ext != "h" && ext != "hpp") return false;
    for (size_t from = 0; from <= dot;) {
        size_t to = s.find_first_of("/\\", from);
        if (to == std::string::npos || to > dot) to = dot;
        if (to > from && trophyWordAt(s.substr(from, to - from))) return true;
        from = to + 1;
    }
    return false;
}

// The Sony NP Trophy API a string names (sceNpTrophyUnlockTrophy, sceNpTrophy2Init...), whole word, else "".
static std::string sonyApi(const std::string& s) {
    const size_t p = lower(s).find("scenptrophy");
    if (p == std::string::npos || (p > 0 && identChar(s[p - 1]))) return std::string();
    size_t e = p;
    while (e < s.size() && identChar(s[e])) ++e;
    return s.substr(p, e - p);
}

// 'u' unlocks (sceNpTrophyUnlockTrophy, sceNpTrophy2UnlockTrophy), 'q' asks (Get / Is / Has / Check / Query...),
// 's' sets up or tears down (Init, Create/Register/Destroy Context or Handle, Term, Abort...).
static char sonyApiRole(const std::string& api) {
    std::string rest = lower(api.substr(std::min<size_t>(11, api.size())));
    if (!rest.empty() && rest[0] == '2') rest.erase(0, 1);
    if (rest.rfind("unlock", 0) == 0) return 'u';
    for (const char* q : {"get", "is", "has", "check", "query", "show"}) {
        if (rest.rfind(q, 0) == 0) return 'q';
    }
    return 's';
}

struct SonyPick {
    Target t;
    int rank = 0;
    s64 lo = -1, hi = -1;   // trophy ids the callers pass (constants, a range check); -1: not seen
    std::string how;        // where the ids were seen
};

// Ports from PS3 / Vita / PS4 / PS5 keep their trophy module (a queue, a state machine, an "UNLOCK" thread) over
// Switch stubs of Sony's NP Trophy API: sceNpTrophyUnlockTrophy(ctx x0, handle x1, trophy id w2, int* platinum x3).
// Stripped builds have no symbols; what survives is the API's names in the stubs' log lines, the module's source
// path (__FILE__ in its allocations and asserts) and its thread names. From those seeds:
//  - a named unlock stub that live code calls with an id in w2 (rank 3);
//  - in the module (functions naming the source path or calling the API stubs, and the thread / task entries they
//    pass as code pointers): an unnamed call (ctx, handle, w2, &out) to a stub that returns 0, with `out` a stack
//    slot set to -1 (by the caller or the stub): the unlock stub whose log line was stripped (rank 2);
//  - the main thread's entry into the module: a function the game calls that stores its integer argument in a
//    heap node whose field the module reads back (the unlock queue). It runs even when the worker thread or task is
//    missing, so it is preferred (rank 4).
// API names that ask (Get/Is/Has...) or set up (Init/Create/Register/Destroy...) only locate the module.
static std::vector<SonyPick> sonyTrophy(const Image& img, const Xrefs& xr, Result& r,
                                        const std::function<bool(u64, const std::string&)>& usable) {
    std::vector<SonyPick> out;
    const u64 text_end = img.text_off + img.text_size, ro_end = img.ro_off + img.ro_size;
    struct Seed {
        u64 at;
        std::string text, api;
        char kind;   // 'a' API name, 'p' source path, 's' supporting (thread / proc names): never enough alone
        size_t refs = 0;
    };
    std::vector<Seed> seeds;
    std::unordered_map<u64, size_t> seed_at;
    for (u64 a = img.ro_off; a < ro_end; ++a) {
        if ((a > img.ro_off && img.mem[a - 1] != 0) || !img.mem[a]) continue;
        size_t n = 0;
        while (a + n < ro_end && n < 300 && img.mem[a + n]) ++n;
        const u64 next = a + n;
        if (n < 6 || n >= 300) {
            a = next;
            continue;
        }
        const std::string s(reinterpret_cast<const char*>(&img.mem[a]), n);
        bool printable = true, ident = true;
        for (char ch : s) {
            printable = printable && ch >= ' ' && ch <= '~';
            ident = ident && identChar(ch);
        }
        const std::string l = printable ? lower(s) : std::string();
        Seed sd{a, s, std::string(), 0};
        if (!printable) {
        } else if (!(sd.api = sonyApi(s)).empty()) {
            sd.kind = 'a';
        } else if (trophySourcePath(s)) {
            sd.kind = 'p';
        } else if ((contains(l, "unlock") && contains(l, "thread")) ||
                   (ident && trophyWordAt(s) &&
                    (contains(l, "proc") || contains(l, "thread") || contains(l, "task") || contains(l, "worker") || contains(l, "queue")))) {
            sd.kind = 's';
        }
        if (sd.kind) {
            seed_at[a] = seeds.size();
            seeds.push_back(sd);
        }
        a = next;
    }
    if (!std::any_of(seeds.begin(), seeds.end(), [](const Seed& s) { return s.kind != 's'; })) return out;

    // Code index, only for games with seeds: function starts (bl targets, pointers, code addresses made by adrp + add,
    // after padding or with a frame right after a return), code pointers, and the seeds' references (adrp + add up
    // to 7 instructions apart, adr, or a pointer slot loaded by adrp + ldr).
    std::vector<u64> starts, weak;   // weak: a frame right after a return, maybe the same function's slow path
    std::multimap<u64, u64> code_ptr;              // code address -> where it is made
    std::vector<std::pair<size_t, u64>> seed_refs;   // (seed, site)
    std::unordered_map<u64, size_t> slot_seed;       // pointer slot -> seed
    std::unordered_map<u64, u64> rel(img.relative.begin(), img.relative.end());
    for (const auto& x : img.relative) {
        auto it = seed_at.find(x.second);
        if (it != seed_at.end()) slot_seed.emplace(x.first, it->second);
        if (x.second >= img.text_off && x.second < text_end) starts.push_back(x.second);
    }
    for (u64 a = img.text_off; a + 4 <= text_end; a += 4) {
        const u32 w = img.rd32(a);
        if (sBl(w)) {
            const u64 t = a + static_cast<u64>(branchOffset(w));
            if (t >= img.text_off && t < text_end) starts.push_back(t);
            continue;
        }
        if (sRet(w) || sB(w)) {
            u64 b = a + 4;
            while (b + 4 <= text_end && b < a + 64 && (img.rd32(b) == 0 || img.rd32(b) == 0xD503201Fu)) b += 4;
            const u32 y = img.rd32(b);
            const bool frame = (y & 0xFFC07FFFu) == 0xA9807BFDu || (y & 0xFF0003FFu) == 0xD10003FFu;
            if (b + 4 <= text_end && y && b > a + 4) starts.push_back(b);
            else if (b + 4 <= text_end && sRet(w) && frame) weak.push_back(b);   // or a shrink-wrapped prologue
            continue;
        }
        if ((w & 0x9F000000u) == 0x10000000u) {   // adr
            const u64 t = static_cast<u64>(static_cast<s64>(a) + signExtend(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2), 21));
            auto it = seed_at.find(t);
            if (it != seed_at.end()) seed_refs.emplace_back(it->second, a);
            continue;
        }
        if ((w & 0x9F000000u) != 0x90000000u) continue;
        const u32 rd = w & 31;
        const u64 page = sPage(a, w);
        for (u64 b = a + 4; b < a + 32 && b + 4 <= text_end; b += 4) {
            const u32 x = img.rd32(b);
            if (((x >> 5) & 31) == rd && (x & 0xFFC00000u) == 0x91000000u) {   // add xD, xRD, #lo12
                const u64 t = page + ((x >> 10) & 0xFFF);
                auto it = seed_at.find(t);
                if (it != seed_at.end()) seed_refs.emplace_back(it->second, a);
                else if (t >= img.text_off && t < text_end && !(t & 3)) code_ptr.emplace(t, a);
                break;
            }
            if (((x >> 5) & 31) == rd && (x & 0xFFC00000u) == 0xF9400000u) {   // ldr xD, [xRD, #lo12]: a pointer slot
                auto it = slot_seed.find(page + ((x >> 10) & 0xFFF) * 8);
                if (it != slot_seed.end()) seed_refs.emplace_back(it->second, a);
                break;
            }
            if (sWrites(x, rd) || sB(x) || sBr(x)) break;
        }
    }
    for (const auto& c : code_ptr) starts.push_back(c.first);
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    const std::vector<u64> strong = starts;
    starts.insert(starts.end(), weak.begin(), weak.end());
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    auto ownerOf = [&](u64 site) {
        auto it = std::upper_bound(starts.begin(), starts.end(), site);
        return it == starts.begin() ? img.text_off : *std::prev(it);
    };
    auto strongOwner = [&](u64 site) {
        auto it = std::upper_bound(strong.begin(), strong.end(), site);
        return it == strong.begin() ? img.text_off : *std::prev(it);
    };
    auto endOf = [&](u64 f) {
        auto it = std::upper_bound(starts.begin(), starts.end(), f);
        return std::min<u64>(it == starts.end() ? text_end : *it, std::min<u64>(f + 0x4000, text_end));
    };
    // Reached: called or pointed to, or made as a code pointer (a thread / task entry) by a function that is.
    std::function<bool(u64, int)> live = [&](u64 f, int depth) -> bool {
        if (!xr.sites(f).empty() || xr.pointed(f)) return true;
        if (depth > 4) return false;
        auto range = code_ptr.equal_range(f);
        for (auto it = range.first; it != range.second; ++it) {
            const u64 o = ownerOf(it->second);
            if (o != f && live(o, depth + 1)) return true;
        }
        return false;
    };
    for (const auto& sr : seed_refs) ++seeds[sr.first].refs;
    size_t primary = 0;
    for (const auto& s : seeds) {
        primary += s.kind != 's' && s.refs;
        r.log.push_back("  seed \"" + (s.text.size() > 72 ? s.text.substr(0, 69) + "..." : s.text) + "\" (" +
                        (s.kind == 'a' ? "Sony trophy API " + s.api + (sonyApiRole(s.api) == 'u' ? ", unlock" : ", not an unlock")
                         : s.kind == 'p' ? std::string("trophy source file") : std::string("supporting only")) +
                        ") at main+" + hexOf(s.at) + ": " + std::to_string(s.refs) + " code ref(s)");
    }
    r.log.push_back("Sony NP Trophy: " + std::to_string(seeds.size()) + " seed(s) in .rodata, " + std::to_string(primary) +
                    " API / source path seed(s) used by code");
    if (!primary) return out;

    // API stubs: a small function that names exactly one API (its "not implemented" log line), or the call right
    // before a failure message that names the API (its result tested in between); {name, function} tables too.
    std::map<u64, std::string> stub_api, stub_how;
    std::set<u64> module;
    std::map<u64, std::string> member_how;
    std::map<u64, std::set<std::string>> fn_apis;
    for (const auto& sr : seed_refs) {
        if (seeds[sr.first].kind == 'a') fn_apis[ownerOf(sr.second)].insert(seeds[sr.first].api);
    }
    for (const auto& x : slot_seed) {
        auto h = rel.find(x.first + 8);
        if (seeds[x.second].kind == 'a' && h != rel.end() && h->second >= img.text_off && h->second < text_end) {
            stub_api.emplace(h->second, seeds[x.second].api);
            stub_how.emplace(h->second, "beside its name in a table at main+" + hexOf(x.first));
        }
    }
    for (const auto& sr : seed_refs) {
        const Seed& s = seeds[sr.first];
        if (s.kind != 'a') continue;
        const u64 f = ownerOf(sr.second);
        if (fn_apis[f].size() == 1 && endOf(f) - f <= 32 * 4) {
            stub_api.emplace(f, s.api);
            stub_how.emplace(f, "logs its own name");
            continue;
        }
        module.insert(f);
        member_how.emplace(f, "names " + s.api);
        for (u64 c = sr.second; c >= f + 4 && c + 40 > sr.second; c -= 4) {
            const u32 w = img.rd32(c - 4);
            if (!sBl(w)) continue;
            bool tested = false;
            for (u64 d = c; d < sr.second; d += 4) tested = tested || sTestsW0(img.rd32(d));
            if (tested) {
                const u64 callee = c - 4 + static_cast<u64>(branchOffset(w));
                stub_api.emplace(callee, s.api);
                stub_how.emplace(callee, "called before its failure message in main+" + hexOf(f));
            }
            break;
        }
    }
    for (const auto& st : stub_api) {
        for (u64 site : xr.sites(st.first)) {
            const u64 o = ownerOf(site);
            if (!stub_api.count(o) && module.insert(o).second) member_how.emplace(o, "calls " + st.second);
        }
        r.log.push_back("  " + st.second + ": stub main+" + hexOf(st.first) + " (" + stub_how[st.first] + "), " +
                        std::to_string(xr.sites(st.first).size()) + " call(s)");
    }
    for (const auto& sr : seed_refs) {
        const u64 o = ownerOf(sr.second);
        if (seeds[sr.first].kind == 'p' && !stub_api.count(o) && module.insert(o).second) member_how.emplace(o, "names the source file");
    }
    for (const auto& sr : seed_refs) {
        const u64 o = ownerOf(sr.second);
        if (seeds[sr.first].kind == 's' && !module.empty() && !stub_api.count(o) && module.insert(o).second)
            member_how.emplace(o, "names \"" + seeds[sr.first].text + "\"");
    }
    for (int round = 0; round < 2; ++round) {   // thread / task entries the module passes as code pointers
        std::vector<std::pair<u64, u64>> add;
        for (const auto& c : code_ptr) {
            if (module.count(ownerOf(c.second)) && !module.count(c.first) && !stub_api.count(c.first)) add.emplace_back(c.first, c.second);
        }
        for (const auto& a : add) {
            if (module.insert(a.first).second) member_how.emplace(a.first, "entry passed as a code pointer by main+" + hexOf(ownerOf(a.second)));
        }
    }
    std::string list;
    for (u64 f : module) {
        list += (list.empty() ? "" : "; ") + std::string("main+") + hexOf(f) + " " + member_how[f] + (live(f, 0) ? "" : ", never reached");
    }
    r.log.push_back("Sony trophy module: " + std::to_string(module.size()) + " function(s): " + list);

    // An id the trophy calls pass: constants right before a call, and a range check at the start of the caller
    // (sub wT, wR, #k; cmp wT, #n; b.hi), for the register `reg`.
    auto idRange = [&](u64 f, u32 reg, SonyPick& p) {
        for (u64 site : xr.sites(f)) {
            // The call itself, and the branches straight to it (a dispatcher's cases: mov w0, #id; b <the call>).
            std::vector<u64> from = xr.sites(site);
            from.push_back(site);
            for (u64 c0 : from)
            for (u64 c = c0; c >= c0 - 32 && c > img.text_off;) {
                c -= 4;
                const u32 w = img.rd32(c);
                if (sBl(w) || sB(w) || sBr(w)) break;
                if (!sWrites(w, reg)) continue;
                if ((w & 0x7FE00000u) == 0x52800000u) {   // movz wR / xR, #imm (hw 0)
                    const s64 v = (w >> 5) & 0xFFFF;
                    p.lo = p.lo < 0 ? v : std::min(p.lo, v);
                    p.hi = std::max(p.hi, v);
                    if (p.how.find("constants") == std::string::npos) p.how += std::string(p.how.empty() ? "" : ", ") + "constants at its calls";
                }
                break;
            }
            const u64 d = strongOwner(site);
            bool alias[32] = {};
            alias[reg] = true;
            s64 k = 0;
            for (u64 c = d; c < d + 64 && c < site; c += 4) {
                const u32 w = img.rd32(c);
                const u32 rd = w & 31, rn = (w >> 5) & 31;
                if ((w & 0xFFC00000u) == 0x51000000u && alias[rn]) {   // sub wT, wR, #k
                    k = (w >> 10) & 0xFFF;
                    alias[rd] = true;
                    continue;
                }
                if ((w & 0xFFE0FFE0u) == 0x2A0003E0u && alias[(w >> 16) & 31]) {   // mov wT, wR
                    alias[rd] = true;
                    continue;
                }
                if ((w & 0xFFC0001Fu) == 0x7100001Fu && alias[rn]) {   // cmp wT, #n, then b.hi / b.hs within 3
                    const s64 n = (w >> 10) & 0xFFF;
                    for (u64 b = c + 4; b < c + 16; b += 4) {
                        const u32 y = img.rd32(b);
                        if ((y & 0xFF000010u) != 0x54000000u) continue;
                        const u32 cond = y & 15;
                        // hi / hs skip out of range, ls / lo go to the in-range path; unsigned, so >= k too
                        const s64 top = cond == 8 || cond == 9 ? k + n : cond == 2 || cond == 3 ? k + n - 1 : -1;
                        if (top >= 0) {
                            p.lo = p.lo < 0 ? k : std::min(p.lo, k);
                            p.hi = std::max(p.hi, top);
                            p.how += std::string(p.how.empty() ? "" : ", ") + "range check " + std::to_string(k) + ".." +
                                     std::to_string(top) + " in main+" + hexOf(d);
                        }
                        break;
                    }
                    break;
                }
                if (sBl(w)) break;
            }
        }
    };
    auto addPick = [&](u64 f, u32 reg, const std::string& method, int rank, const std::string& why) {
        SonyPick p;
        p.t.address = f;
        p.t.arg_register = reg;
        p.t.first_instruction = img.rd32(f);
        p.t.method = method + "(number)";
        p.rank = rank;
        idRange(f, reg, p);
        r.log.push_back("  candidate " + method + " at " + hexOf(f) + " (number id in w" + std::to_string(reg) + ", " + why +
                        (p.hi >= 0 ? "; ids " + std::to_string(p.lo) + ".." + std::to_string(p.hi) + " from " + p.how : "") + ")");
        out.push_back(p);
    };
    // A stub: returns 0 within 8 instructions, calls and loads nothing PC-relative; x3: stores to [x3]; minus:
    // stores -1 there.
    auto stubBody = [&](u64 c, bool& x3, bool& minus) {
        x3 = minus = false;
        bool zero = false;
        s32 m1 = -1;
        for (int k = 0; k < 8 && c + 4 * k + 4 <= text_end; ++k) {
            const u32 w = img.rd32(c + 4u * k);
            if (sRet(w)) return zero;
            if (sBl(w) || sB(w) || sBr(w) || (w & 0x1F000000u) == 0x10000000u) return false;
            if (w == 0x2A1F03E0u || w == 0x52800000u || w == 0xAA1F03E0u || w == 0xD2800000u) zero = true;
            else if (sWrites(w, 0)) zero = false;
            if ((w & 0xFFFFFFE0u) == 0x12800000u) m1 = static_cast<s32>(w & 31);   // movn wK, #0: -1
            if ((w & 0xBFC003E0u) == 0xB9000060u) {                               // str w / x, [x3, #imm]
                x3 = true;
                minus = minus || static_cast<s32>(w & 31) == m1;
            }
        }
        return false;
    };
    // A call with an id in w2 and x3 = a stack slot (sp / x29 + imm); minus: the caller set that slot to -1.
    auto argShape = [&](u64 fn, u64 site, bool& w2, bool& x3, bool& minus) {
        w2 = x3 = minus = false;
        u32 base = 0, off = 0;
        for (u64 c = site >= 32 ? site - 32 : 0; c < site; c += 4) {
            const u32 w = img.rd32(c);
            if (sBl(w)) {
                w2 = x3 = false;
                continue;
            }
            if ((w & 0xFFC0001Fu) == 0x91000003u && sStack((w >> 5) & 31)) {
                x3 = true;
                base = (w >> 5) & 31;
                off = (w >> 10) & 0xFFF;
            } else if (sWrites(w, 3)) {
                x3 = false;
            }
            if (sWrites(w, 2)) w2 = true;
        }
        if (!x3) return;
        s32 m1 = -1;
        for (u64 c = fn; c < site; c += 4) {
            const u32 w = img.rd32(c);
            if ((w & 0xFFFFFFE0u) == 0x12800000u) m1 = static_cast<s32>(w & 31);
            if ((w & 0xFFC00000u) == 0xB9000000u && static_cast<s32>(w & 31) == m1 && ((w >> 5) & 31) == base && ((w >> 10) & 0xFFF) * 4 == off)
                minus = true;
        }
    };

    // 1. Named unlock stubs (and the other API stubs, logged as seeds only).
    for (const auto& st : stub_api) {
        const u64 f = st.first;
        const std::string what = st.second + " stub at main+" + hexOf(f);
        const char role = sonyApiRole(st.second);
        if (role != 'u') {
            r.log.push_back("  left out " + what + ": " + (role == 'q' ? "a query" : "setup or teardown") +
                            " API, only a seed to find the trophy module");
            continue;
        }
        size_t live_callers = 0;
        bool w2 = false, x3 = false, minus = false;
        for (u64 site : xr.sites(f)) {
            const u64 o = ownerOf(site);
            if (o == f || !live(o, 0)) continue;
            ++live_callers;
            bool a, b, c;
            argShape(o, site, a, b, c);
            w2 = w2 || a;
            x3 = x3 || b;
        }
        if (!live_callers && !xr.pointed(f)) {
            r.log.push_back("  left out " + what + ": " +
                            (xr.sites(f).empty() ? "disabled on Switch (nothing calls it)" : "called only from code nothing reaches"));
            continue;
        }
        bool body_x3 = false;
        stubBody(f, body_x3, minus);
        if (!w2 && !body_x3) {
            r.log.push_back("  left out " + what + ": no trophy id in w2 at its calls (Sony's order: ctx x0, handle x1, id w2, "
                            "platinum x3)");
            continue;
        }
        if (!usable(f, what)) continue;
        addPick(f, 2, st.second, 3, std::string("named stub, ") + std::to_string(live_callers) + " live call(s)" +
                                        (body_x3 ? ", writes the platinum flag at x3" : ", callers set w2"));
    }
    // 2. Unnamed unlock calls in the module: (ctx, handle, w2, &out) to a stub that returns 0, out = -1.
    std::set<u64> seen, workers;
    for (u64 wf : module) {
        for (u64 s = wf; s + 4 <= endOf(wf); s += 4) {
            const u32 w = img.rd32(s);
            if (!sBl(w)) continue;
            const u64 c = s + static_cast<u64>(branchOffset(w));
            if (stub_api.count(c) || module.count(c) || !seen.insert(c).second) continue;
            bool w2, x3, minus;
            argShape(wf, s, w2, x3, minus);
            bool sx3, sminus;
            if (!w2 || !x3 || !stubBody(c, sx3, sminus) || !(minus || sminus)) continue;
            const std::string what = "sceNpTrophyUnlockTrophy-shaped stub sub_" + hexOf(c).substr(2);
            bool only = true;
            for (u64 site : xr.sites(c)) only = only && module.count(ownerOf(site));
            if (!only) {
                r.log.push_back("  left out " + what + ": also called outside the trophy module (a shared stub)");
                continue;
            }
            if (!live(wf, 0)) {
                r.log.push_back("  left out " + what + ": its caller main+" + hexOf(wf) + " is never reached");
                continue;
            }
            if (!usable(c, what)) continue;
            workers.insert(wf);
            addPick(c, 2, what, 2, "called by main+" + hexOf(wf) + " with x3 = a stack slot set to -1, returns 0");
        }
    }
    // 3. The main thread's entry: stores its integer argument in a heap node's field the module reads back.
    std::set<u32> read_back;   // 32-bit fields the module loads (not from the stack)
    for (u64 f : module) {
        for (u64 c = f; c + 4 <= endOf(f); c += 4) {
            const u32 w = img.rd32(c);
            if ((w & 0xFFC00000u) == 0xB9400000u && !sStack((w >> 5) & 31)) read_back.insert(((w >> 10) & 0xFFF) * 4);
        }
    }
    for (u64 e : module) {
        if (workers.count(e) || std::any_of(out.begin(), out.end(), [&](const SonyPick& p) { return p.t.address == e; })) continue;
        s32 src[32];
        for (u32 k = 0; k < 32; ++k) src[k] = k <= 3 ? static_cast<s32>(k) : -1;
        s32 param = -1;
        u32 field = 0;
        bool node[32] = {};   // holds a pointer a call just returned (the allocator's new node)
        std::map<u32, s32> spilled;   // stack slot (sp / x29 + offset) -> parameter, across calls
        for (u64 c = e; c < e + 48 * 4 && c + 4 <= endOf(e); c += 4) {
            const u32 w = img.rd32(c);
            if (sRet(w)) break;
            if ((w & 0xFFC00000u) == 0xB9000000u && sStack((w >> 5) & 31)) {   // str wS, [sp, #off]: a spill
                spilled[((w >> 5) & 31) * 0x10000u + ((w >> 10) & 0xFFF)] = src[w & 31];
                continue;
            }
            if ((w & 0xFFC00000u) == 0xB9400000u && sStack((w >> 5) & 31)) {   // ldr wD, [sp, #off]: its reload
                auto it = spilled.find(((w >> 5) & 31) * 0x10000u + ((w >> 10) & 0xFFF));
                src[w & 31] = it == spilled.end() ? -1 : it->second;
                node[w & 31] = false;
                continue;
            }
            if ((w & 0xFFC00000u) == 0xB9000000u && src[w & 31] >= 0 && node[(w >> 5) & 31] &&
                read_back.count(((w >> 10) & 0xFFF) * 4)) {   // str wS, [node, #off]
                param = src[w & 31];
                field = ((w >> 10) & 0xFFF) * 4;
                break;
            }
            if ((w & 0xFFE0FFE0u) == 0x2A0003E0u) {   // mov wS, wK
                src[w & 31] = src[(w >> 16) & 31];
                node[w & 31] = false;
                continue;
            }
            if ((w & 0xFFE0FFE0u) == 0xAA0003E0u) {   // mov xD, xS
                node[w & 31] = node[(w >> 16) & 31];
                src[w & 31] = -1;
                continue;
            }
            if (sBl(w)) {
                for (u32 k = 0; k <= 18; ++k) src[k] = -1, node[k] = false;
                node[0] = true;
                continue;
            }
            for (u32 k = 0; k < 31; ++k) {
                if (sWrites(w, k)) src[k] = -1, node[k] = false;
            }
        }
        if (param < 0) continue;
        size_t outside = 0, total = xr.sites(e).size();
        for (u64 site : xr.sites(e)) outside += !module.count(ownerOf(site));
        const std::string what = "trophy unlock queue sub_" + hexOf(e).substr(2);
        if (!outside) {
            r.log.push_back("  left out " + what + ": only the trophy module calls it");
            continue;
        }
        if (!usable(e, what)) continue;
        addPick(e, static_cast<u32>(param), what, 4,
                "stores w" + std::to_string(param) + " at +" + hexOf(field) + " of a new node the module reads back, " +
                    std::to_string(outside) + " of " + std::to_string(total) + " call(s) from the game");
    }
    std::stable_sort(out.begin(), out.end(), [](const SonyPick& a, const SonyPick& b) { return a.rank > b.rank; });
    return out;
}

// The stores' own unlock functions, by the name their SDK gives them. A port that still calls one (over a stub, or a
// real SDK: Epic's exists for Switch, in its own module) tells exactly when an achievement unlocks.
struct StoreCall {
    const char* symbol;
    const char* store;
    u32 reg;          // the id's register
    char kind;        // 's' its name, 'i' a trophy number, 'x' a number written as text (Xbox)
    s32 list;         // >= 0: the register points to a structure with an array of names at this offset
    s32 percent;      // >= 0: the register that holds the progress, 100 = unlocked
};
// Signatures from each SDK's public headers.
static const StoreCall kStoreCalls[] = {
    // (EOS_HAchievements, const EOS_Achievements_UnlockAchievementsOptions*, ...): {int32 ApiVersion; UserId; const char** AchievementIds; uint32 count}
    {"EOS_Achievements_UnlockAchievements", "Epic", 1, 's', 16, -1},
    {"SteamAPI_ISteamUserStats_SetAchievement", "Steam", 1, 's', -1, -1},
    {"XblAchievementsUpdateAchievementAsync", "Xbox", 2, 'x', -1, 3},       // (context, xuid, id, percent, async)
    {"XblAchievementsManagerUpdateAchievement", "Xbox", 1, 'x', -1, 2},     // (xuid, id, percent)
    {"sceNpTrophyUnlockTrophy", "PlayStation", 2, 'i', -1, -1},             // (context, handle, id, platinum)
    {"sceNpTrophy2UnlockTrophy", "PlayStation", 2, 'i', -1, -1},
};
static const StoreCall* storeCall(const std::string& symbol) {
    for (const StoreCall& s : kStoreCalls) if (symbol == s.symbol) return &s;
    return nullptr;
}
// GOG's is a C++ method: galaxy::api::IStats::SetAchievement(const char* name).
static const StoreCall kGalaxy = {"galaxy::api::IStats::SetAchievement", "GOG", 1, 's', -1, -1};

// The stub that calls an imported function: adrp x16, slot; ldr x17, [x16, #lo]; add x16, x16, #lo; br x17.
static std::map<u64, u64> importStubs(const Image& img, const std::set<u64>& slots) {   // slot -> stub
    std::map<u64, u64> out;
    if (slots.empty()) return out;
    for (u64 a = img.text_off; a + 16 <= img.text_off + img.text_size; a += 4) {
        const u32 w = img.rd32(a), x = img.rd32(a + 4);
        if ((w & 0x9F00001Fu) != 0x90000010u || (x & 0xFFC003FFu) != 0xF9400211u) continue;
        if (img.rd32(a + 12) != 0xD61F0220u) continue;
        const u64 slot = sPage(a, w) + ((x >> 10) & 0xFFF) * 8;
        if (slots.count(slot)) out.emplace(slot, a);
    }
    return out;
}

Result makeNative(const std::string& main_nso, const std::vector<std::string>& string_ids) {
    Result r;
    r.engine = "native";
    Image img;
    if (!loadImage(main_nso, img, r.why)) return r;
    buildId(img, r);
    const Xrefs xr(img);
    const u64 text_end = img.text_off + img.text_size;
    const std::map<u64, std::string> managed_names = managedMethodNames(img);   // C# ports: method names
    auto managedName = [&](u64 f) {
        auto it = managed_names.find(f);
        return it == managed_names.end() ? std::string() : it->second;
    };
    std::vector<std::string> ids;
    for (const auto& s : string_ids) {
        if (!s.empty() && s.size() < 256 && std::find(ids.begin(), ids.end(), s) == ids.end()) ids.push_back(s);
    }

    struct Pick {
        Target t;
        char kind = 0;     // 'i' a number, 's' a C string, 'w' a UTF-16 string, 'o' a string object (len +16, chars +20)
        int rank = 0;
        s64 max_value = -1;
        bool trophy_command = false;   // a script command named TROPHY_..: Sony's word, its numbers are PSN trophy ids
        const StoreCall* store = nullptr;   // a store's own function
    };
    std::vector<Pick> picks;
    auto usable = [&](u64 addr, const std::string& what) {
        const u32 first = img.rd32(addr);
        if (!movable(first)) {
            r.log.push_back("  left out " + what + ": starts with a PC-relative instruction");
            return false;
        }
        if (xr.sites(addr).empty() && xr.pointed(addr) == 0) {
            r.log.push_back("  left out " + what + ": nothing calls it on Switch");
            return false;
        }
        // A check (IsAchievementUnlocked) returns what its callers test right away; an unlock's result goes unused.
        size_t tested = 0, sites = 0;
        for (u64 site : xr.sites(addr)) {
            ++sites;
            for (u64 c = site + 4; c < site + 12 && c + 4 <= text_end; c += 4) {
                const u32 y = img.rd32(c);
                const bool on_w0 = ((y & 0x7E000000u) == 0x34000000u && (y & 31) == 0) ||        // cbz/cbnz w0
                                   ((y & 0x7E000000u) == 0x36000000u && (y & 31) == 0) ||        // tbz/tbnz w0
                                   ((y & 0x7F20001Fu) == 0x6B00001Fu && ((y >> 5) & 31) == 0) ||  // cmp w0, wM
                                   ((y & 0x7F80001Fu) == 0x7100001Fu && ((y >> 5) & 31) == 0) ||  // cmp w0, #imm
                                   ((y & 0x7F80001Fu) == 0x7200001Fu && ((y >> 5) & 31) == 0);    // tst w0, #imm
                if (on_w0) {
                    ++tested;
                    break;
                }
                if ((y & 31) == 0 || (y & 0xFC000000u) == 0x94000000u) break;   // w0 replaced, another call
            }
        }
        if (sites >= 3 && tested * 2 > sites) {
            r.log.push_back("  left out " + what + ": " + std::to_string(tested) + " of " + std::to_string(sites) +
                            " callers test its result right away (a check, not an unlock)");
            return false;
        }
        return true;
    };

    // Exported functions by address, for "who calls this": a call site belongs to the last function starting before it.
    std::vector<std::pair<u64, std::string>> sym_at;
    for (u64 o = img.dynsym; img.dynsym_size && o + 24 <= img.dynsym + img.dynsym_size; o += 24) {
        const u32 name = img.rd32(o);
        const u64 value = img.rd64(o + 8);
        if ((img.mem.size() > o + 4 ? img.mem[o + 4] & 0xF : 0) != 2 || value <= img.text_off || value >= text_end ||
            name >= img.dynstr_size)
            continue;
        NativeName n;
        const std::string mangled = cstrAt(img, img.dynstr + name, 512);
        sym_at.emplace_back(value, demangleFirst(mangled, n) ? (n.scope.empty() ? n.name : n.scope + "::" + n.name) : mangled);
    }
    std::sort(sym_at.begin(), sym_at.end());

    // 0. The stores' own functions, defined in main (a stub) or imported from an SDK's module.
    {
        std::vector<std::pair<u64, const StoreCall*>> found;
        auto known = [&](const std::string& mangled) -> const StoreCall* {
            if (const StoreCall* s = storeCall(mangled)) return s;
            NativeName n;
            return mangled.rfind("_ZN6galaxy3api", 0) == 0 && demangleFirst(mangled, n) && n.name == "SetAchievement" && n.kind == 's' ? &kGalaxy : nullptr;
        };
        for (u64 o = img.dynsym; img.dynsym_size && o + 24 <= img.dynsym + img.dynsym_size; o += 24) {
            const u64 value = img.rd64(o + 8);
            if (img.rd32(o + 4) >> 16 == 0 || value <= img.text_off || value >= text_end || img.rd32(o) >= img.dynstr_size) continue;
            if (const StoreCall* s = known(cstrAt(img, img.dynstr + img.rd32(o), 512))) found.emplace_back(value, s);
        }
        std::map<u64, const StoreCall*> slots;
        for (const auto& x : img.imports)
            if (const StoreCall* s = known(cstrAt(img, img.dynstr + x.second, 512))) slots.emplace(x.first, s);
        std::set<u64> want;
        for (const auto& x : slots) want.insert(x.first);
        const std::map<u64, u64> stubs = importStubs(img, want);
        for (const auto& x : slots) {
            const auto it = stubs.find(x.first);
            if (it != stubs.end()) found.emplace_back(it->second, x.second);
            else r.log.push_back(std::string("  left out ") + x.second->symbol + ": imported, but main has no stub that calls it");
        }
        for (const auto& x : found) {
            const StoreCall& s = *x.second;
            const std::string what = std::string(s.store) + "'s " + s.symbol;
            const size_t calls = xr.sites(x.first).size();
            if (!calls && !xr.pointed(x.first)) {
                r.log.push_back("  left out " + what + ": nothing calls it on Switch");
                continue;
            }
            if (!movable(img.rd32(x.first))) {
                r.log.push_back("  left out " + what + ": starts with a PC-relative instruction");
                continue;
            }
            if (std::any_of(picks.begin(), picks.end(), [&](const Pick& p) { return p.t.address == x.first; })) continue;
            Pick p;
            p.kind = s.kind == 'i' ? 'i' : 's';
            p.store = &s;
            p.trophy_command = s.kind == 'i';
            p.rank = 1;   // after the game's own function, when that one has a name
            p.t.address = x.first;
            p.t.first_instruction = img.rd32(x.first);
            p.t.arg_register = s.reg;
            p.t.method = std::string(s.symbol) + (p.kind == 'i' ? "(number)" : "(name)");
            r.log.push_back("candidate " + p.t.method + " at main+" + hexOf(x.first) + " (" + s.store + "'s own function, " +
                            std::to_string(calls) + " call(s))");
            picks.push_back(p);
        }
    }

    // 1. Exported symbols: Achievements::Unlock(int), UnlockTrophy(const char*)...
    // Another platform's (PS4Trophy::Unlock, SteamAchievements::Set...): a port from PS4 / PS5 can keep that code with
    // a Switch stub under it. Kept, after every other candidate, when the game calls it from a function that isn't
    // another platform's or a sample's; one nothing calls was disabled for the Switch, and a hook there never runs.
    size_t nsyms = 0;
    for (u64 o = img.dynsym; img.dynsym_size && o + 24 <= img.dynsym + img.dynsym_size; o += 24) {
        const u32 name = img.rd32(o);
        const u8 info = img.mem.size() > o + 4 ? img.mem[o + 4] : 0;
        const u64 value = img.rd64(o + 8);
        if ((info & 0xF) != 2 || value <= img.text_off || value >= text_end || name >= img.dynstr_size) continue;   // STT_FUNC
        ++nsyms;
        const std::string mangled = cstrAt(img, img.dynstr + name, 512);
        NativeName n;
        if (!demangleFirst(mangled, n) || !n.kind) continue;
        if (std::any_of(picks.begin(), picks.end(), [&](const Pick& p) { return p.store && p.t.address == value; })) continue;
        const std::string full = n.scope.empty() ? n.name : n.scope + "::" + n.name;
        if (!analyzer::achievementWord(lower(full))) continue;
        std::string reason;
        bool other = false;
        if (!unlockingName(n.name, n.scope, reason)) {
            if (reason != "other platform's code") {
                r.log.push_back("  left out " + full + ": " + reason);
                continue;
            }
            std::string by;
            for (u64 site : xr.sites(value)) {
                auto o = std::upper_bound(sym_at.begin(), sym_at.end(), std::make_pair(site, std::string("\xff")));
                const std::string owner = o == sym_at.begin() ? std::string() : std::prev(o)->second;
                const std::string lo = lower(owner);
                if (otherPlatform(owner) || contains(lo, "sample") || contains(lo, "example") || contains(lo, "demo") ||
                    contains(lo, "test"))
                    continue;
                by = owner.empty() ? "unnamed code" : owner;
                break;
            }
            if (by.empty()) {
                r.log.push_back("  left out " + full + ": another platform's unlock, " +
                                (xr.sites(value).empty() ? std::string("disabled on Switch (nothing calls it)")
                                                         : std::string("called only by other platforms' code")));
                continue;
            }
            r.log.push_back("  kept " + full + ": another platform's unlock, called by " + by);
            other = true;
        }
        // SetTrophy(int) on a results screen is a cup, not an achievement: numbers need a real unlock verb, and
        // screens / menus are UI.
        const std::string ln = lower(n.name), ls = lower(n.scope);
        if (ln.rfind("set", 0) == 0 && n.kind != 's' && n.kind != 'w') {
            r.log.push_back("  left out " + full + ": a setter");
            continue;
        }
        if (contains(ls, "screen") || contains(ls, "menu") || contains(ls, "hud") || contains(ls, "result") ||
            contains(ls, "widget") || contains(ls, "popup")) {
            r.log.push_back("  left out " + full + ": UI");
            continue;
        }
        if (!usable(value, full)) continue;
        if (std::any_of(picks.begin(), picks.end(), [&](const Pick& p) { return p.t.address == value; })) continue;
        Pick p;
        p.kind = n.kind == 'e' ? 'i' : n.kind;
        p.t.address = value;
        p.t.first_instruction = img.rd32(value);
        p.t.arg_register = voteRegister(img, xr.sites(value), p.kind != 'i', n.nested ? 1 : 0, p.max_value);
        p.t.method = full + (p.kind == 'i' ? "(number)" : "(name)");
        const std::string l = lower(n.name);
        p.rank = other ? 0
                       : (contains(l, "unlock") || contains(l, "award") || contains(l, "grant") || contains(l, "trigger") ? 2 : 1) +
                             static_cast<int>(xr.sites(value).size() > 0);
        r.log.push_back("candidate " + p.t.method + " at main+" + hexOf(value) + " (symbol, x" + std::to_string(p.t.arg_register) +
                        ", " + std::to_string(xr.sites(value).size()) + " call(s))");
        picks.push_back(p);
    }
    if (nsyms) r.log.push_back(std::to_string(nsyms) + " exported functions");

    // 2. The known ids as strings in main, and the one function they are passed to (adrp + add, or a pointer
    // loaded from .data, then a call within a few instructions with that register untouched).
    if (picks.empty() && !ids.empty()) {
        std::unordered_map<std::string, size_t> want;
        for (size_t i = 0; i < ids.size(); ++i) want.emplace(ids[i], i);
        std::unordered_map<u64, std::pair<size_t, bool>> str;   // address -> (id, wide)
        const u64 ro_end = img.data_off + img.data_size;
        for (u64 a = img.ro_off; a < ro_end; ++a) {
            if (a > img.ro_off && img.mem[a - 1] != 0) continue;
            size_t n = 0;
            while (a + n < ro_end && n < 130 && img.mem[a + n]) ++n;
            if (n >= 3 && n <= 128) {
                auto it = want.find(idOf(std::string(reinterpret_cast<const char*>(&img.mem[a]), n)));
                if (it != want.end()) str.emplace(a, std::make_pair(it->second, false));
            }
            if ((a & 1) == 0 && a + 4 < ro_end && img.mem[a + 1] == 0 && img.mem[a] > ' ') {   // UTF-16, ASCII
                std::string w;
                for (u64 b = a; b + 1 < ro_end && w.size() < 130 && img.mem[b + 1] == 0 && img.mem[b]; b += 2) w += static_cast<char>(img.mem[b]);
                auto it = want.find(idOf(w));
                if (it != want.end()) str.emplace(a, std::make_pair(it->second, true));
            }
        }
        std::unordered_map<u64, u64> slot_of;   // .data slot -> string address
        for (const auto& x : img.relative) {
            if (str.count(x.second)) slot_of.emplace(x.first, x.second);
        }
        r.log.push_back(std::to_string(str.size()) + " of " + std::to_string(ids.size()) + " known ids are strings in main");
        struct Use {
            std::vector<size_t> ids;
            bool wide = false;
            std::vector<std::pair<u64, size_t>> calls;   // (call site, id)
        };
        std::map<std::pair<u64, u32>, Use> uses;   // (callee, register)
        // From the instruction that put an id's address in `reg` to the next bl, with reg untouched (mov followed).
        auto follow = [&](u64 from, u32 reg, size_t id, bool wide) {
            for (u64 c = from + 4; c < from + 48 && c + 4 <= text_end; c += 4) {
                const u32 y = img.rd32(c);
                if ((y & 0xFC000000u) == 0x94000000u) {   // bl
                    if (reg <= 7) {
                        Use& u = uses[{c + static_cast<u64>(branchOffset(y)), reg}];
                        u.ids.push_back(id);
                        u.wide = wide;
                        u.calls.push_back({c, id});
                    }
                    return;
                }
                if ((y & 0xFFE0FFE0u) == 0xAA0003E0u && ((y >> 16) & 31) == reg) {   // mov xD, xREG
                    reg = y & 31;
                    continue;
                }
                const bool store = (y & 0x3A000000u) == 0x38000000u && ((y >> 22) & 1) == 0;
                if ((y & 31) == reg && !store) return;   // overwritten
                if ((y & 0x7C000000u) == 0x14000000u || (y & 0xFE1F0000u) == 0xD61F0000u) return;   // b, br, ret
            }
        };
        size_t by_adr = 0;
        for (u64 a = img.text_off; !str.empty() && a + 4 <= text_end; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0x9F000000u) == 0x10000000u) {   // adr: a string within 1 MB of the code
                s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
                if (imm & (1 << 20)) imm -= 1 << 21;
                auto s = str.find(a + static_cast<u64>(imm));
                if (s != str.end()) {
                    ++by_adr;
                    follow(a, w & 31, s->second.first, s->second.second);
                }
                continue;
            }
            if ((w & 0x9F000000u) != 0x90000000u) continue;   // adrp
            const u32 rd = w & 31;
            s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
            if (imm & (1 << 20)) imm -= 1 << 21;
            const u64 page = (a & ~0xFFFull) + static_cast<u64>(imm << 12);
            for (u64 b = a + 4; b < a + 24 && b + 4 <= text_end; b += 4) {
                const u32 x = img.rd32(b);
                if (((x >> 5) & 31) != rd) continue;
                u64 target = 0;
                if ((x & 0xFF800000u) == 0x91000000u) target = page + ((x >> 10) & 0xFFF);                    // add
                else if ((x & 0xFFC00000u) == 0xF9400000u) target = slot_of.count(page + ((x >> 10) & 0xFFF) * 8)   // ldr
                                                                         ? slot_of[page + ((x >> 10) & 0xFFF) * 8] : 0;
                else break;
                auto s = str.find(target);
                if (s == str.end()) break;
                follow(b, x & 31, s->second.first, s->second.second);
                break;
            }
        }
        if (by_adr) r.log.push_back(std::to_string(by_adr) + " id reference(s) through a single adr");
        for (const auto& u : uses) {
            std::vector<size_t> distinct = u.second.ids;
            std::sort(distinct.begin(), distinct.end());
            distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
            const u64 f = u.first.first;
            const size_t all = xr.sites(f).size();
            const std::string what = "the function at main+" + hexOf(f) + " (" + std::to_string(distinct.size()) + " ids in x" +
                                     std::to_string(u.first.second) + ", " + std::to_string(all) + " calls)";
            if (distinct.size() < std::min<size_t>(2, str.size())) continue;
            if (all > u.second.ids.size() * 3 + 2) {
                r.log.push_back("  left out " + what + ": called with much else (a string helper)");
                continue;
            }
            if (!usable(f, what)) continue;
            Pick p;
            p.kind = u.second.wide ? 'w' : 's';
            p.t.address = f;
            p.t.arg_register = u.first.second;
            p.t.first_instruction = img.rd32(f);
            p.t.method = "sub_" + hexOf(f).substr(2) + "(id string)";
            p.rank = static_cast<int>(distinct.size());
            r.log.push_back("candidate " + what);
            picks.push_back(p);
        }
    // 2b. Managed string objects (MonoGame BRUTE ports: Slay the Spire, TowerFall): each literal is made once at
    //     startup by a string helper (`x0 = AllocConstString(L"ID", n)`) and kept in a global (`str x0, [slot]`);
    //     the game loads that global and passes the object on. The function most ids' objects go to is the unlock;
    //     the object is {header 16 bytes, s32 length, UTF-16 chars} as in il2cpp, so the System.String hook reads it.
    if (picks.empty()) {
        // Every string the helper makes is followed, the list's ids and the others (kOther): an unlock is passed
        // almost only the list's ids (a few Switch-only ones aside); a function passed mostly other strings has keys of its own that share a few
        // names with the achievements (Slay the Spire's boss keys: AUTOMATON, COLLECTOR... also achievements).
        const size_t kOther = static_cast<size_t>(-1);
        std::unordered_map<u64, size_t> slot_id;
        for (const auto& u : uses) {
            const u64 f = u.first.first;
            if (u.first.second != 0 || xr.sites(f).size() <= u.second.ids.size() * 3 + 2) continue;   // helpers only
            std::unordered_map<u64, size_t> listed(u.second.calls.begin(), u.second.calls.end());
            for (u64 site : xr.sites(f)) {
                auto li = listed.find(site);
                const std::pair<u64, size_t> cs{site, li == listed.end() ? kOther : li->second};
                u64 known[32] = {};
                for (u64 c = cs.first + 4; c < cs.first + 40 && c + 4 <= text_end; c += 4) {
                    const u32 y = img.rd32(c);
                    const u32 rd = y & 31, rn = (y >> 5) & 31;
                    if ((y & 0x9F000000u) == 0x90000000u) {   // adrp
                        s64 imm = static_cast<s64>(((y >> 29) & 3) | (((y >> 5) & 0x7FFFF) << 2));
                        if (imm & (1 << 20)) imm -= 1 << 21;
                        known[rd] = (c & ~0xFFFull) + static_cast<u64>(imm << 12);
                    } else if ((y & 0xFFC00000u) == 0x91000000u && known[rn]) {   // add xD, xN, #imm
                        known[rd] = known[rn] + ((y >> 10) & 0xFFF);
                    } else if ((y & 0xFFC00000u) == 0xF9400000u && known[rn]) {   // ldr xD, [xN, #imm]: a GOT entry
                        const u64 at = known[rn] + ((y >> 10) & 0xFFF) * 8;
                        known[rd] = at + 8 <= img.mem.size() ? img.rd64(at) : 0;
                    } else if ((y & 0xFFC0001Fu) == 0xF9000000u) {   // str x0, [xS, #imm]: the global
                        if (known[rn]) {
                            const u64 g = known[rn] + ((y >> 10) & 0xFFF) * 8;
                            if (cs.second != kOther || !slot_id.count(g)) slot_id[g] = cs.second;
                        }
                        break;
                    } else if (rd == 0 || (y & 0xFC000000u) == 0x94000000u) {
                        break;   // x0 replaced, or another call
                    } else if ((y & 0x3A000000u) != 0x38000000u || ((y >> 22) & 1)) {
                        known[rd] = 0;
                    }
                }
            }
        }
        if (!slot_id.empty()) {
            std::map<std::pair<u64, u32>, Use> saved;
            saved.swap(uses);   // follow() fills `uses`: the objects' calls, apart from the literals'
            for (u64 a = img.text_off; a + 4 <= text_end; a += 4) {
                const u32 w = img.rd32(a);
                if ((w & 0x9F000000u) != 0x90000000u) continue;
                const u32 rd = w & 31;
                s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
                if (imm & (1 << 20)) imm -= 1 << 21;
                u64 reg_value = (a & ~0xFFFull) + static_cast<u64>(imm << 12);
                u32 reg = rd;
                for (u64 b = a + 4; b < a + 20 && b + 4 <= text_end; b += 4) {
                    const u32 x = img.rd32(b);
                    if ((x & 0xFFC00000u) != 0xF9400000u || ((x >> 5) & 31) != reg) continue;
                    const u64 at = reg_value + ((x >> 10) & 0xFFF) * 8;
                    auto it = slot_id.find(at);
                    if (it != slot_id.end()) {   // the object itself
                        follow(b, x & 31, it->second, true);
                        break;
                    }
                    if (at + 8 > img.mem.size()) break;
                    reg_value = img.rd64(at);   // through a GOT entry to the global
                    reg = x & 31;
                    if (!slot_id.count(reg_value)) break;
                }
            }
            size_t listed_slots = 0;
            for (const auto& x : slot_id) listed_slots += x.second != kOther;
            r.log.push_back(std::to_string(listed_slots) + " ids kept as string objects in globals (made by a string helper, " +
                            std::to_string(slot_id.size() - listed_slots) + " other strings)");
            for (const auto& u : uses) {
                std::vector<size_t> distinct;
                size_t others = 0;
                for (size_t id : u.second.ids) {
                    if (id == kOther) ++others;
                    else distinct.push_back(id);
                }
                std::sort(distinct.begin(), distinct.end());
                distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
                if (distinct.empty()) continue;
                const u64 f = u.first.first;
                const std::string what = "the function at main+" + hexOf(f) + " (" + std::to_string(distinct.size()) +
                                         " id objects in x" + std::to_string(u.first.second) + ", " +
                                         std::to_string(xr.sites(f).size()) + " calls)";
                if (distinct.size() < std::min<size_t>(2, listed_slots)) continue;
                const size_t listed_calls = u.second.ids.size() - others;
                if (others * 2 > listed_calls) {   // over a third other strings: an unlock gets almost only ids
                    r.log.push_back("  left out " + what + ": passed " + std::to_string(others) + " other strings and " +
                                    std::to_string(listed_calls) + " ids (keys of its own)");
                    continue;
                }
                const std::string name = managedName(f);
                if (!name.empty() && queryName(name)) {
                    r.log.push_back("  left out " + what + ": " + name + " asks, doesn't unlock");
                    continue;
                }
                if (xr.sites(f).size() > listed_calls * 3 + 2) {
                    r.log.push_back("  left out " + what + ": called with much else" + (name.empty() ? "" : " (" + name + ")"));
                    continue;
                }
                // A list of all achievements built in one place (a menu's items) isn't an unlock: its calls with
                // ids sit together in one function; unlocks are spread over the game.
                u64 lo = ~0ull, hi = 0;
                for (const auto& cs : u.second.calls) {
                    lo = std::min(lo, cs.first);
                    hi = std::max(hi, cs.first);
                }
                if (distinct.size() >= 5 && hi - lo < 0x2000) {
                    r.log.push_back("  left out " + what + ": all its id calls are within " + std::to_string(hi - lo) +
                                    " bytes (a list built in one place, not unlocks)");
                    continue;
                }
                if (!usable(f, what)) continue;
                Pick p;
                p.kind = 'o';
                p.t.address = f;
                p.t.arg_register = u.first.second;
                p.t.first_instruction = img.rd32(f);
                p.t.method = (name.empty() ? "sub_" + hexOf(f).substr(2) : name) + "(id string object)";
                p.rank = static_cast<int>(distinct.size());
                r.log.push_back("candidate " + what + (name.empty() ? "" : ": " + name));
                picks.push_back(p);
            }
            uses.swap(saved);
        }
    }
    }   // 2.
    // 3. Script commands: engines register their script functions as {name, handler} pairs in .data
    //    (Persona 5 Royal's TROPHY_REQUEST). A handler reads its arguments from the script VM and ends with the
    //    game's own unlock: its last call before ret, with the id moved from an earlier call's result
    //    (`mov w1, w0; ...; bl unlock`). Every such command that lands on the same function counts as a vote.
    if (picks.empty()) {
        std::vector<u64> slots;
        for (const auto& x : img.relative) slots.push_back(x.first);
        std::sort(slots.begin(), slots.end());
        std::map<std::pair<u64, u32>, std::vector<std::string>> unlocks;   // (function, register) -> commands
        for (const auto& x : img.relative) {
            if ((x.first & 7) || x.second < img.ro_off || x.second >= img.ro_off + img.ro_size) continue;
            if (!std::binary_search(slots.begin(), slots.end(), x.first + 8)) continue;
            const u64 handler = img.rd64(x.first + 8);
            if (handler < img.text_off || handler >= text_end) continue;
            const std::string name = cstrAt(img, x.second, 80);
            const std::string l = lower(name);
            if (name.size() < 4 || !analyzer::achievementWord(l)) continue;
            bool ident = true;
            for (char ch : name) ident = ident && identChar(ch);
            if (!ident) continue;
            const char* not_prefix[] = {"get", "is", "has", "check", "show", "display", "reset", "clear", "open", "draw"};
            bool skip = false;
            for (const char* np : not_prefix) skip = skip || l.rfind(np, 0) == 0;
            if (skip || contains(l, "reset") || contains(l, "clear") || contains(l, "debug")) continue;
            // The handler's last bl before its first ret; the register its id is in: wN set by `mov wN, w0`
            // (an earlier call's result) in the few instructions before.
            u64 last = 0;
            u32 reg = 32;
            for (int k = 0; k < 64; ++k) {
                const u64 a = handler + 4ull * k;
                const u32 w = img.rd32(a);
                if ((w & 0xFC000000u) == 0x94000000u) {
                    last = a + branchOffset(w);
                    reg = 32;
                    for (int j = 1; j <= 4; ++j) {
                        const u32 p = img.rd32(a - 4ull * j);
                        if ((p & 0xFFFFFFE0u) == 0x2A0003E0u && (p & 31) <= 3) {   // mov wN, w0
                            reg = p & 31;
                            break;
                        }
                    }
                }
                if (w == 0xD65F03C0u) break;
            }
            if (!last || reg > 3 || last < img.text_off || last >= text_end) {
                r.log.push_back("  script command " + name + " (handler " + hexOf(handler) + "): no final call with an id");
                continue;
            }
            unlocks[{last, reg}].push_back(name);
        }
        for (const auto& u : unlocks) {
            std::string names;
            for (const auto& n : u.second) names += (names.empty() ? "" : ", ") + n;
            const std::string what = "the function the script commands " + names + " end with";
            r.log.push_back("  " + what + ": " + hexOf(u.first.first) + " (w" + std::to_string(u.first.second) + ")");
            if (!usable(u.first.first, what)) continue;
            Pick p;
            p.kind = 'i';
            p.t.address = u.first.first;
            p.t.first_instruction = img.rd32(u.first.first);
            p.t.arg_register = u.first.second;
            p.t.method = "script " + names + " -> main+" + hexOf(u.first.first) + "(number)";
            p.rank = static_cast<int>(u.second.size());
            for (const auto& n : u.second) p.trophy_command = p.trophy_command || contains(lower(n), "trophy");
            picks.push_back(p);
        }
    }
    // 4. Ids read from main itself, for C# ports whose ids don't match the PC list (or with no list): string
    //    literals made into objects at startup and kept in globals (see 2b), loaded into an argument register
    //    right before a call. The function called with many id-shaped literals (DARKWORLD_BOSS_A, QUEST_B...)
    //    from all over the game is the unlock; the literals become the list. TowerFall's port emptied its
    //    UnlockAchievement to a bare ret, but the 18 calls with their ids are still there.
    if (picks.empty()) {
        auto page = [](u64 at, u32 w) {
            s64 imm = static_cast<s64>(((w >> 29) & 3) | (((w >> 5) & 0x7FFFF) << 2));
            if (imm & (1 << 20)) imm -= 1 << 21;
            return (at & ~0xFFFull) + static_cast<u64>(imm << 12);
        };
        auto idShaped = [](const std::string& t) {
            if (t.size() < 3 || t.size() > 64) return false;
            bool letter = false;
            for (char ch : t) {
                if (ch >= 'A' && ch <= 'Z') letter = true;
                else if (!(ch >= '0' && ch <= '9') && ch != '_') return false;
            }
            return letter;
        };
        // global -> literal: "adrp x0, lit; add x0; ... bl helper; ...; str x0, [global]" (through a GOT entry).
        std::unordered_map<u64, std::string> lit;
        for (u64 a = img.text_off; a + 8 <= text_end; a += 4) {
            const u32 w = img.rd32(a), x = img.rd32(a + 4);
            if ((w & 0x9F00001Fu) != 0x90000000u || (x & 0xFFC003FFu) != 0x91000000u) continue;   // adrp x0; add x0, x0
            const u64 at = page(a, w) + ((x >> 10) & 0xFFF);
            if (at < img.ro_off || at + 2 > img.ro_off + img.ro_size || (at & 1)) continue;
            std::string t;
            for (u64 b = at; b + 1 < img.ro_off + img.ro_size && t.size() < 66 && img.mem[b] && img.mem[b + 1] == 0; b += 2) {
                t += static_cast<char>(img.mem[b]);
            }
            if (!idShaped(t)) continue;
            u64 known[32] = {};
            bool called = false;
            for (u64 c = a + 8; c < a + 48 && c + 4 <= text_end; c += 4) {
                const u32 y = img.rd32(c);
                const u32 rd = y & 31, rn = (y >> 5) & 31;
                if ((y & 0xFC000000u) == 0x94000000u) {
                    if (called) break;
                    called = true;
                } else if (!called) {
                    if (rd == 0 && (y & 0x3A000000u) != 0x38000000u) break;   // x0 replaced before the call
                } else if ((y & 0x9F000000u) == 0x90000000u) {
                    known[rd] = page(c, y);
                } else if ((y & 0xFFC00000u) == 0xF9400000u && known[rn]) {
                    const u64 slot = known[rn] + ((y >> 10) & 0xFFF) * 8;
                    known[rd] = slot + 8 <= img.mem.size() ? img.rd64(slot) : 0;
                } else if ((y & 0xFFC0001Fu) == 0xF9000000u) {   // str x0, [xG, #imm]
                    if (known[rn]) lit.emplace(known[rn] + ((y >> 10) & 0xFFF) * 8, t);
                    break;
                } else if (rd == 0) {
                    break;
                }
            }
        }
        // Calls with a literal's object in x0..x3, loaded within 8 instructions before.
        struct Seen {
            std::vector<std::string> ids;
            u64 lo = ~0ull, hi = 0;
        };
        std::map<std::pair<u64, u32>, Seen> calls;
        for (u64 a = img.text_off + 32; !lit.empty() && a + 4 <= text_end; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0xFC000000u) != 0x94000000u) continue;
            u64 known[32] = {}, obj[32] = {};
            for (u64 c = a - 32; c < a; c += 4) {
                const u32 y = img.rd32(c);
                const u32 rd = y & 31, rn = (y >> 5) & 31;
                if ((y & 0x9F000000u) == 0x90000000u) {
                    known[rd] = page(c, y);
                    obj[rd] = 0;
                } else if ((y & 0xFFC00000u) == 0xF9400000u) {   // ldr xD, [xN, #imm]
                    const u64 slot = known[rn] ? known[rn] + ((y >> 10) & 0xFFF) * 8 : 0;
                    obj[rd] = slot && lit.count(slot) ? slot : 0;
                    known[rd] = slot && !obj[rd] && slot + 8 <= img.mem.size() ? img.rd64(slot) : 0;
                } else if ((y & 0xFFE0FFE0u) == 0xAA0003E0u) {   // mov xD, xM
                    const u32 rm = (y >> 16) & 31;
                    obj[rd] = obj[rm];
                    known[rd] = known[rm];
                } else if ((y & 0x3A000000u) != 0x38000000u || ((y >> 22) & 1)) {   // anything but a store
                    obj[rd] = 0;
                    known[rd] = 0;
                }
                if ((y & 0xFC000000u) == 0x94000000u || (y & 0xFE1F0000u) == 0xD61F0000u) {   // an earlier call
                    for (u32 k = 0; k < 19; ++k) obj[k] = known[k] = 0;
                }
            }
            for (u32 reg = 0; reg < 4; ++reg) {
                if (!obj[reg]) continue;
                Seen& s = calls[{a + static_cast<u64>(branchOffset(w)), reg}];
                s.ids.push_back(lit[obj[reg]]);
                s.lo = std::min(s.lo, a);
                s.hi = std::max(s.hi, a);
            }
        }
        r.log.push_back(std::to_string(lit.size()) + " id-shaped string literals kept in globals");
        // Methods named like an unlock in the runtime's method table win over the most literals (sound names...).
        std::set<u64> named;
        for (const auto& m : managed_names) {
            const std::string l = lower(m.second);
            if ((contains(l, "unlock") || analyzer::achievementWord(l)) && !queryName(m.second)) named.insert(m.first);
        }
        if (!named.empty()) r.log.push_back(std::to_string(named.size()) + " method(s) named like an unlock in the runtime's method table");
        const std::pair<u64, u32>* best = nullptr;
        size_t best_n = 0;
        bool best_named = false;
        for (const auto& c : calls) {
            std::vector<std::string> d = c.second.ids;
            std::sort(d.begin(), d.end());
            d.erase(std::unique(d.begin(), d.end()), d.end());
            const size_t all = xr.sites(c.first.first).size();
            const bool is_named = named.count(c.first.first) > 0;
            if (d.size() < (is_named ? 2u : 5u) || all > c.second.ids.size() * 2 + 4) continue;
            if (!is_named && c.second.hi - c.second.lo < 0x2000) continue;
            if (!named.empty() && !is_named) continue;   // a named unlock exists: only those
            if (d.size() > best_n || (is_named && !best_named)) {
                best_n = d.size();
                best = &c.first;
                best_named = is_named;
            }
        }
        if (best) {
            const std::string what = "the function at main+" + hexOf(best->first) + " (" + std::to_string(best_n) +
                                     " id literals from main in x" + std::to_string(best->second) +
                                     (best_named ? ", named like an unlock" : "") + ")";
            if (usable(best->first, what)) {
                ids.clear();
                for (const auto& t : calls[*best].ids) {
                    if (std::find(ids.begin(), ids.end(), t) == ids.end()) ids.push_back(t);
                }
                Pick p;
                p.kind = 'o';
                p.t.address = best->first;
                p.t.arg_register = best->second;
                p.t.first_instruction = img.rd32(best->first);
                p.t.method = (managedName(best->first).empty() ? "sub_" + hexOf(best->first).substr(2) : managedName(best->first)) +
                             "(id string object)";
                p.rank = static_cast<int>(best_n);
                r.log.push_back("candidate " + what + "; the ids come from main");
                picks.push_back(p);
            }
        }
    }
    // 5. Sony NP Trophy ports (PS3 / Vita / PS4 / PS5), stripped: see sonyTrophy. One target, the best ranked; the
    //    others are logged as fallbacks. Ids are Sony's trophy ids: 0 is the Platinum, which the system awards
    //    itself, so a game passes 1..N; the bits keep that numbering so bit k is the list's trophy k.
    s64 sony_slots = -1;
    if (picks.empty()) {
        const std::vector<SonyPick> sony = sonyTrophy(img, xr, r, usable);
        if (!sony.empty()) {
            const SonyPick& b = sony[0];
            for (size_t k = 1; k < sony.size(); ++k) {
                r.log.push_back("  fallback (not hooked) " + sony[k].t.method + " at main+" + hexOf(sony[k].t.address) + " (w" +
                                std::to_string(sony[k].t.arg_register) + ")");
            }
            Pick p;
            p.kind = 'i';
            p.t = b.t;
            p.rank = b.rank;
            p.max_value = b.hi;
            picks.push_back(p);
            const s64 listed = static_cast<s64>(string_ids.size());
            s64 slots = b.hi >= 0 ? b.hi + 1 : -1;
            if (listed > 0) slots = std::max(slots, listed + 1);   // the list's trophies 1..N, and the Platinum at 0
            if (slots <= 0) slots = 64;
            sony_slots = std::min<s64>(slots, 1024);
            r.log.push_back("Sony trophy id in w" + std::to_string(b.t.arg_register) + " of " + b.t.method + ": " +
                            (b.hi >= 0 ? "ids " + std::to_string(b.lo) + ".." + std::to_string(b.hi) + " seen (" + b.how + ")"
                                       : std::string("no id seen in the code")) +
                            (listed > 0 ? ", " + std::to_string(listed) + " in the list" : std::string()) + ": " +
                            std::to_string(sony_slots) + " slots (TROPHY_0.." + std::to_string(sony_slots - 1) + ")");
            r.log.push_back(b.lo >= 1 ? "Sony trophy ids start at " + std::to_string(b.lo) +
                                            ": id 0 is never passed, it is the Platinum (the system awards it); "
                                            "TROPHY_1..N follow the PSN / Vita list order"
                                      : b.lo == 0 ? std::string("Sony trophy id 0 is passed: 0-based ids (no Platinum slot)")
                                                  : std::string("Sony trophy ids unknown: TROPHY_0 is id 0 (the Platinum on PSN / Vita lists)"));
        }
    }
    if (picks.empty()) {
        r.why = "no function that unlocks by number or by name was found (no exported symbol, no id passed as a string, "
                "no script command that unlocks, no id literals from main, no Sony trophy unlock)";
        return r;
    }
    std::stable_sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) { return a.rank > b.rank; });
    const char kind = picks[0].kind;
    picks.erase(std::remove_if(picks.begin(), picks.end(), [&](const Pick& p) { return p.kind != kind; }),
                picks.end());
    if (picks.size() > kMaxHooks) picks.resize(kMaxHooks);
    const bool by_name = kind != 'i';
    bool trophy_command = false;
    if (!by_name && sony_slots < 0 && picks[0].trophy_command) {
        // "Trophy" is PlayStation's word: a port's TROPHY_REQUEST(n) passes the PSN trophy number (Persona 5 Royal).
        // The scripts hold the numbers, so their range isn't known: the default slots, named by the PSN list's numbers.
        trophy_command = true;
        sony_slots = std::min<s64>(std::max<s64>(64, static_cast<s64>(string_ids.size()) + 1), 1024);
        r.log.push_back(std::string(picks[0].store ? "PlayStation's own unlock function" : "script command named for trophies") + ": its numbers are PlayStation trophy ids (range not in main: " +
                        std::to_string(sony_slots) + " slots)");
    }
    if (by_name && picks[0].store && picks[0].store->kind == 'x' &&
        std::none_of(ids.begin(), ids.end(), [](const std::string& s) { return s.find_first_not_of("0123456789") == std::string::npos; })) {
        // Xbox passes a number as text ("1", "2"...), in the order of its own list; another store's ids never match.
        const size_t n = ids.empty() ? 64 : ids.size();
        ids.clear();
        for (size_t i = 1; i <= n; ++i) ids.push_back(std::to_string(i));
        picks.erase(std::remove_if(picks.begin(), picks.end(), [](const Pick& p) { return !p.store || p.store->kind != 'x'; }), picks.end());
        r.log.push_back("Xbox achievements are numbers: 1.." + std::to_string(n));
    }
    if (by_name && ids.empty()) {
        r.why = picks[0].t.method + " unlocks by name, but no names are known: add its PC list (tools/fetch_steam.py)";
        return r;
    }

    u64 want = by_name ? ids.size() : 64;
    if (sony_slots > 0) {
        want = static_cast<u64>(sony_slots);
    } else if (!by_name) {
        s64 top = static_cast<s64>(string_ids.size()) - 1;
        for (const auto& p : picks) top = std::max(top, p.max_value);
        want = static_cast<u64>(std::min<s64>(std::max<s64>(top + 1, 64), 1024));
    }
    const RamPlan ram = planRam(img.end, img.mapped, by_name, want);
    r.counter = ram.counter;
    r.bits = ram.bits;
    if (!ram.note.empty()) r.log.push_back(ram.note);
    const u64 room = ram.room_bits;
    u32 nbits = 0;
    if (by_name) {
        if (ids.size() > room) {
            r.log.push_back("only " + std::to_string(room) + " of " + std::to_string(ids.size()) + " names fit in the free memory after .bss");
            ids.resize(static_cast<size_t>(room));
        }
        nbits = static_cast<u32>(ids.size());
    } else {
        s64 top = static_cast<s64>(string_ids.size()) - 1;   // a PC list's size, the constants callers pass
        for (const auto& p : picks) top = std::max(top, p.max_value);
        nbits = static_cast<u32>(std::min<s64>(std::max<s64>(top + 1, 64), 1024));
        if (sony_slots > 0) nbits = static_cast<u32>(sony_slots);
        if (nbits > room) r.log.push_back("only " + std::to_string(room) + " of " + std::to_string(nbits) + " ids fit in the free memory after .bss");
        nbits = static_cast<u32>(std::min<u64>(nbits, room));
    }
    if (nbits == 0 || !ramCheck(r, img.mapped, nbits, by_name)) {
        r.why = "no free memory after .bss for the bit array";
        return r;
    }
    std::vector<u32> table;
    for (const auto& s : ids) table.push_back(picks[0].kind == 'w' || picks[0].kind == 'o' ? stringHash(s) : bytesHash(s));
    std::vector<Target> targets;
    for (const auto& p : picks) targets.push_back(p.t);
    const std::vector<Region> regions = codeRegions(img, std::vector<GmFunc>(), targets.size() * (64 * 4 + table.size() * 4), r.log);
    size_t fit = 0;
    placeHooks(r, targets, regions, [&](size_t i, u64 cave, u64 report) {
        const Target& t = targets[i];
        if (picks[i].kind == 'o')
            return stringCaveCode(cave, r.counter, r.bits, t.arg_register, table, t.first_instruction, t.address + 4, -1, -1, report);
        const NameArg arg = picks[i].store ? NameArg{picks[i].store->list, picks[i].store->percent} : NameArg{};
        return by_name ? cstrCaveCode(cave, r.counter, r.bits, t.arg_register, picks[i].kind == 'w', table, t.first_instruction, t.address + 4,
                                      report, arg)
                       : caveCode(cave, r.counter, r.bits, t.arg_register, nbits, t.first_instruction, t.address + 4, report);
    }, fit);
    if (!fit) {
        r.why = "no free space after .text for the hook code";
        return r;
    }
    r.by_name = by_name;
    if (by_name) {
        r.enum_name = picks[0].kind == 'o' ? "names (string object)" : picks[0].kind == 'w' ? "names (UTF-16 string)" : "names (C string)";
        for (size_t i = 0; i < ids.size(); ++i) r.achievements.push_back(Achievement{ids[i], static_cast<s64>(i), "", "", false});
    } else {
        r.enum_name = trophy_command ? "numbers (Sony trophy id, script command)" : sony_slots > 0 ? "numbers (Sony trophy id)" : "numbers";
        for (u32 v = 0; v < nbits; ++v) {
            char b[24];
            std::snprintf(b, sizeof(b), sony_slots > 0 ? "TROPHY_%u" : "ACHIEVEMENT_%u", v);
            r.achievements.push_back(Achievement{b, static_cast<s64>(v), "", "", false});
        }
    }
    r.log.push_back("hooked " + std::to_string(fit) + " function(s), " + std::to_string(r.achievements.size()) + " achievements; counter at main+" +
                    hexOf(r.counter) + ", bits at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

} // namespace hook
