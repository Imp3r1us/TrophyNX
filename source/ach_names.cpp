#include "ach_names.h"
#include "platform.h"
#include "../scout/source/steam.h"
#include <cstdio>
#include <cstdlib>
#include <map>

namespace achnames {

static const uint64_t DAY = 24 * 3600, KEEP = 30 * DAY;

std::string steamLanguage(const std::string& code) {
    static const std::map<std::string, std::string> LANGS = {
        {"fr", "french"}, {"es", "spanish"}, {"pt", "brazilian"}, {"de", "german"}, {"it", "italian"}, {"nl", "dutch"},
        {"pl", "polish"}, {"ru", "russian"}, {"uk", "ukrainian"}, {"cs", "czech"}, {"hu", "hungarian"}, {"ro", "romanian"},
        {"tr", "turkish"}, {"sv", "swedish"}, {"da", "danish"}, {"fi", "finnish"}, {"no", "norwegian"}, {"el", "greek"},
        {"bg", "bulgarian"}, {"vi", "vietnamese"}, {"th", "thai"}, {"ja", "japanese"}, {"ko", "koreana"}, {"zh", "schinese"},
    };
    auto it = LANGS.find(code);
    return it == LANGS.end() ? "" : it->second;
}

static std::string file(const std::string& dataDir, const std::string& code, uint64_t titleId) {
    char t[24];
    snprintf(t, sizeof(t), "/%016llX.txt", (unsigned long long)titleId);
    return dataDir + "/lang/steam/" + code + t;
}

std::vector<Want> wanted(const Game& g) {
    std::vector<Want> out;
    auto add = [&](const std::vector<Achievement>& achs) {
        for (const Achievement& a : achs) {
            if (a.steam.empty() && !a.scout) continue;
            auto en = g.englishNames.find(a.id);
            out.push_back({a.id, a.steam, en == g.englishNames.end() ? a.name : en->second});
        }
    };
    add(g.achs);
    add(g.hiddenAchs);
    return out;
}

// First line of a file: "#<tab><time><tab><achievements looked for>"
bool due(const std::string& dataDir, const std::string& code, uint64_t titleId, size_t wanted, uint64_t now) {
    FILE* f = fopen(file(dataDir, code, titleId).c_str(), "rb");
    if (!f) return true;
    char line[80] = "";
    const bool read = fgets(line, sizeof(line), f) != nullptr;
    fclose(f);
    unsigned long long at = 0, count = 0;
    if (!read || sscanf(line, "#\t%llu\t%llu", &at, &count) != 2) return true;
    return count != wanted || now < at || now - at >= KEEP;
}

// Ids and names are compared without case, spaces and ASCII punctuation.
static std::string key(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        if (c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += (char)c;
    }
    return o;
}

// One field of a line: no tab, no line break.
static std::string field(const std::string& s) {
    std::string o;
    for (char c : s) {
        if ((unsigned char)c > ' ') o += c;
        else if (!o.empty() && o.back() != ' ') o += ' ';
    }
    if (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

typedef std::map<std::string, const reflist::Entry*> Index;
static const reflist::Entry* at(const Index& m, const std::string& k) {
    auto it = k.empty() ? m.end() : m.find(k);
    return it == m.end() ? nullptr : it->second;
}

Page download(const Fetch& fetch, const std::string& dataDir, const std::string& code, uint64_t titleId, long long app,
              const std::vector<Want>& want, uint64_t now, int& texts) {
    texts = 0;
    const std::string lang = steamLanguage(code);
    if (lang.empty()) return Page::Failed;
    std::string page;
    Page r = fetch(app, lang, page);
    if (r != Page::Ok) return r;
    const std::vector<reflist::Entry> list = steam::parseCommunity(page);
    Index byId;
    for (const reflist::Entry& e : list) if (!e.id.empty()) byId.emplace(key(e.id), &e);
    std::vector<const reflist::Entry*> found(want.size(), nullptr);
    size_t matched = 0;
    for (size_t i = 0; i < want.size(); i++) {
        found[i] = at(byId, key(want[i].steam.empty() ? want[i].id : want[i].steam));
        matched += found[i] != nullptr;
    }
    // Some lists hold Steam's English name instead of its id, and Scout's ids can be the game's own: the English page
    // tells which id has that name. A name used twice is left out.
    if (matched < want.size() && !byId.empty()) {
        r = fetch(app, "english", page);
        if (r != Page::Ok) return r;
        const std::vector<reflist::Entry> english = steam::parseCommunity(page);
        Index byName;
        for (const reflist::Entry& e : english) {
            auto in = byName.emplace(key(e.name), &e);
            if (!in.second) in.first->second = nullptr;
        }
        for (size_t i = 0; i < want.size(); i++) {
            if (found[i]) continue;
            const reflist::Entry* e = at(byName, key(want[i].steam));
            if (!e) e = at(byName, key(want[i].name));
            if (e) found[i] = at(byId, key(e->id));
            matched += found[i] != nullptr;
        }
    }
    bool translated = false;   // Steam gives the English texts when a game isn't in that language
    for (size_t i = 0; i < want.size(); i++) translated |= found[i] && key(found[i]->name) != key(want[i].name);
    std::string out = "#\t" + std::to_string(now) + "\t" + std::to_string(want.size()) + "\n";
    if (translated && matched * 2 >= want.size())   // less than half: probably another game
        for (size_t i = 0; i < want.size(); i++) {
            if (!found[i]) continue;
            const std::string name = field(found[i]->name);
            if (name.empty()) continue;
            out += field(want[i].id) + "\t" + name + "\t" + field(found[i]->desc) + "\n";   // Steam hides some descriptions: empty
            texts++;
        }
    makeDirs(dataDir + "/lang/steam/" + code);
    const std::string path = file(dataDir, code, titleId), tmp = path + ".new";
    if (!writeFile(tmp, out)) { remove(tmp.c_str()); texts = 0; return Page::Failed; }
    remove(path.c_str());
    if (rename(tmp.c_str(), path.c_str()) != 0) { remove(tmp.c_str()); texts = 0; return Page::Failed; }
    return Page::Ok;
}

static std::string checkFile(const std::string& dataDir, const std::string& code) { return dataDir + "/lang/steam/" + code + "/checked.txt"; }

bool checkDue(const std::string& dataDir, const std::string& code, uint64_t now) {
    std::vector<uint8_t> b;
    if (!readFile(checkFile(dataDir, code), b)) return true;
    b.push_back(0);
    const uint64_t t = strtoull((const char*)b.data(), nullptr, 10);
    return now < t || now - t >= DAY;
}

void checked(const std::string& dataDir, const std::string& code, uint64_t now) {
    makeDirs(dataDir + "/lang/steam/" + code);
    writeFile(checkFile(dataDir, code), std::to_string(now));
}

}  // namespace achnames
