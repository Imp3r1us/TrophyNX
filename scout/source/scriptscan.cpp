#include "scriptscan.h"

#include "analyzer.h"

#include <algorithm>
#include <cstring>

namespace scriptscan {

namespace {

constexpr size_t kMaxSwitches = 40, kMaxFunctions = 40, kMaxIds = 300, kMaxText = 160;

enum class Lang { None, Lua, C, Hash };   // C: // and /* */ comments; Hash: # comments

std::string lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return s;
}

bool endsWith(const std::string& s, const char* suf) {
    const size_t n = std::strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

template <size_t N>
bool oneOf(const std::string& s, const char* const (&list)[N]) {
    for (const char* x : list) {
        if (s == x) return true;
    }
    return false;
}

Lang languageOf(const std::string& lower_path) {
    if (endsWith(lower_path, ".lua")) return Lang::Lua;
    for (const char* e : {".js", ".mjs", ".ts", ".nut", ".as", ".hx"}) {
        if (endsWith(lower_path, e)) return Lang::C;
    }
    for (const char* e : {".rpy", ".rpym", ".py", ".gd", ".rb"}) {
        if (endsWith(lower_path, e)) return Lang::Hash;
    }
    return Lang::None;
}

bool compiledScript(const std::string& l) {
    for (const char* e : {".rpyc", ".rpymc", ".pyc", ".pyo", ".gdc", ".gde", ".luac", ".luajit", ".cnut"}) {
        if (endsWith(l, e)) return true;
    }
    return false;
}

// ------------------------------------------------------------------ tokens: names, strings and signs, no comments

const char* const kNameWords[] = {"name", "id", "tag", "key"};

struct Token {
    char kind;       // 'i' name or number, 's' string (without its quotes), else the sign itself
    u32 at, size;
};

bool nameChar(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c >= 0x80;
}

// The end of a Lua long bracket ([[ ]], [==[ ]==]) that starts at i, or npos when none does.
size_t luaLong(const std::string& t, size_t i) {
    size_t j = i + 1;
    while (j < t.size() && t[j] == '=') ++j;
    if (t[i] != '[' || j >= t.size() || t[j] != '[') return std::string::npos;
    const std::string close = "]" + std::string(j - i - 1, '=') + "]";
    const size_t end = t.find(close, j + 1);
    return end == std::string::npos ? t.size() : end + close.size();
}

std::vector<Token> tokens(const std::string& t, Lang lang) {
    std::vector<Token> out;
    const size_t n = t.size();
    const auto lineEnd = [&](size_t i) { const size_t e = t.find('\n', i); return e == std::string::npos ? n : e; };
    for (size_t i = 0; i < n;) {
        const char c = t[i];
        const char d = i + 1 < n ? t[i + 1] : 0;
        if (static_cast<unsigned char>(c) <= ' ') { ++i; continue; }
        if (lang == Lang::Lua && c == '-' && d == '-') {
            const size_t e = i + 2 < n ? luaLong(t, i + 2) : std::string::npos;
            i = e != std::string::npos ? e : lineEnd(i);
            continue;
        }
        if (lang == Lang::C && c == '/' && d == '/') { i = lineEnd(i); continue; }
        if (lang == Lang::C && c == '/' && d == '*') {
            const size_t e = t.find("*/", i + 2);
            i = e == std::string::npos ? n : e + 2;
            continue;
        }
        if (lang == Lang::Hash && c == '#') { i = lineEnd(i); continue; }
        if (lang == Lang::Lua && c == '[') {
            const size_t e = luaLong(t, i);
            if (e != std::string::npos) { i = e; continue; }
        }
        if (c == '"' || c == '\'' || (c == '`' && lang == Lang::C)) {
            if (lang == Lang::Hash && d == c && i + 2 < n && t[i + 2] == c) {
                const size_t e = t.find(std::string(3, c), i + 3);
                i = e == std::string::npos ? n : e + 3;
                continue;
            }
            size_t j = i + 1;
            while (j < n && t[j] != c && (t[j] != '\n' || c == '`')) j += t[j] == '\\' ? 2 : 1;
            j = std::min(j, n);
            out.push_back({'s', static_cast<u32>(i + 1), static_cast<u32>(j - i - 1)});
            i = j < n && t[j] == c ? j + 1 : j;
            continue;
        }
        if (nameChar(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < n && nameChar(static_cast<unsigned char>(t[j]))) ++j;
            out.push_back({'i', static_cast<u32>(i), static_cast<u32>(j - i)});
            i = j;
            continue;
        }
        out.push_back({c, static_cast<u32>(i), 1});
        ++i;
    }
    return out;
}

// ------------------------------------------------------------------ what names mean

// The words of a name, lower case: "F_NO_ACHIEVEMENTS", "noAchievements" -> no, achievements.
std::vector<std::string> words(const std::string& name) {
    std::vector<std::string> out;
    std::string cur;
    char prev = 0;
    for (char c : name) {
        const bool up = c >= 'A' && c <= 'Z', low = c >= 'a' && c <= 'z';
        if (!up && !low) {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            if (up && prev >= 'a' && prev <= 'z' && !cur.empty()) { out.push_back(cur); cur.clear(); }
            cur.push_back(up ? static_cast<char>(c + 32) : c);
        }
        prev = c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

const char* const kNegative[] = {"no", "disable", "disabled", "disables", "skip", "without", "hide", "block", "off"};
const char* const kPositive[] = {"enable", "enabled", "use", "uses", "support", "supports", "supported", "allow", "allowed", "available", "on"};
const char* const kVerbs[] = {"unlock", "award", "give", "earn", "set", "grant", "activate", "trigger", "complete", "add", "obtain", "receive"};

// 1: true means achievements are on, -1: true means off, 0: not a switch (a game's own state).
int meaning(const std::string& name) {
    const std::string l = lower(name);
    if (!analyzer::achievementWord(l)) return 0;
    const auto w = words(name);
    const auto has = [&](const auto& list) { return std::any_of(w.begin(), w.end(), [&](const std::string& x) { return oneOf(x, list); }); };
    if (has(kNegative) || l.find("disable") != std::string::npos || l.find("noachiev") != std::string::npos || l.find("notroph") != std::string::npos) return -1;
    return has(kPositive) || l.find("enable") != std::string::npos ? 1 : 0;
}

struct File {
    const std::string& path;
    const std::string& text;
    Lang lang;
    std::vector<Token> t;

    std::string str(size_t i) const { return i < t.size() ? text.substr(t[i].at, t[i].size) : std::string(); }
    char kind(size_t i) const { return i < t.size() ? t[i].kind : 0; }
    u32 line(size_t i) const { return 1 + static_cast<u32>(std::count(text.begin(), text.begin() + t[i].at, '\n')); }
};

// true / false / 0 / 1 / !0 / "false" at i. end: the token after it; put: the same with the other value.
bool boolean(const File& f, size_t i, bool& value, size_t& end, std::string& put) {
    if (f.kind(i) == '!' && f.kind(i + 1) == 'i' && (f.str(i + 1) == "0" || f.str(i + 1) == "1")) {   // minified JavaScript
        value = f.str(i + 1) == "0";
        put = value ? "!1" : "!0";
        end = i + 2;
        return true;
    }
    if (f.kind(i) != 'i' && f.kind(i) != 's') return false;
    static const char* const PAIRS[][2] = {{"true", "false"}, {"True", "False"}, {"1", "0"}};
    const std::string s = f.str(i);
    for (const auto& p : PAIRS) {
        if (s != p[0] && s != p[1]) continue;
        if (f.kind(i) == 's' && p[0][0] == '1') return false;
        value = s == p[0];
        put = value ? p[1] : p[0];
        end = i + 1;
        return true;
    }
    return false;
}

// `x = true and y`, `0.5`, `false || z`: not a plain value.
bool goesOn(const File& f, size_t i) {
    const char k = f.kind(i);
    if (k == 'i') { const std::string s = f.str(i); return s == "and" || s == "or" || (s == "if" && f.lang == Lang::Hash); }
    return k && std::strchr(".=&|?+*/<>[(", k) != nullptr;
}

void addSwitch(const File& f, size_t first, size_t value_at, size_t end, const std::string& other, bool off, Finds& out) {
    if (out.switches.size() >= kMaxSwitches) return;
    size_t from = f.t[first].at, to = f.t[end - 1].at + f.t[end - 1].size;
    if (f.kind(first) == 's') --from;
    const size_t value_from = f.t[value_at].at;
    if (to - from > 400) return;
    Switch s;
    s.path = f.path;
    s.line = f.line(first);
    s.find = f.text.substr(from, to - from);
    s.put = f.text.substr(from, value_from - from) + other;
    s.off = off;
    for (size_t p = f.text.find(s.find); p != std::string::npos; p = f.text.find(s.find, p + 1)) ++s.times;
    out.switches.push_back(s);
}

// A name (chain [first, last]) given a plain value: `name = true`, `name: true`, `var name: bool = true`.
void trySwitch(const File& f, size_t first, size_t last, Finds& out) {
    const int m = meaning(f.str(last));
    if (!m) return;
    size_t i = last + 1;
    if (f.kind(i) == '=') {
        ++i;
    } else if (f.kind(i) == ':' && f.kind(i + 1) == '=') {
        i += 2;
    } else if (f.kind(i) == ':' && f.kind(i + 1) == 'i' && f.kind(i + 2) == '=') {
        i += 3;
    } else if (f.kind(i) == ':' && first > 0 && (f.kind(first - 1) == '{' || f.kind(first - 1) == ',')) {   // not a ? b : c
        ++i;
    } else {
        return;
    }
    bool value = false;
    size_t end = 0;
    std::string other;
    if (!boolean(f, i, value, end, other) || goesOn(f, end)) return;
    addSwitch(f, first, i, end, other, value != (m > 0), out);
}

// RPG Maker's js/plugins.js: {"name":"SteamAchievements","status":false,...}
void tryPlugin(const File& f, size_t i, Finds& out) {
    if (f.str(i) != "name" || f.kind(i + 1) != ':' || f.kind(i + 2) != 's' || !analyzer::achievementWord(lower(f.str(i + 2)))) return;
    if (f.kind(i + 3) != ',' || f.str(i + 4) != "status" || f.kind(i + 5) != ':') return;
    bool value = false;
    size_t end = 0;
    std::string other;
    if (boolean(f, i + 6, value, end, other)) addSwitch(f, i, i + 6, end, other, !value, out);
}

// Unreal's AngelScript writes a name as n"MinigamesDone": the string at token i when it's one, else "".
std::string scriptName(const File& f, size_t i) {
    if (f.lang != Lang::C || !i || f.kind(i) != 's' || f.kind(i - 1) != 'i' || f.str(i - 1) != "n" ||
        f.t[i - 1].at + 2 != f.t[i].at) return std::string();   // n and its quote touch
    const std::string s = f.str(i);
    return s == "None" ? std::string() : s;
}

void addId(const std::string& id, Finds& out) {
    if (id.empty() || id.size() > 64 || out.ids.size() >= kMaxIds) return;
    if (std::find(out.ids.begin(), out.ids.end(), id) == out.ids.end()) out.ids.push_back(id);
}

// AchievementName = n"MinigamesDone": a variable that holds an achievement's name, set (or compared) to one.
void tryNamed(const File& f, size_t last, Finds& out) {
    size_t i = last + 1;
    if (f.kind(i) != '=') return;
    while (f.kind(i) == '=') ++i;
    const std::string id = scriptName(f, i + 1);
    if (id.empty()) return;
    auto w = words(f.str(last));
    if (!w.empty() && oneOf(w.back(), kNameWords)) w.pop_back();
    if (!w.empty() && analyzer::achievementWord(w.back())) addId(id, out);
}

// ------------------------------------------------------------------ GDScript: calls that are skipped on Switch

const char* const kConsole[] = {"nintendo", "switch", "nx", "horizon"};
const char* const kStores[] = {"steam", "epic", "eos", "gog", "xbox", "gdk", "uwp", "playstation", "psn", "ps4", "ps5", "google", "apple", "gamecenter", "itch"};

struct Line {
    std::string text;      // without its indentation and comment; empty: nothing on it
    size_t indent = 0;
};

Line lineOf(const std::string& all, size_t from, size_t to) {
    Line l;
    size_t i = from;
    while (i < to && (all[i] == '\t' || all[i] == ' ')) ++i;
    l.indent = i - from;
    char quote = 0;
    size_t end = i;
    for (; end < to; ++end) {
        const char c = all[end];
        if (quote) { if (c == '\\') ++end; else if (c == quote) quote = 0; }
        else if (c == '"' || c == '\'') quote = c;
        else if (c == '#') break;
    }
    end = std::min(end, to);
    while (end > i && static_cast<unsigned char>(all[end - 1]) <= ' ') --end;
    l.text = all.substr(i, end - i);
    return l;
}

bool starts(const std::string& s, const char* with) { return s.compare(0, std::strlen(with), with) == 0; }

// "if a.b:" -> "a.b", and what follows on the line ("return") in `then`. Empty: not an if.
std::string condition(const std::string& l, std::string* then = nullptr) {
    if (!starts(l, "if ") && !starts(l, "if(")) return std::string();
    const size_t colon = l.find(':');
    if (colon == std::string::npos) return std::string();
    if (then) {
        const size_t at = l.find_first_not_of(' ', colon + 1);
        *then = at == std::string::npos ? std::string() : l.substr(at);
    }
    std::string c = l.substr(2, colon - 2);
    while (!c.empty() && (c[0] == ' ' || c[0] == '(')) c.erase(0, 1);
    while (!c.empty() && (c.back() == ' ' || c.back() == ')')) c.pop_back();
    return c;
}

// The condition is just "this is a Switch" (1) or "this isn't" (-1); 0: something else, or more than that.
int onSwitch(const std::string& cond) {
    if (cond.find(" and ") != std::string::npos || cond.find(" or ") != std::string::npos || cond.find("&&") != std::string::npos ||
        cond.find("||") != std::string::npos || cond.find('=') != std::string::npos) return 0;
    const bool no = starts(cond, "not ") || starts(cond, "!");
    const auto w = words(cond);
    return std::any_of(w.begin(), w.end(), [](const std::string& x) { return oneOf(x, kConsole); }) ? (no ? -1 : 1) : 0;
}

// Is the call on line `at` (from 0) of a GDScript file skipped on Switch? The line that skips it, from 1; 0: no.
size_t skippedOnSwitch(const std::vector<Line>& all, size_t at) {
    size_t indent = all[at].indent, first = at;
    std::vector<std::string> needed;   // the conditions around the call
    for (size_t i = at; i-- > 0;) {
        const Line& l = all[i];
        if (l.text.empty() || l.indent >= indent) continue;
        first = i;
        indent = l.indent;
        if (starts(l.text, "func ") || starts(l.text, "static func ")) break;
        const std::string c = condition(l.text);
        if (onSwitch(c) < 0) return i + 1;
        if (!c.empty() && c.find(" or ") == std::string::npos && c.find("||") == std::string::npos) needed.push_back(c);
        if (!indent) return 0;
    }
    if (!starts(all[first].text, "func ") && !starts(all[first].text, "static func ")) return 0;
    size_t body = 0;
    for (size_t i = first + 1; i <= at && !body; ++i) {
        if (!all[i].text.empty()) body = all[i].indent;
    }
    for (size_t i = first + 1; i < at; ++i) {
        std::string then;
        if (all[i].text.empty() || all[i].indent != body || onSwitch(condition(all[i].text, &then)) <= 0) continue;
        std::vector<std::pair<std::string, size_t>> block;   // what is always done on Switch
        if (!then.empty()) block.emplace_back(then, i);
        size_t deeper = 0;
        for (size_t k = i + 1; k < at && (all[k].text.empty() || all[k].indent > body); ++k) {
            if (all[k].text.empty()) continue;
            if (!deeper) deeper = all[k].indent;
            if (all[k].indent == deeper) block.emplace_back(all[k].text, k);
        }
        for (const auto& b : block) {
            if (b.first == "return" || starts(b.first, "return ")) return b.second + 1;
            const size_t eq = b.first.find('=');
            if (eq == std::string::npos || eq == 0 || b.first.substr(eq + 1).find_first_not_of(' ') == std::string::npos) continue;
            std::string name = b.first.substr(0, eq), value = b.first.substr(b.first.find_first_not_of(' ', eq + 1));
            while (!name.empty() && name.back() == ' ') name.pop_back();
            if (value != "false" || name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return nameChar(static_cast<unsigned char>(c)); })) continue;
            for (std::string c : needed) {   // "a == true and b": each part must hold
                for (size_t p; !c.empty();) {
                    p = c.find(" and ");
                    std::string part = c.substr(0, p);
                    c = p == std::string::npos ? std::string() : c.substr(p + 5);
                    if (part != name && part != name + " == true") continue;
                    bool again = false;   // given another value before the call
                    for (size_t k = b.second + 1; k < at; ++k) again = again || starts(all[k].text, (name + " =").c_str());
                    if (!again) return b.second + 1;
                }
            }
        }
    }
    return 0;
}

std::string fileName(const std::string& path) { return path.substr(path.find_last_of('/') + 1); }

// `name(` : a function that unlocks an achievement, called or defined.
void tryFunction(const File& f, size_t first, size_t last, Finds& out) {
    const std::string name = f.str(last);
    const std::string owner = last >= first + 2 ? f.str(last - 2) : std::string();
    const bool own_word = analyzer::achievementWord(lower(name));
    if (!own_word && !analyzer::achievementWord(lower(owner))) return;
    const auto w = words(name);
    if (std::none_of(w.begin(), w.end(), [](const std::string& x) { return oneOf(x, kVerbs); })) return;

    bool defined = false;
    size_t args = last + 1;
    if (f.kind(args) == '=' && (f.str(args + 1) == "function" || f.str(args + 1) == "async")) {
        defined = true;
    } else {
        if (f.kind(args) != '(') return;
        const std::string before = first ? f.str(first - 1) : std::string();
        defined = first && f.kind(first - 1) == 'i' && (before == "function" || before == "def" || before == "func");
        for (size_t i = args + 1; !defined && i < args + 24 && i < f.t.size() && f.kind(i) != '('; ++i) {   // a class's method: name(id) {
            if (f.kind(i) != ')') continue;
            defined = f.lang == Lang::C && f.kind(i + 1) == '{';
            break;
        }
    }
    const std::string shown = own_word ? name : owner + "." + name;
    auto it = std::find_if(out.functions.begin(), out.functions.end(), [&](const Function& x) { return x.name == shown; });
    if (it == out.functions.end()) {
        if (out.functions.size() >= kMaxFunctions) return;
        out.functions.push_back(Function());
        it = out.functions.end() - 1;
        it->name = shown;
    }
    if (it->where.empty() || (defined && !it->defined)) it->where = f.path + ":" + std::to_string(f.line(first));
    it->defined |= defined;
    if (defined) return;
    ++it->calls;
    if (endsWith(lower(f.path), ".gd")) {
        const auto file = words(fileName(f.path));
        if (std::any_of(file.begin(), file.end(), [](const std::string& x) { return oneOf(x, kStores); }) ||
            starts(lower(fileName(f.path)), "ps4") || starts(lower(fileName(f.path)), "ps5")) {
            ++it->other_calls;
        } else {
            std::vector<Line> lines;
            for (size_t p = 0; p < f.text.size();) {
                const size_t e = std::min(f.text.find('\n', p), f.text.size());
                lines.push_back(lineOf(f.text, p, e));
                p = e + 1;
            }
            if (const size_t skip = skippedOnSwitch(lines, f.line(first) - 1)) {
                ++it->off_calls;
                if (it->off_where.empty()) it->off_where = f.path + ":" + std::to_string(skip);
            }
        }
    }
    if (f.kind(args + 1) == 's') addId(f.str(args + 1), out);
    int depth = 1;   // UnlockAchievement(Player, n"MinigamesDone")
    for (size_t i = args + 1; depth && i < args + 64 && i < f.t.size(); ++i) {
        depth += f.kind(i) == '(' ? 1 : f.kind(i) == ')' ? -1 : 0;
        addId(scriptName(f, i), out);
    }
}

std::string shortText(std::string s) {
    for (char& c : s) {
        if (static_cast<unsigned char>(c) < ' ') c = ' ';
    }
    return s.size() > kMaxText ? s.substr(0, kMaxText) + "..." : s;
}

// Seaven Studio's archive (its Godot ports: Brotato): {u32 version 0x60000, 0, entries, checksum, names' size}, the names, a
// u32, then 28 bytes per entry {flags: 1 = LZO, 4 = folder; checksum, size, name, place in the file, packed size, name's hash}.
void scanHvp(const GameFiles& gf, const RomfsFile& file, const std::function<bool(u64)>& take, u64& total, Finds& out) {
    u32 head[5] = {};
    if (file.size < sizeof(head) || !take(sizeof(head)) || !gf.read(file, 0, head, sizeof(head))) return;
    const u64 table = sizeof(head) + u64(head[4]) + 4, bytes = u64(head[2]) * 28;
    if (head[0] != 0x60000 || head[1] || !head[2] || table + bytes > file.size || head[4] > kMaxFile || bytes > kMaxFile || !take(head[4] + bytes)) {
        ++out.packed;
        return;
    }
    std::string names(head[4], '\0'), packed, text;
    std::vector<u32> entries(size_t(head[2]) * 7);
    if (!gf.read(file, sizeof(head), &names[0], names.size()) || !gf.read(file, table, entries.data(), static_cast<size_t>(bytes))) {
        ++out.skipped;
        return;
    }
    for (size_t i = 0; i < entries.size(); i += 7) {
        const u32 flags = entries[i], size = entries[i + 2], name_at = entries[i + 3], at = entries[i + 4], held = entries[i + 5];
        if ((flags & 4) || name_at >= names.size() || !size) continue;
        const std::string name = names.c_str() + name_at;
        if (compiledScript(lower(name))) { ++out.compiled; continue; }
        if (!endsWith(lower(name), ".gd")) continue;
        if (size > kMaxFile || held > kMaxFile || u64(at) + held > file.size || total + size > kMaxTotal || !take(held)) { ++out.skipped; continue; }
        total += size;
        packed.resize(held);
        if (!held || !gf.read(file, at, &packed[0], held) || ((flags & 1) && !unpackLzo(packed, size, text))) { ++out.skipped; continue; }
        ++out.files;
        scanText(file.path + "/" + name, (flags & 1) ? text : packed, out);
    }
}

// Godot's own pack: "GDPC", u32 format, engine version (3 u32), [2+: u32 flags, u64 files' start], [3+: u64 place of the list],
// 16 u32; the list: u32 files, then {u32 length, path, u64 place, u64 size, MD5, [2+: u32 flags]} (file_access_pack.cpp).
void scanPck(const GameFiles& gf, const RomfsFile& file, const std::function<bool(u64)>& take, u64& total, Finds& out) {
    u64 at = 0;
    std::string buf;   // read in pieces: the list is a few bytes per file
    u64 buf_at = 0;
    bool bad = false;
    const auto get = [&](void* to, size_t n) {
        if (bad || at > file.size || n > file.size - at) { bad = true; std::memset(to, 0, n); return; }
        if (at < buf_at || at + n > buf_at + buf.size()) {
            const size_t piece = static_cast<size_t>(std::min<u64>(file.size - at, std::max<size_t>(n, 64 * 1024)));
            buf.resize(piece);
            buf_at = at;
            if (!take(piece) || !gf.read(file, at, &buf[0], piece)) { bad = true; buf.clear(); std::memset(to, 0, n); return; }
        }
        std::memcpy(to, buf.data() + (at - buf_at), n);
        at += n;
    };
    const auto u32At = [&] { u32 v; get(&v, 4); return v; };
    const auto u64At = [&] { u64 v; get(&v, 8); return v; };
    const u32 magic = u32At(), format = u32At();
    at += 12;
    u32 flags = 0;
    u64 base = 0;
    if (format >= 2) flags = u32At(), base = u64At();
    if (format >= 3) at = u64At();
    else at += 64;
    if (bad || magic != 0x43504447u || format < 1 || format > 4 || (flags & 5)) { ++out.packed; return; }   // encrypted list, or files kept apart
    const u32 files = u32At();
    struct Script { std::string path; u64 at, size; bool locked; };
    std::vector<Script> scripts;
    std::string path;
    for (u32 i = 0; i < files && !bad; ++i) {
        const u32 length = u32At();
        if (!length || length > 4096) { bad = true; break; }
        path.resize(length);
        get(&path[0], length);
        const u64 place = u64At(), size = u64At();
        at += 16;
        const u32 mark = format >= 2 ? u32At() : 0;
        path.resize(std::strlen(path.c_str()));
        if (path.compare(0, 6, "res://") == 0) path.erase(0, 6);
        if (compiledScript(lower(path))) ++out.compiled;
        else if (endsWith(lower(path), ".gd") && !(mark & 2) && size) scripts.push_back({path, base + place, size, (mark & 1) != 0});
    }
    if (bad) { ++out.skipped; return; }
    std::string text;
    for (const Script& s : scripts) {
        if (s.locked) { ++out.compiled; continue; }
        if (s.size > kMaxFile || s.at > file.size || s.size > file.size - s.at || total + s.size > kMaxTotal || !take(s.size)) { ++out.skipped; continue; }
        total += s.size;
        text.resize(static_cast<size_t>(s.size));
        if (!gf.read(file, s.at, &text[0], text.size())) { ++out.skipped; continue; }
        ++out.files;
        scanText(file.path + "/" + s.path, text, out);
    }
}

} // namespace

bool unpackLzo(const std::string& in, size_t size, std::string& out) {
    out.clear();
    out.reserve(size);
    size_t i = 0;
    bool bad = false;
    const auto next = [&]() -> size_t {
        if (i >= in.size()) { bad = true; return 0; }
        return static_cast<unsigned char>(in[i++]);
    };
    const auto copy = [&](size_t n) {   // as it is
        if (n > in.size() - i || n > size - out.size()) { bad = true; return; }
        out.append(in, i, n);
        i += n;
    };
    const auto repeat = [&](size_t back, size_t n) {
        if (back > out.size() || n > size - out.size()) { bad = true; return; }
        for (size_t from = out.size() - back; n--; ++from) out.push_back(out[from]);
    };
    const auto length = [&](size_t n, size_t more) {
        if (n) return n;
        n = more;
        for (size_t b = 0; !bad && (b = next()) == 0;) n += 255;
        return bad ? 0 : n + static_cast<unsigned char>(in[i - 1]);
    };
    size_t state = 0;   // how many plain bytes came last: 4 for a run
    if (!in.empty() && static_cast<unsigned char>(in[0]) > 17) {
        const size_t n = next() - 17;
        copy(n);
        state = std::min<size_t>(n, 4);
    }
    while (!bad) {
        const size_t t = next();
        size_t tail = 0;
        if (bad) break;
        if (t < 16) {
            if (!state) {
                copy(length(t, 15) + 3);
                state = 4;
                continue;
            }
            const size_t h = next();
            if (state == 4) repeat((h << 2) + (t >> 2) + 2049, 3);
            else repeat((h << 2) + (t >> 2) + 1, 2);
            tail = t & 3;
        } else if (t >= 64) {
            const size_t h = next();
            repeat((h << 3) + (t >> 2 & 7) + 1, (t >> 5) + 1);
            tail = t & 3;
        } else {
            const size_t n = (t >= 32 ? length(t & 31, 31) : length(t & 7, 7)) + 2;
            size_t x = next();
            x |= next() << 8;
            if (t >= 32) {
                repeat((x >> 2) + 1, n);
            } else {
                const size_t back = ((t & 8) << 11) + (x >> 2);
                if (!back) return !bad && out.size() == size;   // the end
                repeat(back + 16384, n);
            }
            tail = x & 3;
        }
        if (!bad) copy(tail);
        state = tail;
    }
    return false;
}

std::string neverUnlocks(const Finds& r) {
    if (r.functions.size() >= kMaxFunctions || r.skipped || r.compiled || r.packed) return std::string();   // not all was seen
    size_t calls = 0, off = 0, other = 0;
    std::string where;
    for (const Function& f : r.functions) {
        if (f.defined || !analyzer::achievementWord(lower(f.name))) continue;   // the scripts' own: what it calls counts
        calls += f.calls;
        off += f.off_calls;
        other += f.other_calls;
        if (where.empty()) where = f.off_where;
    }
    if (!off || off + other != calls) return std::string();
    return "the game's own scripts skip their achievements on Switch (" + where + "), so a hook would never run";
}

size_t Finds::off() const {
    return static_cast<size_t>(std::count_if(switches.begin(), switches.end(), [](const Switch& s) { return s.off; }));
}

void scanText(const std::string& path, const std::string& text, Finds& out) {
    const Lang lang = languageOf(lower(path));
    if (lang == Lang::None || !analyzer::achievementWord(lower(text))) return;
    const File f{path, text, lang, tokens(text, lang)};
    for (size_t i = 0; i < f.t.size(); ++i) {
        if (f.kind(i) == 's') {
            tryPlugin(f, i, out);
            if (f.kind(i + 1) == ':') trySwitch(f, i, i, out);
            continue;
        }
        if (f.kind(i) != 'i') continue;
        size_t last = i;   // a.b.c, and Lua's a:b
        while ((f.kind(last + 1) == '.' || (lang == Lang::Lua && f.kind(last + 1) == ':')) && f.kind(last + 2) == 'i') last += 2;
        trySwitch(f, i, last, out);
        tryFunction(f, i, last, out);
        tryNamed(f, last, out);
        i = last;
    }
}

Finds scan(const GameFiles& gf, const std::function<bool(u64)>& take,
            const std::function<void(double, const std::string&)>& progress) {
    Finds out;
    u64 total = 0;
    size_t seen = 0;
    std::string text;
    for (const auto& file : gf.files) {
        ++seen;
        const std::string l = lower(file.path);
        if (compiledScript(l)) { ++out.compiled; continue; }
        if (endsWith(l, ".love") || endsWith(l, ".rpa")) { ++out.packed; continue; }
        if (endsWith(l, ".hvp") || endsWith(l, ".pck")) {
            if (progress) progress(static_cast<double>(seen) / static_cast<double>(gf.files.size()), "Scripts: reading " + file.path);
            u32 magic = 0;   // Wwise sound banks are .pck too
            if (endsWith(l, ".hvp")) scanHvp(gf, file, take, total, out);
            else if (file.size >= 100 && gf.read(file, 0, &magic, 4) && magic == 0x43504447u) scanPck(gf, file, take, total, out);
            continue;
        }
        if (languageOf(l) == Lang::None || !file.size) continue;
        if (progress) progress(static_cast<double>(seen) / static_cast<double>(gf.files.size()), "Scripts: reading " + file.path);
        if (file.size > kMaxFile || total + file.size > kMaxTotal || !take(file.size)) { ++out.skipped; continue; }
        total += file.size;
        text.resize(static_cast<size_t>(file.size));
        if (!gf.read(file, 0, &text[0], text.size())) { ++out.skipped; continue; }
        if (text.find('\0') != std::string::npos || text[0] == 0x1B) { ++out.compiled; continue; }   // Lua bytecode keeps .lua
        ++out.files;
        scanText(file.path, text, out);
    }
    std::stable_sort(out.switches.begin(), out.switches.end(), [](const Switch& a, const Switch& b) { return a.off > b.off; });
    std::stable_sort(out.functions.begin(), out.functions.end(), [](const Function& a, const Function& b) { return a.calls > b.calls; });
    return out;
}

std::vector<std::string> describe(const Finds& r) {
    std::vector<std::string> out;
    if (!r.files && !r.compiled && !r.packed && !r.skipped) return out;
    std::string s = "Scripts: " + std::to_string(r.files) + " read";
    if (r.compiled) s += ", " + std::to_string(r.compiled) + " compiled (not readable)";
    if (r.packed) s += ", " + std::to_string(r.packed) + " archive(s) not opened";
    if (r.skipped) s += ", " + std::to_string(r.skipped) + " skipped (too big or unreadable)";
    out.push_back(s + (r.found() ? "" : "; no achievement code in them"));
    for (const Switch& x : r.switches) {
        out.push_back(std::string(x.off ? "Achievements OFF: " : "Achievements on: ") + x.path + ":" + std::to_string(x.line) + "  " +
                      shortText(x.find) + (x.times == 1 ? "" : "  (" + std::to_string(x.times) + " times in the file)"));
    }
    for (const Function& x : r.functions) {
        out.push_back("Unlock function: " + x.name + "  " + (x.defined ? "defined in " : "called in ") + x.where + ", " +
                      std::to_string(x.calls) + " call(s)" +
                      (x.off_calls ? ", " + std::to_string(x.off_calls) + " skipped on Switch by " + x.off_where : std::string()) +
                      (x.other_calls ? ", " + std::to_string(x.other_calls) + " for other stores" : std::string()));
    }
    if (!r.ids.empty()) {
        std::string ids = "Ids given to them (" + std::to_string(r.ids.size()) + "): ";
        for (size_t i = 0; i < r.ids.size(); ++i) ids += (i ? ", " : "") + shortText(r.ids[i]);
        out.push_back(ids);
    }
    return out;
}

} // namespace scriptscan
