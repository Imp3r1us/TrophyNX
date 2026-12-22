// Events files and recording: hooks on functions the player picked, for ports that dropped their unlock calls.
#include "hook_internal.h"

namespace hook {

std::vector<u32> eventCaveCode(u64 cave, u64 counter, u64 bits, u32 bit, u32 displaced, u64 back, u64 report) {
    std::vector<u32> c;
    const s64 page = static_cast<s64>((counter & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
    const u32 immlo = static_cast<u32>(page) & 3, immhi = (static_cast<u32>(page) >> 2) & 0x7FFFF;
    const u32 byte = static_cast<u32>(bits - counter) + bit / 8;   // < 4096
    const u32 immr = (32 - bit % 8) % 32;                           // orr #(1 << bit%8): one 1, rotated
    c.push_back(0x90000000u | (immlo << 29) | (immhi << 5) | 9);                          // adrp x9, counter
    c.push_back(0x91000000u | (static_cast<u32>(counter & 0xFFF) << 10) | (9 << 5) | 9);  // add  x9, x9, :lo12:counter
    c.push_back(0xB9400000u | (9 << 5) | 10);                                            // ldr  w10, [x9]
    c.push_back(0x11000000u | (1 << 10) | (10 << 5) | 10);                               // add  w10, w10, #1
    c.push_back(0xB9000000u | (9 << 5) | 10);                                            // str  w10, [x9]
    c.push_back(0x39400000u | (byte << 10) | (9 << 5) | 11);                             // ldrb w11, [x9, #byte]
    if (report) c.push_back(0x72000000u | (immr << 16) | (11 << 5) | 31);                // tst  w11, #bit
    c.push_back(0x32000000u | (immr << 16) | (11 << 5) | 11);                            // orr  w11, w11, #bit
    c.push_back(0x39000000u | (byte << 10) | (9 << 5) | 11);                             // strb w11, [x9, #byte]
    appendReport(c, cave, report, byte, static_cast<s32>(1u << (bit % 8)));
    appendMoved(c, cave, displaced, back - 4, back);                                 // the moved instruction, b back
    return c;
}

std::string recordedNote(u64 address, const std::string& build) { return "@main+" + hexOf(address) + " " + build.substr(0, 16); }

bool parseEvents(const std::string& text, std::vector<EventSpec>& out, std::string& why) {
    out.clear();
    auto trim = [](std::string s) {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
        size_t b = 0;
        while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
        return s.substr(b);
    };
    size_t at = 0;
    int line_no = 0;
    while (at < text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = trim(text.substr(at, nl - at));
        at = nl + 1;
        ++line_no;
        if (line.empty() || line[0] == '#') continue;
        const size_t p1 = line.find('|');
        if (p1 == std::string::npos) {
            why = "line " + std::to_string(line_no) + ": expected \"id | function\"";
            return false;
        }
        const size_t p2 = line.find('|', p1 + 1);
        EventSpec e;
        e.id = trim(line.substr(0, p1));
        e.function = trim(line.substr(p1 + 1, p2 == std::string::npos ? std::string::npos : p2 - p1 - 1));
        if (p2 != std::string::npos) e.note = trim(line.substr(p2 + 1));
        const size_t mark = e.note.rfind("@main+0x");
        if (mark != std::string::npos) {
            char* end = nullptr;
            e.recorded_at = std::strtoull(e.note.c_str() + mark + 8, &end, 16);
            e.recorded_build = trim(end);
        }
        if (e.id.empty() || e.function.empty()) {
            why = "line " + std::to_string(line_no) + ": empty id or function";
            return false;
        }
        out.push_back(e);
    }
    if (out.empty()) why = "no events in the file";
    return !out.empty();
}

// Unity: "Class.Method" or "Namespace.Class.Method" (an optional "/N" picks among overloads by parameter count),
// to its code through il2cpp's method pointers. 0 with a reason when it's missing, ambiguous or has no own code.
static u64 unityMethodCode(const Image& img, const il2cpp::Metadata& md, const std::string& spec, std::string& reason) {
    std::string name = spec;
    int want_params = -1;
    const size_t slash = name.rfind('/');
    if (slash != std::string::npos && slash + 1 < name.size() &&
        name.find_first_not_of("0123456789", slash + 1) == std::string::npos) {
        want_params = std::atoi(name.c_str() + slash + 1);
        name.resize(slash);
    }
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0) {
        reason = "not Class.Method";
        return 0;
    }
    const std::string type = name.substr(0, dot), method = name.substr(dot + 1);
    std::vector<il2cpp::MethodDef> found;
    for (size_t i = 0; i < md.methodCount(); ++i) {
        const il2cpp::MethodDef m = md.method(i);
        if (m.name != method || (want_params >= 0 && m.param_count != static_cast<u32>(want_params))) continue;
        const il2cpp::TypeDef t = md.type(static_cast<size_t>(m.declaring_type));
        if (t.name == type || t.full() == type) found.push_back(m);
    }
    if (found.empty()) {
        reason = "no such method in global-metadata.dat";
        return 0;
    }
    if (found.size() > 1) {
        reason = std::to_string(found.size()) + " methods match (add /N, N = its parameter count)";
        return 0;
    }
    return unityCodeOf(img, md, found[0], reason);
}

// A method's code, from its row in its image's method pointer table (or the old global table).
u64 unityCodeOf(const Image& img, const il2cpp::Metadata& md, const il2cpp::MethodDef& m, std::string& reason) {
    Module mod;
    u64 slot;
    if (md.methodIndexUsable()) {
        s32 top = -1;
        for (size_t i = 0; i < md.methodCount(); ++i) top = std::max(top, md.method(i).method_index);
        if (!findGlobalTable(img, static_cast<u32>(top + 1), mod) || m.method_index < 0 ||
            static_cast<u32>(m.method_index) >= mod.count) {
            reason = "no method pointer for it";
            return 0;
        }
        slot = static_cast<u32>(m.method_index);
    } else {
        const std::string image = md.imageOfType(m.declaring_type);
        const u32 row = m.token & 0xFFFFFF;
        if (!findModule(img, image, mod) || row == 0 || row > mod.count) {
            reason = "no method table for " + image;
            return 0;
        }
        slot = row - 1;
    }
    const u64 addr = img.rd64(mod.pointers + slot * 8);
    if (addr < img.text_off || addr >= img.text_off + img.text_size) {
        reason = "no code on Switch";
        return 0;
    }
    size_t shared = 0;
    for (u32 k = 0; k < mod.count; ++k) shared += img.rd64(mod.pointers + k * 8ull) == addr;
    if (shared > 1) {
        reason = "its code is shared with " + std::to_string(shared - 1) + " other method(s)";
        return 0;
    }
    return addr;
}

Result makeEvents(const std::string& main_nso, const std::vector<EventSpec>& events, const std::vector<u8>& metadata) {
    Result r;
    r.engine = "events";
    Image img;
    if (!loadImage(main_nso, img, r.why)) return r;
    buildId(img, r);
    const std::vector<GmFunc> table = gmTable(img);
    if (!table.empty()) r.log.push_back("GameMaker: " + std::to_string(table.size()) + " named scripts and events in main");
    const u64 text_end = img.text_off + img.text_size;
    // Unreal: every UFUNCTION's {name, exec thunk} pair (FNameNativePtrPair); the thunk runs whenever Blueprints
    // (or the game's own script VM) call the function.
    std::vector<std::pair<std::string, u64>> ue;
    {
        std::vector<u64> slots;
        for (const auto& x : img.relative) slots.push_back(x.first);
        std::sort(slots.begin(), slots.end());
        for (const auto& x : img.relative) {
            if ((x.first & 7) || x.second < img.ro_off || x.second >= img.ro_off + img.ro_size) continue;
            if (!std::binary_search(slots.begin(), slots.end(), x.first + 8)) continue;
            const u64 code = img.rd64(x.first + 8);
            if (code < img.text_off || code >= text_end || !readsX1(img, code)) continue;
            bool wanted = false;
            const std::string name = cstrAt(img, x.second, 160);
            for (const auto& e : events) wanted |= e.function == name;
            if (wanted) ue.push_back({name, code});
        }
    }

    il2cpp::Metadata md;
    bool unity = false;
    if (!metadata.empty()) {
        std::string mwhy;
        unity = md.load(metadata, mwhy);
        r.log.push_back(unity ? "Unity: global-metadata.dat v" + std::to_string(md.version()) + ", " +
                                    std::to_string(md.methodCount()) + " methods"
                              : "Unity: global-metadata.dat not read: " + mwhy);
    }

    std::vector<Target> targets;
    std::vector<u32> bit_of;
    std::multimap<std::string, u64> named;   // native symbols and C# port methods, by full name
    bool named_ready = false;
    for (size_t i = 0; i < events.size(); ++i) {
        const EventSpec& e = events[i];
        u64 code = 0;
        std::string how;
        if (e.recorded_build.size() == 16 && r.build_id_full.compare(0, 16, e.recorded_build) == 0 &&
            e.recorded_at >= img.text_off && e.recorded_at < text_end && !(e.recorded_at & 3)) {
            code = e.recorded_at;
            how = "recorded here in this build";
        }
        if (!code && unity && e.function.find('.') != std::string::npos && e.function.rfind("main+", 0) != 0) {
            std::string reason;
            code = unityMethodCode(img, md, e.function, reason);
            if (!code) {
                r.log.push_back("  " + e.id + ": " + e.function + ": " + reason);
                continue;
            }
            how = "Unity method";
        }
        // "main+0x1234" / "0x1234": any function of any game, by its offset in main (found by recording,
        // a disassembler or a symbol map).
        std::string f = e.function;
        if (f.rfind("main+", 0) == 0) f = f.substr(5);
        if (!code && f.size() > 2 && f[0] == '0' && (f[1] == 'x' || f[1] == 'X') &&
            f.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos) {
            code = std::strtoull(f.c_str() + 2, nullptr, 16);
            how = "offset";
            if (code < img.text_off || code >= text_end || (code & 3)) {
                r.log.push_back("  " + e.id + ": " + e.function + " isn't code in main");
                continue;
            }
        }
        for (const auto& t : table) {
            if (!code && t.name == e.function) {
                code = t.code;
                how = "GameMaker";
            }
        }
        std::vector<u64> thunks;
        for (const auto& u : ue) {
            if (u.first == e.function && std::find(thunks.begin(), thunks.end(), u.second) == thunks.end()) thunks.push_back(u.second);
        }
        if (!code && thunks.size() == 1) {
            code = thunks[0];
            how = "Unreal exec thunk";
        } else if (!code && thunks.size() > 1) {
            r.log.push_back("  " + e.id + ": " + std::to_string(thunks.size()) + " Unreal functions are named " + e.function +
                            " (give its offset: main+0x...)");
            continue;
        }
        if (!code) {
            // The names recording shows for native games and C# ports: native symbols (Scope::Name, demangled)
            // and the C# runtime's method names. Read once, when a line needs them.
            if (!named_ready) {
                named_ready = true;
                for (u64 o = img.dynsym; img.dynsym_size && o + 24 <= img.dynsym + img.dynsym_size; o += 24) {
                    const u32 nm = img.rd32(o);
                    const u8 info = img.mem.size() > o + 4 ? img.mem[o + 4] : 0;
                    const u64 value = img.rd64(o + 8);
                    if ((info & 0xF) != 2 || value <= img.text_off || value >= text_end || nm >= img.dynstr_size) continue;
                    NativeName n;
                    if (demangleFirst(cstrAt(img, img.dynstr + nm, 512), n)) {
                        named.emplace(n.scope.empty() ? n.name : n.scope + "::" + n.name, value);
                    }
                }
                for (const auto& m : managedMethodNames(img)) named.emplace(m.second, m.first);
            }
            std::vector<u64> found;
            for (auto it = named.lower_bound(e.function); it != named.end() && it->first == e.function; ++it) {
                if (std::find(found.begin(), found.end(), it->second) == found.end()) found.push_back(it->second);
            }
            if (found.size() == 1) {
                code = found[0];
                how = "named function";
            } else if (found.size() > 1) {
                r.log.push_back("  " + e.id + ": " + std::to_string(found.size()) + " functions are named " + e.function +
                                " (give its offset: main+0x...)");
                continue;
            }
        }
        if (!code) {
            r.log.push_back("  " + e.id + ": " + e.function +
                            " isn't a GameMaker script, an Unreal, Unity, C# or native function name, or an offset in main");
            continue;
        }
        r.log.push_back("  " + e.id + ": " + e.function + " at " + hexOf(code) + " (" + how + ")");
        const u32 first = img.rd32(code);
        if (!movable(first)) {
            r.log.push_back("  " + e.id + ": " + e.function + " starts with a PC-relative instruction");
            continue;
        }
        Target t;
        t.method = e.function;
        t.address = code;
        t.first_instruction = first;
        targets.push_back(t);
        bit_of.push_back(static_cast<u32>(i));
        r.achievements.push_back(Achievement{e.id, static_cast<s64>(i), std::string(), std::string(), false});
    }
    if (targets.empty()) {
        r.why = "none of the events file's functions can be hooked (see the log)";
        return r;
    }
    // Memory: counter + one bit per line of the events file.
    {
        const RamPlan ram = planRam(img.end, img.mapped, false, events.size());
        r.counter = ram.counter;
        r.bits = ram.bits;
        if (!ram.note.empty()) r.log.push_back(ram.note);
    }
    if (!ramCheck(r, img.mapped, events.size(), false) || events.size() > 8 * 4000) {
        r.why = "no free memory after .bss for the bit array";
        return r;
    }
    const std::vector<Region> regions = codeRegions(img, table, targets.size() * 40, r.log);
    size_t fit = 0;
    placeHooks(r, targets, regions, [&](size_t i, u64 cave, u64 report) {
        return eventCaveCode(cave, r.counter, r.bits, bit_of[i], targets[i].first_instruction, targets[i].address + 4, report);
    }, fit);
    if (fit < targets.size()) {
        r.why = "no room for the hook code (" + std::to_string(fit) + " of " + std::to_string(targets.size()) +
                " fit): no free space after .text and not enough unused old scripts";
        return r;
    }
    r.enum_name = table.empty() ? "events" : "GameMaker events";
    r.log.push_back("hooked " + std::to_string(r.hooks.size()) + " event(s); counter at main+" + hexOf(r.counter) +
                    ", bits at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

std::vector<u32> recordCaveCode(u64 cave, u64 slot, u32 displaced, u64 back) {
    std::vector<u32> c;
    const s64 page = static_cast<s64>((slot & ~0xFFFull) - (cave & ~0xFFFull)) >> 12;
    const u32 immlo = static_cast<u32>(page) & 3, immhi = (static_cast<u32>(page) >> 2) & 0x7FFFF;
    const u32 lo = static_cast<u32>(slot & 0xFFF);
    c.push_back(0x90000000u | (immlo << 29) | (immhi << 5) | 9);   // adrp x9, slot
    c.push_back(0x39400000u | (lo << 10) | (9 << 5) | 10);         // ldrb w10, [x9, #:lo12:slot]
    c.push_back(0x11000000u | (1 << 10) | (10 << 5) | 10);         // add  w10, w10, #1
    c.push_back(0x39000000u | (lo << 10) | (9 << 5) | 10);         // strb w10, [x9, #:lo12:slot]
    appendMoved(c, cave, displaced, back - 4, back);                                 // the moved instruction, b back
    return c;
}

// Names that sound like a moment worth an achievement (for recording outside GameMaker).
int eventScore(const std::string& name) {
    const std::string l = lower(name);
    // Strong words name a moment worth an achievement; weak ones often name engine chores (Kill a sprite, Clear a
    // cache, Finish a load), so they only order names that have nothing better.
    static const char* const strong[] = {"achiev", "troph", "complete", "defeat", "victory", "boss",
                                         "collect", "reward", "ending", "credits", "chapter", "quest", "mission",
                                         "levelup", "level_up", "rankup", "discover", "rescue", "secret", "milestone",
                                         "progress", "challenge", "medal", "badge"};
    static const char* const weak[] = {"unlock", "finish", "kill", "win", "score", "stage", "perfect", "death", "die",
                                       "obtain", "acquire", "pickup", "craft", "purchase", "buy", "solve", "record"};
    static const char* const not_words[] = {"update", "tick", "draw", "render", "get_", "set_", "<", "ctor", "debug",
                                            "editor", "test", "serializ", "tostring", "equals", "hash", "compare",
                                            "dispose", "finalize", "invoke", "callback", "anim", "sound", "audio",
                                            "ui", "button", "hover", "tooltip", "cheat", "isunlocked", "iscomplete",
                                            "sublock", "cache", "cursor", "buffer", "thread", "request", "emitter",
                                            "sprite", "particle", "fade", "garbage", "texture", "shader", "mesh", "mouse",
                                            "notification", "client", "server", "voice", "permission", "physics",
                                            "montage", "input", "resources", "renderer", "vertex", "index", "kernel",
                                            "archive", "drive", "uuid", "lockmanager", "gamelocks", "controls"};
    for (const char* w : not_words) {
        if (contains(l, w)) return 0;
    }
    // Questions, also behind a Blueprint / Unreal prefix (BPF_IsUnlocked, K2_GetReward).
    std::string q = l;
    for (const char* pre : {"bpf_", "bpe_", "bp_", "k2_", "ue_"}) {
        if (q.rfind(pre, 0) == 0) q = q.substr(std::strlen(pre));
    }
    for (const char* pre : {"is", "has", "can", "get", "should", "was", "query", "check"}) {
        const size_t n = std::strlen(pre);
        const size_t at = l.size() - q.size() + n;   // the next character in the name
        if (q.rfind(pre, 0) == 0 && (at >= name.size() || !(name[at] >= 'a' && name[at] <= 'z'))) return 0;
    }
    // A word starts a word of the name (CamelCase, _ or ::): "Ending" in OnEnding, not in OnBlendingOut / Pending.
    // All-lowercase names have no word starts to check.
    bool camel = false;
    for (char ch : name) camel = camel || (ch >= 'A' && ch <= 'Z');
    // Short words must also end a word (Quest, Quests, not Question; Boss, Bosses), stems may go on (Achievement).
    static const char* const whole[] = {"quest", "win", "die", "buy", "boss", "ending", "score", "stage", "kill", "death",
                                        "medal", "badge", "reward", "credits"};
    auto ends = [&](size_t at) {
        auto lower_at = [&](size_t i) { return i < name.size() && name[i] >= 'a' && name[i] <= 'z'; };
        if (!lower_at(at)) return true;
        for (const char* tail : {"s", "es", "ed", "ing"}) {
            const size_t n = std::strlen(tail);
            if (l.compare(at, n, tail) == 0 && !lower_at(at + n)) return true;
        }
        return false;
    };
    auto has = [&](const char* w) {
        bool must_end = false;
        for (const char* x : whole) must_end = must_end || std::strcmp(x, w) == 0;
        for (size_t at = l.find(w); at != std::string::npos; at = l.find(w, at + 1)) {
            const char before = at ? name[at - 1] : '_';
            const bool starts = !camel || (name[at] >= 'A' && name[at] <= 'Z') ||
                                !((before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z'));
            if (starts && (!must_end || !camel || ends(at + std::strlen(w)))) return true;
        }
        return false;
    };
    int score = 0;
    for (const char* w : strong) score += has(w) ? 3 : 0;
    for (const char* w : weak) score += has(w) ? 1 : 0;
    return score;
}

// Library code that never holds a game's achievements (scopes / prefixes of native symbols).
bool libraryScope(const std::string& scope) {
    const std::string l = lower(scope);
    for (const char* w : {"fmod", "wwise", "ak::", "havok", "hk", "physx", "px", "bink", "std::", "nn::", "sce", "rapidjson",
                          "lua", "curl", "ssl", "imgui", "box2d", "bullet", "freetype", "png", "zlib", "visibility", "bsp",
                          "navmesh", "resource", "particle", "sprite", "thread", "errorstack", "allocator", "memory",
                          "ot::", "hb_", "icu", "eadp", "blaze", "eastl", "oodle", "crypto", "steam", "epic", "eos",
                          "mono", "il2cpp", "spine", "fbx", "json", "xml", "http", "socket", "net::", "cak", "ionic", "zip",
                          "newtonsoft", "sirenix", "dotween", "rewired", "fmodunity", "cinemachine", "tmpro", "pathfinding",
                          "microsoft", "system."}) {
        if (l.rfind(w, 0) == 0 || contains(l, (std::string("::") + w).c_str())) return true;
    }
    return false;
}

// Unity / Unreal recording: methods and UFUNCTIONs named like events, best first, one u8 counter each.
// A name whose function returns something, or that the runtime calls by itself: never spare room.
bool unsafeToEmpty(const std::string& method) {
    const std::string l = lower(method);
    for (const char* p : {"get", "is", "has", "try", "can", "should", "find", "to", "create", "make", "load", "check",
                          "parse", "compute", "calc", "count", "<"}) {
        if (l.rfind(p, 0) == 0) return true;
    }
    if (method.size() > 2 && l.compare(0, 2, "on") == 0 && method[2] >= 'A' && method[2] <= 'Z') return true;   // messages
    for (const char* w : {"ctor", "tostring", "equals", "hashcode", "compare", "invoke", "operator", "clone", "dispose",
                          "finalize", "awake", "start", "onenable", "ondisable", "update", "ongui", "ondestroy", "internal",
                          "callback", "handler"}) {
        if (contains(l, w)) return true;
    }
    return false;
}

static void recordTargets(const Image& img, const std::vector<u8>& metadata, std::vector<Target>& targets, std::string& what,
                          std::vector<std::string>& log, std::map<u64, SpareName>& names) {
    std::vector<std::pair<int, Target>> scored;
    const u64 text_end = img.text_off + img.text_size;
    il2cpp::Metadata md;
    std::string mwhy;
    if (!metadata.empty() && md.load(metadata, mwhy)) {
        what = "Unity methods";
        Module global;
        const bool by_index = md.methodIndexUsable();
        if (by_index) {
            s32 top = -1;
            for (size_t i = 0; i < md.methodCount(); ++i) top = std::max(top, md.method(i).method_index);
            if (!findGlobalTable(img, static_cast<u32>(top + 1), global)) return;
        }
        std::map<std::string, Module> modules;
        std::map<u64, u32> uses;   // code address -> methods sharing it
        auto moduleOf = [&](const std::string& image) -> const Module& {
            auto it = modules.find(image);
            if (it == modules.end()) {
                Module m;
                findModule(img, image, m);
                for (u32 k = 0; k < m.count; ++k) ++uses[img.rd64(m.pointers + k * 8ull)];
                it = modules.emplace(image, m).first;
            }
            return it->second;
        };
        if (by_index) {
            for (u32 k = 0; k < global.count; ++k) ++uses[img.rd64(global.pointers + k * 8ull)];
        }
        for (size_t i = 0; i < md.methodCount(); ++i) {
            const il2cpp::MethodDef m = md.method(i);
            if ((m.flags & 0x400) || m.declaring_type < 0) continue;   // abstract
            const int score = eventScore(m.name);
            const il2cpp::TypeDef t = md.type(static_cast<size_t>(m.declaring_type));
            const std::string tf = t.full();
            const bool engine = tf.rfind("UnityEngine.", 0) == 0 || tf.rfind("Unity.", 0) == 0 || tf.rfind("System.", 0) == 0;
            const bool spare = (spareWord(t.name) || spareWord(m.name)) && !(m.flags & 0x40) && !engine &&
                               !unsafeToEmpty(m.name);   // not virtual, not called by the engine, returns nothing
            if (spare) {   // room for hook code (codeRegions), when nothing calls it
                u64 at = 0;
                if (by_index) {
                    if (m.method_index >= 0 && static_cast<u32>(m.method_index) < global.count) at = img.rd64(global.pointers + m.method_index * 8ull);
                } else {
                    const Module& mod = moduleOf(md.imageOfType(m.declaring_type));
                    const u32 row = m.token & 0xFFFFFF;
                    if (row && row <= mod.count) at = img.rd64(mod.pointers + (row - 1) * 8ull);
                }
                if (at && uses[at] == 1) names.emplace(at, SpareName{t.full() + "." + m.name, 1});
            }
            if (!score) continue;
            if (libraryScope(t.full()) || libraryScope(m.name)) continue;
            if (eventScore(t.name) == 0 && (contains(lower(t.name), "ui") || t.name.find('<') != std::string::npos)) continue;
            const std::string image = md.imageOfType(m.declaring_type);
            if (image.rfind("Unity", 0) == 0 || image.rfind("System", 0) == 0 || image.rfind("mscorlib", 0) == 0 ||
                image.rfind("Mono", 0) == 0 || image.rfind("DOTween", 0) == 0) continue;   // engine and libraries
            u64 addr = 0;
            if (by_index) {
                if (m.method_index >= 0 && static_cast<u32>(m.method_index) < global.count) addr = img.rd64(global.pointers + m.method_index * 8ull);
            } else {
                const Module& mod = moduleOf(image);
                const u32 row = m.token & 0xFFFFFF;
                if (row && row <= mod.count) addr = img.rd64(mod.pointers + (row - 1) * 8ull);
            }
            if (addr < img.text_off || addr >= text_end || uses[addr] > 1 || !movable(img.rd32(addr))) continue;
            Target tg;
            tg.method = t.full() + "." + m.name;
            tg.address = addr;
            tg.first_instruction = img.rd32(addr);
            scored.push_back({score, tg});
        }
    } else {
        // Unreal: UFUNCTION exec thunks ({name, thunk} pairs whose thunk reads its Stack).
        what = "Unreal functions";
        std::vector<u64> slots;
        for (const auto& x : img.relative) slots.push_back(x.first);
        std::sort(slots.begin(), slots.end());
        for (const auto& x : img.relative) {
            if ((x.first & 7) || x.second < img.ro_off || x.second >= img.ro_off + img.ro_size) continue;
            if (!std::binary_search(slots.begin(), slots.end(), x.first + 8)) continue;
            const u64 code = img.rd64(x.first + 8);
            if (code < img.text_off || code >= text_end) continue;
            const std::string name = cstrAt(img, x.second, 120);
            bool ident = name.size() >= 4;
            for (char ch : name) ident = ident && identChar(ch);
            if (!ident) continue;   // (Unreal functions never give room: Blueprints call them by name)
            const int score = eventScore(name);
            if (!score || !readsX1(img, code) || !movable(img.rd32(code))) continue;
            Target tg;
            tg.method = name;
            tg.address = code;
            tg.first_instruction = img.rd32(code);
            scored.push_back({score, tg});
        }
    }
    if (scored.empty() && metadata.empty()) {
        // C# ports without metadata (MonoGame BRUTE): the runtime's method table names the methods.
        const std::map<u64, std::string> managed = managedMethodNames(img);
        for (const auto& m : managed) {
            if (spareWord(m.second) && !unsafeToEmpty(m.second)) names.emplace(m.first, SpareName{m.second, 0});
        }
        for (const auto& m : managed) {
            const int score = eventScore(m.second);
            if (!score || libraryScope(m.second) || m.first < img.text_off || m.first >= text_end || !movable(img.rd32(m.first))) continue;
            Target tg;
            tg.method = m.second;
            tg.address = m.first;
            tg.first_instruction = img.rd32(m.first);
            scored.push_back({score, tg});
        }
        if (!scored.empty()) what = "C# methods";
    }
    if (scored.empty() && metadata.empty()) {
        // Native games that ship their symbols (C++ ports often export every function): functions whose names
        // sound like events (Mission::Complete, Player::DefeatBoss...), when something calls them.
        what = "native functions";
        std::unordered_set<u64> called;   // bl targets
        for (u64 a = img.text_off; a + 4 <= text_end; a += 4) {
            const u32 w = img.rd32(a);
            if ((w & 0xFC000000u) == 0x94000000u) called.insert(a + static_cast<u64>(branchOffset(w)));
        }
        for (u64 o = img.dynsym; img.dynsym_size && o + 24 <= img.dynsym + img.dynsym_size; o += 24) {
            const u32 name = img.rd32(o);
            const u8 info = img.mem.size() > o + 4 ? img.mem[o + 4] : 0;
            const u64 value = img.rd64(o + 8);
            if ((info & 0xF) != 2 || value <= img.text_off || value >= text_end || name >= img.dynstr_size) continue;
            NativeName n;
            if (!demangleFirst(cstrAt(img, img.dynstr + name, 512), n)) continue;
            const std::string full = n.scope.empty() ? n.name : n.scope + "::" + n.name;
            if (spareWord(full) && !unsafeToEmpty(n.name)) names.emplace(value, SpareName{full, 0});
            const std::string ls = lower(n.scope);
            if (libraryScope(n.scope) || libraryScope(n.name) || contains(ls, "screen") || contains(ls, "menu") ||
                contains(ls, "hud") || contains(ls, "widget") || contains(ls, "debug")) continue;
            int score = eventScore(n.name);
            if (score && !n.scope.empty() && eventScore(n.scope + "_" + n.name) == 0) score = 0;   // Renderer::Texture::Unlock
            if (score) score += eventScore(n.scope) / 3;   // ChallengeManager::Complete over Swoosh::Complete
            if (!score) continue;
            if (!movable(img.rd32(value)) || !called.count(value)) continue;
            Target tg;
            tg.method = full;
            tg.address = value;
            tg.first_instruction = img.rd32(value);
            scored.push_back({score, tg});
        }
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& sc : scored) {
        if (std::none_of(targets.begin(), targets.end(), [&](const Target& t) { return t.address == sc.second.address; })) {
            targets.push_back(sc.second);
        }
    }
    log.push_back(what + ": " + std::to_string(targets.size()) + " named like events");
}

bool spareRoom(const Image& img, const std::vector<u8>& metadata, u64 need, u64& lo, u64& hi, u64& dead,
                      std::vector<std::string>& log) {
    std::vector<Target> targets;
    std::string what;
    std::vector<std::string> quiet;
    std::map<u64, SpareName> names;
    recordTargets(img, metadata, targets, what, quiet, names);
    if (names.empty()) return false;
    std::vector<std::string> found;
    const std::vector<Region> regions = codeRegions(img, std::vector<GmFunc>(), need + 0x100000, found, &names);
    size_t best = regions.size();
    for (size_t k = 0; k < regions.size(); ++k) {
        if (regions[k].dead && (best == regions.size() || regions[k].hi - regions[k].lo > regions[best].hi - regions[best].lo)) best = k;
    }
    if (best == regions.size()) return false;
    lo = (regions[best].lo + 15) & ~15ull;
    hi = regions[best].hi;
    dead = regions[best].dead;
    for (const auto& f : found) {
        if (f.find(hexOf(hi - regions[best].dead)) != std::string::npos) {
            log.push_back("hook " + f);
            break;
        }
    }
    return lo < hi;
}

Result makeRecord(const std::string& main_nso, const std::vector<u8>& metadata) {
    Result r;
    r.engine = "record";
    Image img;
    if (!loadImage(main_nso, img, r.why)) return r;
    buildId(img, r);
    const std::vector<GmFunc> table = gmTable(img);
    if (table.empty()) {
        std::vector<Target> targets;
        std::string what;
        std::map<u64, SpareName> names;   // named functions that may give room for hook code (debug ones)
        recordTargets(img, metadata, targets, what, r.log, names);
        r.bits = (img.end + 15) & ~15ull;
        r.counter = r.bits;
        const size_t room = img.mapped > r.bits ? static_cast<size_t>(img.mapped - r.bits) : 0;
        if (targets.size() > room) {
            r.log.push_back("memory after .bss for " + std::to_string(room) + " of " + std::to_string(targets.size()) +
                            " run counters (the most telling names)");
            targets.resize(room);
        }
        if (targets.empty()) {
            r.why = "nothing to record (no " + what + " named like events) or no free memory after .bss";
            return r;
        }
        const std::vector<Region> regions = codeRegions(img, table, targets.size() * 24, r.log, &names);
        size_t fit = 0;
        if (!placeHooks(r, targets, regions, [&](size_t i, u64 cave, u64) {
                return recordCaveCode(cave, r.bits + i, targets[i].first_instruction, targets[i].address + 4);
            }, fit, false)) {
            r.why = "no free space after .text for the hook code";
            return r;
        }
        if (fit < targets.size()) {
            r.log.push_back("code room after .text for " + std::to_string(fit) + " of " + std::to_string(targets.size()) +
                            " (the most telling names)");
        }
        r.record = true;
        r.enum_name = what + " recording";
        r.log.push_back("recording " + std::to_string(r.hooks.size()) + " functions; u8 run counters at main+" + hexOf(r.bits));
        r.ok = true;
        return r;
    }
    // Events that run now and then, most telling first; not Step / Draw (every frame), PreCreate, room codes.
    static const char* const kinds[] = {"_Other_", "_Destroy_", "_CleanUp_", "_Alarm_", "_KeyPress_", "_KeyRelease_",
                                        "_Mouse_", "_Collision_", "_Trigger_", "gml_Script_", "_Create_"};
    std::vector<Target> targets;
    size_t skipped = 0;
    for (const char* kind : kinds) {
        for (const GmFunc& f : table) {
            if (f.name.find(kind) == std::string::npos) continue;
            if (std::string(kind) == "_Create_" && f.name.find("_PreCreate_") != std::string::npos) continue;
            if (std::string(kind) == "gml_Script_" && f.name.rfind("gml_Script_", 0) != 0) continue;
            if (contains(lower(f.name) + "_", "_old_")) continue;   // maybe the code regions
            const u32 first = img.rd32(f.code);
            if (!movable(first)) {
                ++skipped;
                continue;
            }
            bool dup = false;
            for (const Target& t : targets) dup = dup || t.address == f.code;
            if (dup) continue;
            Target t;
            t.method = f.name;
            t.address = f.code;
            t.first_instruction = first;
            targets.push_back(t);
        }
    }
    // Memory: one u8 run counter per hook, after .bss.
    r.bits = (img.end + 15) & ~15ull;
    r.counter = r.bits;
    const size_t room = img.mapped > r.bits ? static_cast<size_t>(img.mapped - r.bits) : 0;
    r.log.push_back("GameMaker: " + std::to_string(table.size()) + " named scripts and events, " +
                    std::to_string(targets.size()) + " to record (" + std::to_string(skipped) +
                    " start with a PC-relative instruction), " + std::to_string(room) + " bytes free after .bss");
    if (targets.size() > room) targets.resize(room);
    if (targets.empty()) {
        r.why = "nothing to record or no free memory after .bss";
        return r;
    }
    const std::vector<Region> regions = codeRegions(img, table, targets.size() * 24, r.log);
    size_t fit = 0;
    if (!placeHooks(r, targets, regions, [&](size_t i, u64 cave, u64) {
            return recordCaveCode(cave, r.bits + i, targets[i].first_instruction, targets[i].address + 4);
        }, fit, false)) {
        r.why = "no free space after .text and no unused old script for the hook code";
        return r;
    }
    if (fit < targets.size()) r.log.push_back("code room for " + std::to_string(fit) + " of " + std::to_string(targets.size()));
    r.record = true;
    r.enum_name = "GameMaker recording";
    r.log.push_back("recording " + std::to_string(r.hooks.size()) + " functions; u8 run counters at main+" + hexOf(r.bits));
    r.ok = true;
    return r;
}

} // namespace hook
