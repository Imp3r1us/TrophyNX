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

} // namespace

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
                      std::to_string(x.calls) + " call(s)");
    }
    if (!r.ids.empty()) {
        std::string ids = "Ids given to them (" + std::to_string(r.ids.size()) + "): ";
        for (size_t i = 0; i < r.ids.size(); ++i) ids += (i ? ", " : "") + shortText(r.ids[i]);
        out.push_back(ids);
    }
    return out;
}

} // namespace scriptscan
