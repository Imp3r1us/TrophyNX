#include "naming.h"

#include "json.h"

#include <algorithm>
#include <set>

namespace naming {

using reflist::pointsOf;

namespace {

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// Letters and digits, lower case; other bytes (accents, Japanese) are kept, so such names still compare.
std::string key(const std::string& s) {
    std::string o;
    for (char c : lower(s))
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80) o += c;
    return o;
}

const reflist::Entry* byName(const reflist::List& list, const std::string& name) {
    const std::string k = key(name);
    if (k.empty()) return nullptr;
    for (const auto& e : list.entries) if (key(e.name) == k) return &e;
    return nullptr;
}

void take(hook::Achievement& a, const reflist::Entry& e) {
    a.display = e.name;
    a.desc = e.desc;
    a.hidden = e.hidden;
    a.points = pointsOf(e.grade);
}

// Words that say the same in a name and in a sentence.
std::string meaning(const std::string& w) {
    static const std::vector<std::vector<std::string>> kSame = {
        {"kill", "defeat", "beat", "slay", "slayer", "destroy", "vanquish", "killer", "win", "down"},
        {"complete", "finish", "clear", "end", "beaten", "done", "completed", "finished"},
        {"collect", "find", "get", "obtain", "gather", "acquire", "found", "collector"},
        {"all", "every", "each"}, {"boss", "giant", "guardian"}, {"level", "stage", "chapter", "world", "act"},
        {"death", "die", "died", "dead"}, {"money", "coin", "coins", "gold", "cash"},
        {"1", "one", "first", "i"}, {"2", "two", "second", "ii"}, {"3", "three", "third", "iii"}, {"4", "four", "fourth", "iv"},
        {"5", "five", "fifth"}, {"6", "six", "sixth"}, {"7", "seven", "seventh"}, {"8", "eight", "eighth"},
        {"9", "nine", "ninth"}, {"10", "ten", "tenth"}, {"100", "hundred"}, {"1000", "thousand"}};
    for (const auto& g : kSame)
        if (std::find(g.begin(), g.end(), w) != g.end()) return g[0];
    return w;
}

bool agree(const std::string& a, const std::string& b) {
    if (a == b || meaning(a) == meaning(b)) return true;
    size_t n = 0;
    while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
    return n >= 4 && n + 3 >= std::min(a.size(), b.size());   // unlock / unlocked, collect / collection
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    const std::string n = reflist::normalise(s);
    for (size_t at = 0; at < n.size();) {
        const size_t e = std::min(n.find(' ', at), n.size());
        if (e > at) out.push_back(n.substr(at, e - at));
        at = e + 1;
    }
    return out;
}

} // namespace

std::string percentagesUrl(long long appid) {
    return "https://api.steampowered.com/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v0002/?gameid=" +
           std::to_string(appid) + "&format=json";
}

std::map<std::string, std::string> parsePercentages(const std::string& body) {
    std::map<std::string, std::string> out;
    json::Value v;
    std::string why;
    if (!json::parse(body, v, why) || !v.isObject()) return out;
    const json::Value* a = v.get("achievementpercentages");
    if (a && a->isObject()) a = a->get("achievements");
    if (!a || !a->isArray()) return out;
    for (const auto& x : a->items) {
        if (!x.isObject()) continue;
        const json::Value* p = x.get("percent");   // a string ("89.6") today, a number before
        if (!p || (p->type != json::Value::String && p->type != json::Value::Number)) continue;
        const std::string name = x.text("name"), grade = trim(p->s) + "%";
        if (!name.empty() && pointsOf(grade)) out[name] = grade;
    }
    return out;
}

bool hasGrades(const reflist::List& list) {
    return std::any_of(list.entries.begin(), list.entries.end(), [](const reflist::Entry& e) { return pointsOf(e.grade) > 0; });
}

size_t addGrades(std::string& text, const std::map<std::string, std::string>& grades, bool by_id) {
    std::map<std::string, std::string> want;
    for (const auto& g : grades) want[by_id ? g.first : key(g.first)] = g.second;
    std::string out;
    size_t n = 0;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, nl - at);
        at = nl + 1;
        std::vector<std::string> f;
        if (!line.empty() && line[0] != '#') {
            for (size_t a = 0;;) {
                const size_t b = line.find('|', a);
                f.push_back(trim(line.substr(a, b == std::string::npos ? b : b - a)));
                if (b == std::string::npos) break;
                a = b + 1;
            }
        }
        if (f.size() == 3 || f.size() == 4) {   // id | name | description | hidden, without its grade
            const auto it = want.find(by_id ? f[0] : key(f[1]));
            if (it != want.end()) {
                line = f[0] + " | " + f[1] + " | " + f[2] + " | " + (f.size() > 3 ? f[3] : "") + " | " + it->second;
                ++n;
            }
        }
        out += line + "\n";
    }
    text.swap(out);
    return n;
}

size_t regrade(const std::string& trophynx_list, const reflist::List& list, std::string& out) {
    out.clear();
    json::Value root;
    std::string why;
    if (!json::parse(trophynx_list, root, why) || !root.isObject()) return 0;
    json::Value* achs = root.get("achievements");
    if (!achs || !achs->isArray()) return 0;
    size_t n = 0;
    for (auto& a : achs->items) {
        const json::Value* p = a.isObject() ? a.get("points") : nullptr;
        const std::string from = a.isObject() ? a.text("_source") : std::string();
        if (from != "trophyscout-hook" && from != "trophyscout-memsearch") continue;   // the player's own points stay
        if (!p || p->type != json::Value::Number || p->s != "10") continue;
        const reflist::Entry* e = byName(list, a.text("name"));
        const int points = e ? pointsOf(e->grade) : 0;
        if (!points || points == 10) continue;
        a.set("points", json::Value::num(std::to_string(points)));
        ++n;
    }
    if (n) out = json::write(root);
    return n;
}

Links parseLinks(const std::string& text) {
    Links out;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = std::min(text.find('\n', at), text.size());
        const std::string line = trim(text.substr(at, nl - at));
        at = nl + 1;
        const size_t eq = line.find(" = ");
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string a = trim(line.substr(0, eq)), b = trim(line.substr(eq + 3));
        if (!a.empty() && !b.empty()) out[a] = b;
    }
    return out;
}

std::string linksText(const Links& links) {
    std::string t = "# Scout: names in the game's code = achievement of its list (Tools > Match names); - = none\n";
    for (const auto& l : links) t += l.first + " = " + l.second + "\n";
    return t;
}

const std::string& entryId(const reflist::Entry& e) { return e.id.empty() ? e.name : e.id; }

void apply(std::vector<hook::Achievement>& achievements, const reflist::List& list, const Links& links) {
    std::set<std::string> claimed;   // names the player gave: a guess doesn't keep them
    for (auto& a : achievements) {
        a.linked = false;
        const auto it = links.find(a.name);
        if (it == links.end()) continue;
        if (it->second == "-") {
            a.display.clear();
            a.desc.clear();
            a.hidden = false;
            a.points = 0;
            a.linked = true;
            continue;
        }
        for (const auto& e : list.entries) {
            if (entryId(e) != it->second) continue;
            take(a, e);
            a.linked = true;
            claimed.insert(key(e.name));
            break;
        }
    }
    for (auto& a : achievements) {
        if (a.linked || a.display.empty()) continue;
        if (claimed.count(key(a.display))) {
            a.display.clear();
            a.desc.clear();
            a.hidden = false;
            a.points = 0;
        } else if (const reflist::Entry* e = byName(list, a.display)) {
            take(a, *e);
        }
    }
}

int likeness(const std::string& found, const reflist::Entry& e) {
    std::string how;
    const int same = reflist::similarity(found, e, how);
    std::vector<std::string> f;
    for (const auto& w : split(found))
        if (w != "ach" && w != "achievement" && w != "achievements" && w != "trophy" && w != "id" && w != "the" && w != "of" && w != "a") f.push_back(w);
    if (f.empty()) return same;
    const std::vector<std::string> r = split(e.id + " " + e.name + " " + e.desc);
    size_t hit = 0;
    for (const auto& w : f) hit += std::any_of(r.begin(), r.end(), [&](const std::string& x) { return agree(w, x); });
    return std::max(same, static_cast<int>(70 * hit / f.size()));
}

std::vector<size_t> suggest(const std::string& found, const reflist::List& list) {
    std::vector<std::pair<int, size_t>> v;
    for (size_t i = 0; i < list.entries.size(); ++i) v.emplace_back(-likeness(found, list.entries[i]), i);
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<size_t> out;
    for (const auto& x : v) out.push_back(x.second);
    return out;
}

bool relink(const std::string& hook_txt, const std::string& existing, const std::string& title_id, const reflist::List& list,
            const Links& links, std::string& out_txt, std::string& out_list, std::string& why) {
    out_txt.clear();
    out_list.clear();
    hook::Info info;
    if (!hook::parseInfo(hook_txt, info, why)) return false;
    if (info.record) {
        why = "a recording hook has no achievements";
        return false;
    }
    apply(info.achievements, list, links);
    // hook.txt: only its "ach" lines change.
    for (size_t at = 0; at < hook_txt.size();) {
        const size_t nl = std::min(hook_txt.find('\n', at), hook_txt.size());
        const std::string line = hook_txt.substr(at, nl - at);
        at = nl + 1;
        if (line.compare(0, 4, "ach ") != 0) out_txt += line + "\n";
    }
    for (const auto& a : info.achievements) out_txt += "ach " + std::to_string(a.value) + " " + a.name + "\t" + a.display + "\n";
    if (existing.empty()) return true;
    json::Value root;
    if (!json::parse(existing, root, why) || !root.isObject()) return false;
    const json::Value* meta = root.get("_trophyscout_hook");
    if (!meta || !meta->isObject() || meta->text("build") != info.build) return true;   // another build's hook is installed
    hook::Result r;
    r.ok = true;
    r.build_id_full = info.build;
    r.build_id = info.build.substr(0, 16);
    r.counter = info.counter;
    r.bits = info.bits;
    r.by_name = info.by_name;
    r.enum_name = meta->text("enum");
    r.achievements = info.achievements;
    for (const auto& m : info.methods) {
        hook::Target t;
        t.method = m;
        r.hooks.push_back(t);
    }
    hook::MergeStats st;
    return hook::mergeList(existing, r, title_id, root.text("name"), out_list, st, why);
}

} // namespace naming
