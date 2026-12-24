// Achievements of unofficial ports, from the files their runtime writes on the SD card. See include/ports.h.
#include "ports.h"
#include "cJSON.h"
#include "platform.h"
#include "tnx_paths.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <sys/stat.h>

namespace {

const size_t MAX_TEXT = 4 * 1024 * 1024;   // names.toml, a trophy list
const size_t MAX_ACHS = 1000;

bool readText(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    bool ok = fseek(f, 0, SEEK_END) == 0;
    const long n = ok ? ftell(f) : -1;
    ok = n >= 0 && (size_t)n <= MAX_TEXT && fseek(f, 0, SEEK_SET) == 0;
    if (ok) {
        out.resize((size_t)n);
        ok = fread(&out[0], 1, out.size(), f) == out.size();
    }
    fclose(f);
    return ok;
}

void putUtf8(std::string& o, uint32_t c) {
    if (c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
}

// One line of text for the screen: line breaks and tabs become spaces, none at the ends or twice.
std::string oneLine(const std::string& s) {
    std::string o;
    for (char c : s) {
        if ((unsigned char)c < 0x20) c = ' ';
        if (c == ' ' && (o.empty() || o.back() == ' ')) continue;
        o += c;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

bool endsWith(const std::string& s, const char* e) {
    const size_t n = strlen(e);
    return s.size() >= n && lower(s.substr(s.size() - n)) == e;
}

bool isDir(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// A TOML value of one line: "text", 'text' or a bare word (number, true). Tables and lists are not needed here.
std::string tomlValue(const std::string& s) {
    size_t i = s.find_first_not_of(" \t");
    if (i == std::string::npos) return "";
    const char q = s[i];
    std::string o;
    if (q == '\'') {
        const size_t e = s.find('\'', i + 1);
        return e == std::string::npos ? "" : s.substr(i + 1, e - i - 1);
    }
    if (q != '"') {
        const size_t e = s.find_first_of(" \t#", i);
        return s.substr(i, e == std::string::npos ? e : e - i);
    }
    for (i++; i < s.size() && s[i] != '"'; i++) {
        if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
        const char c = s[++i];
        const size_t hex = c == 'u' ? 4 : c == 'U' ? 8 : 0;
        if (hex && i + hex < s.size()) { putUtf8(o, (uint32_t)strtoul(s.substr(i + 1, hex).c_str(), nullptr, 16)); i += hex; }
        else o += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' || c == 'b' || c == 'f' ? ' ' : c;
    }
    return o;
}

const char* xboxLanguage(const std::string& lang) {
    return lang == "fr" ? "french" : lang == "es" ? "spanish" : lang == "de" ? "german" : lang == "it" ? "italian" : lang == "pt" ? "portuguese" : "english";
}

// TROP_nn.SFM: the console's language numbers
const char* trophyLanguage(const std::string& lang) {
    return lang == "en" ? "TROP_01.SFM" : lang == "fr" ? "TROP_02.SFM" : lang == "es" ? "TROP_03.SFM" : lang == "de" ? "TROP_04.SFM" : lang == "it" ? "TROP_05.SFM" : lang == "pt" ? "TROP_17.SFM" : "";
}

std::string xmlText(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        const size_t e = s[i] == '&' ? s.find(';', i) : std::string::npos;
        if (e == std::string::npos || e - i > 10) { o += s[i]; continue; }
        const std::string n = s.substr(i + 1, e - i - 1);
        if (n == "amp") o += '&';
        else if (n == "lt") o += '<';
        else if (n == "gt") o += '>';
        else if (n == "quot") o += '"';
        else if (n == "apos") o += '\'';
        else if (n.size() > 1 && n[0] == '#') putUtf8(o, (uint32_t)(n[1] == 'x' || n[1] == 'X' ? strtoul(n.c_str() + 2, nullptr, 16) : strtoul(n.c_str() + 1, nullptr, 10)));
        else { o += s[i]; continue; }
        i = e;
    }
    return oneLine(o);
}

std::string xmlAttr(const std::string& tag, const std::string& name) {
    const size_t p = tag.find(" " + name + "=");
    if (p == std::string::npos) return "";
    const size_t q = p + name.size() + 2;
    if (q >= tag.size() || (tag[q] != '"' && tag[q] != '\'')) return "";
    const size_t e = tag.find(tag[q], q + 1);
    return e == std::string::npos ? "" : tag.substr(q + 1, e - q - 1);
}

std::string xmlChild(const std::string& body, const std::string& name) {
    const size_t a = body.find("<" + name + ">"), b = body.find("</" + name + ">");
    if (a == std::string::npos || b == std::string::npos || b < a) return "";
    return xmlText(body.substr(a + name.size() + 2, b - a - name.size() - 2));
}

uint64_t be(const uint8_t* p, int n) {
    uint64_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

// The folder itself, then the ones directly inside it (at most 64).
std::vector<std::string> withChildren(const std::string& dir) {
    std::vector<std::string> out{dir}, names = listDir(dir);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names)
        if (out.size() < 65 && isDir(dir + "/" + n)) out.push_back(dir + "/" + n);
    return out;
}

bool xbox360(const std::string& dir, const std::string& lang, PortList& out, std::string& why) {
    for (const std::string& base : withChildren(dir)) {
        const std::string a = base + "/achievements";
        std::string text, tid;
        if (!readText(a + "/names.toml", text)) {
            if (why.empty() && isDir(a))
                for (const std::string& f : listDir(a))
                    if (f.size() == 13 && endsWith(f, ".toml")) why = "it saves its unlocks but not the achievements' names (names.toml): update the port";
            continue;
        }
        if (!parsePortNames(text, lang, tid, out.achs)) { why = a + "/names.toml has no achievements"; continue; }
        out.kind = "Xbox 360";
        out.reader = "gamemaker";   // the unlock file is INI text: [unlocked.<id>] filetime = <time>
        out.saveDir = a;
        out.saveFiles = {tid + ".toml"};
        return true;
    }
    return false;
}

bool vita(const std::string& dir, const std::string& lang, PortList& out) {
    for (const std::string& game : withChildren(dir + "/game")) {
        const std::string sets = game + "/sce_sys/trophy";
        if (!isDir(sets)) continue;
        std::vector<std::string> names = listDir(sets);
        std::sort(names.begin(), names.end());
        for (const std::string& set : names) {   // a collection has one set per game
            std::vector<PortAchievement> achs;
            if (!readTrophySet(sets + "/" + set + "/TROPHY.TRP", lang, achs)) continue;
            const std::string file = set + "/unlocked.txt";   // one trophy number per line
            for (PortAchievement& a : achs) {
                a.rule = "{\"type\":\"flag\",\"file\":\"" + file + "\",\"path\":\"lines[=" + a.id + "]\",\"equals\":" + a.id + "}";   // equals: trophy 0 too
                a.id = set + "_" + a.id;
                out.achs.push_back(std::move(a));
            }
            out.saveFiles.push_back(file);
        }
    }
    if (out.achs.empty()) return false;
    out.kind = "PS Vita";
    out.reader = "gamemaker";   // text lines
    out.saveDir = dir + "/data/trophy";
    return true;
}

bool ps3(const std::string& dir, const std::string& lang, PortList& out, std::string& why) {
    const std::vector<std::string> bases = withChildren(dir);
    for (const std::string& base : bases)
        for (const char* sub : {"/PS3_GAME/TROPDIR", "/TROPDIR"}) {
            const std::string sets = base + sub;
            if (!isDir(sets)) continue;
            for (const std::string& set : listDir(sets)) {
                std::vector<PortAchievement> achs;
                if (!readTrophySet(sets + "/" + set + "/TROPHY.TRP", lang, achs)) continue;
                // the unlock file is named after the set, with or without its "_00", and only exists after a first trophy
                for (const std::string& b : bases)
                    for (const std::string& f : {set + ".json", set.substr(0, set.find('_')) + ".json"}) {
                        if (!pathExists(b + "/trophies/" + f)) continue;
                        for (PortAchievement& a : achs) a.rule = "{\"type\":\"flag\",\"path\":\"trophies[id=" + a.id + "]/id\",\"equals\":" + a.id + "}";
                        out.kind = "PS3";
                        out.reader = "json";
                        out.saveDir = b + "/trophies";
                        out.saveFiles = {f};
                        out.achs = std::move(achs);
                        return true;
                    }
                why = "its trophy list is there, but it has not saved any trophy yet";
            }
        }
    return false;
}

bool isForwarder(uint64_t id) { return id >> 56 == 0x05; }

// "Blur™" = "blur": letters and digits only.
std::string nameKey(const std::string& s) {
    std::string o;
    for (char c : lower(s)) if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (unsigned char)c >= 0xC3) o += c;
    return o;
}

std::string hex16(uint64_t v) {
    char b[17];
    snprintf(b, sizeof(b), "%016llX", (unsigned long long)v);
    return b;
}

// The port's folder: the .nro's own, or switch/<name>/ for a .nro put directly in switch/.
std::string portDir(const std::string& nro, const std::string& sdRoot) {
    const std::string dir = nro.substr(0, nro.rfind('/'));
    if (lower(dir) != lower(sdRoot + "switch")) return dir.size() > sdRoot.size() ? dir : "";
    return nro.substr(0, nro.size() - 4);
}

}  // namespace

bool parsePortNames(const std::string& toml, const std::string& lang, std::string& xboxTitleId, std::vector<PortAchievement>& out) {
    out.clear();
    xboxTitleId.clear();
    std::map<std::string, std::string> kv;
    bool inEntry = false;
    const std::string want = xboxLanguage(lang);
    // A field in the wanted language, else in English, else in any language the game has.
    auto text = [&](const std::string& field) {
        for (const std::string& l : {want, std::string("english")}) {
            auto it = kv.find(field + "_" + l);
            if (it != kv.end() && !it->second.empty()) return oneLine(it->second);
        }
        for (const auto& e : kv) if (e.first.compare(0, field.size() + 1, field + "_") == 0 && !e.second.empty()) return oneLine(e.second);
        return std::string();
    };
    auto flush = [&] {
        if (inEntry && !kv["id"].empty() && kv["id"].find_first_not_of("0123456789") == std::string::npos && out.size() < MAX_ACHS) {
            PortAchievement a;
            const std::string id = std::to_string(strtoul(kv["id"].c_str(), nullptr, 10));
            a.id = "x360_" + id;
            a.name = text("label");
            if (a.name.empty()) a.name = "#" + id;
            // bit 3 of the flags: shown before it is unlocked. Else it is a secret achievement.
            a.hidden = !kv["flags"].empty() && !(strtoul(kv["flags"].c_str(), nullptr, 10) & 8);
            a.desc = a.hidden ? "" : text("locked");
            if (a.desc.empty()) a.desc = text("description");
            a.points = std::max(0, std::min(1000, atoi(kv["gamerscore"].c_str())));
            a.rule = "{\"type\":\"flag\",\"path\":\"unlocked." + id + "/filetime\"}";
            out.push_back(std::move(a));
        }
        kv.clear();
    };
    for (size_t p = 0; p < toml.size();) {
        size_t e = toml.find('\n', p);
        if (e == std::string::npos) e = toml.size();
        std::string line = toml.substr(p, e - p);
        p = e + 1;
        const size_t b = line.find_first_not_of(" \t\r");
        if (b == std::string::npos || line[b] == '#') continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line[b] == '[') { flush(); inEntry = line.compare(b, 16, "[[achievements]]") == 0; continue; }
        const size_t eq = line.find('=', b);
        if (eq == std::string::npos) continue;
        std::string key = line.substr(b, eq - b);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        const std::string v = tomlValue(line.substr(eq + 1));
        if (inEntry) kv[key] = v;
        else if (key == "title_id") xboxTitleId = v;
    }
    flush();
    if (xboxTitleId.size() != 8 || xboxTitleId.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    for (char& c : xboxTitleId) if (c >= 'a') c -= 32;
    return !out.empty();
}

// TRP (big-endian): magic DCA24D00, at 16 the number of files, at 20 the size of an entry; entries from 0x40:
// name[32], u64 offset, u64 size.
bool readTrophySet(const std::string& trpPath, const std::string& lang, std::vector<PortAchievement>& out) {
    out.clear();
    FILE* f = fopen(trpPath.c_str(), "rb");
    if (!f) return false;
    uint8_t h[0x40];
    std::string xml;
    if (fread(h, 1, sizeof(h), f) == sizeof(h) && be(h, 4) == 0xDCA24D00) {
        const uint64_t count = be(h + 16, 4), entry = be(h + 20, 4);
        const std::string want = trophyLanguage(lang);
        uint64_t off = 0, size = 0;
        int best = 0;
        if (count <= 2000 && entry >= 48 && entry <= 256) {
            std::vector<uint8_t> e((size_t)entry);
            for (uint64_t i = 0; i < count && fread(e.data(), 1, e.size(), f) == e.size(); i++) {
                const std::string name((const char*)e.data(), strnlen((const char*)e.data(), 32));
                const int rank = name == want ? 3 : name == "TROP.SFM" ? 2 : name == "TROPCONF.SFM" ? 1 : 0;
                if (rank > best) { best = rank; off = be(e.data() + 32, 8); size = be(e.data() + 40, 8); }
            }
        }
        if (best && size && size <= MAX_TEXT && off < 0x7FFFFFFF && fseek(f, (long)off, SEEK_SET) == 0) {
            xml.resize((size_t)size);
            if (fread(&xml[0], 1, xml.size(), f) != xml.size()) xml.clear();
        }
    }
    fclose(f);
    for (size_t p = 0; (p = xml.find("<trophy ", p)) != std::string::npos && out.size() < MAX_ACHS;) {
        const size_t tagEnd = xml.find('>', p), end = xml.find("</trophy>", p);
        if (tagEnd == std::string::npos || end == std::string::npos || tagEnd > end) break;
        const std::string tag = xml.substr(p, tagEnd - p), body = xml.substr(tagEnd + 1, end - tagEnd - 1), id = xmlAttr(tag, "id");
        p = end;
        if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) continue;
        PortAchievement a;
        a.id = std::to_string(strtoul(id.c_str(), nullptr, 10));
        a.name = xmlChild(body, "name");
        if (a.name.empty()) a.name = "#" + a.id;
        a.desc = xmlChild(body, "detail");
        a.hidden = xmlAttr(tag, "hidden") == "yes";
        const std::string grade = xmlAttr(tag, "ttype");
        a.points = grade == "P" ? 100 : grade == "G" ? 50 : grade == "S" ? 25 : 10;
        a.tier = grade == "P" ? "platinum" : grade == "G" ? "gold" : grade == "S" ? "silver" : "bronze";
        out.push_back(std::move(a));
    }
    return !out.empty();
}

bool findPortAchievements(const std::string& dir, const std::string& lang, PortList& out, std::string& why) {
    out = PortList();
    why.clear();
    if (xbox360(dir, lang, out, why)) return true;
    out = PortList();
    if (vita(dir, lang, out)) return true;
    out = PortList();
    if (ps3(dir, lang, out, why)) return true;
    out = PortList();
    if (why.empty()) why = "no achievement files";
    return false;
}

std::string portListJson(const PortList& p, uint64_t titleId, const std::string& name) {
    cJSON* r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "_generated", ("by TrophyNX from the port's own files (" + p.kind + "): written again at each start, don't edit").c_str());
    cJSON_AddStringToObject(r, "title_id", hex16(titleId).c_str());
    cJSON_AddStringToObject(r, "name", name.c_str());
    cJSON_AddStringToObject(r, "reader", p.reader.c_str());
    cJSON_AddStringToObject(r, "sd_save_dir", p.saveDir.c_str());
    cJSON* files = cJSON_AddArrayToObject(r, "save_files");
    for (const std::string& f : p.saveFiles) cJSON_AddItemToArray(files, cJSON_CreateString(f.c_str()));
    cJSON* list = cJSON_AddArrayToObject(r, "achievements");
    for (const PortAchievement& a : p.achs) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", a.id.c_str());
        cJSON_AddStringToObject(o, "name", a.name.c_str());
        cJSON_AddStringToObject(o, "desc", a.desc.c_str());
        cJSON_AddNumberToObject(o, "points", a.points);
        if (!a.tier.empty()) cJSON_AddStringToObject(o, "tier", a.tier.c_str());
        if (a.hidden) cJSON_AddTrueToObject(o, "hidden");
        cJSON_AddItemToObject(o, "rule", cJSON_Parse(a.rule.c_str()));
        cJSON_AddItemToArray(list, o);
    }
    char* s = cJSON_PrintUnformatted(r);
    std::string out = s ? s : "";
    cJSON_free(s);
    cJSON_Delete(r);
    return out;
}

std::string forwarderTarget(const std::string& text, const std::string& sdRoot) {
    std::string p = text.substr(0, text.find_first_of(std::string("\0\r\n", 3)));
    if (p.compare(0, 5, "sdmc:") == 0) p.erase(0, 5);
    if (p.size() < 6 || p[0] != '/' || !endsWith(p, ".nro") || p.find("/../") != std::string::npos || p.find('\\') != std::string::npos) return "";
    return sdRoot + p.substr(1);
}

// NRO: at 0x10 "NRO0", at 0x18 its size; the assets follow: "ASET", at 0x18 the NACP's offset and size.
std::string nroName(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return "";
    std::string name;
    uint8_t h[0x40];
    auto le = [](const uint8_t* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; };
    if (fread(h, 1, 0x20, f) == 0x20 && memcmp(h + 0x10, "NRO0", 4) == 0) {
        const uint64_t base = le(h + 0x18, 4);
        if (fseek(f, (long)base, SEEK_SET) == 0 && fread(h, 1, 0x28, f) == 0x28 && memcmp(h, "ASET", 4) == 0) {
            const uint64_t off = le(h + 0x18, 8), size = le(h + 0x20, 8);
            char t[0x201] = {0};
            // 16 languages of name[0x200] + author[0x100]: the first one filled
            for (int i = 0; i < 16 && !t[0] && off < 0x10000000 && size >= 0x4000; i++)
                if (fseek(f, (long)(base + off + (uint64_t)i * 0x300), SEEK_SET) != 0 || fread(t, 1, 0x200, f) != 0x200) break;
            name = t;
        }
    }
    fclose(f);
    return name;
}

void refreshPortLists(const std::string& sdRoot, const std::string& dataDir, const std::vector<std::pair<uint64_t, std::string>>& games,
                      const GameFileOpener& open, const std::string& lang, std::vector<std::string>& log) {
    const std::string lists = dataDir + "/" TNX_PORT_LISTS, cachePath = dataDir + "/cache/forwarders.txt";
    // What each forwarder starts never changes: read once ("<title id> <path>" per line).
    std::map<uint64_t, std::string> known, now;
    std::string text;
    if (readText(cachePath, text))
        for (size_t p = 0, e; (e = text.find('\n', p)) != std::string::npos; p = e + 1)
            if (e - p > 17) known[strtoull(text.substr(p, 16).c_str(), nullptr, 16)] = text.substr(p + 17, e - p - 17);

    std::set<std::string> written;
    auto make = [&](uint64_t id, const std::string& name, const std::string& dir) {
        PortList list;
        std::string why;
        if (!findPortAchievements(dir, lang, list, why)) {
            log.push_back(name + " (" + dir + "): " + why);
            return;
        }
        const std::string file = hex16(id) + ".json", path = lists + "/" + file, json = portListJson(list, id, name);
        written.insert(file);
        std::string old;
        if (!readText(path, old) || old != json) {
            makeDirs(lists);
            if (!writeFile(path, json)) { log.push_back(name + ": " + path + " could not be written"); return; }
        }
        log.push_back(name + " (" + dir + "): " + std::to_string(list.achs.size()) + " " + list.kind + " achievements");
    };

    std::vector<std::pair<uint64_t, std::string>> unresolved;
    for (const auto& g : games) {
        if (!isForwarder(g.first)) continue;
        std::string nro;
        auto k = known.find(g.first);
        if (k != known.end() && pathExists(k->second)) nro = k->second;
        else {
            GameFile f;
            std::string why;
            if (open(g.first, "nextNroPath", f, why)) {
                std::string t((size_t)std::min<uint64_t>(f.size, 1024), '\0');
                if (f.read(0, &t[0], t.size())) nro = forwarderTarget(t, sdRoot);
                f.close();
            }
        }
        if (nro.empty()) { unresolved.push_back(g); continue; }
        now[g.first] = nro;
        const std::string dir = portDir(nro, sdRoot);
        if (!dir.empty()) make(g.first, g.second, dir);
    }

    // The console did not let the app read them (or another kind of forwarder): the port whose .nro has the same name.
    if (!unresolved.empty()) {
        std::map<std::string, std::vector<std::string>> byName;
        for (const std::string& n : listDir(sdRoot + "switch")) {
            const std::string dir = sdRoot + "switch/" + n;
            PortList list;
            std::string why;
            if (!isDir(dir) || !findPortAchievements(dir, lang, list, why)) continue;
            std::set<std::string> names;
            for (const std::string& f : listDir(dir)) if (endsWith(f, ".nro")) names.insert(nameKey(nroName(dir + "/" + f)));
            names.insert(nameKey(nroName(dir + ".nro")));
            for (const std::string& k : names) if (!k.empty()) byName[k].push_back(dir);
        }
        for (const auto& g : unresolved) {
            auto it = byName.find(nameKey(g.second));
            if (it != byName.end() && it->second.size() == 1) make(g.first, g.second, it->second[0]);
            else if (it != byName.end()) log.push_back(g.second + ": several ports have this name, none was chosen");
        }
    }

    for (const std::string& f : listDir(lists))   // ports that are gone: their unlocks stay in the unlock file
        if (f.size() == 21 && endsWith(f, ".json") && !written.count(f)) remove((lists + "/" + f).c_str());
    if (now != known) {
        std::string t;
        for (const auto& e : now) t += hex16(e.first) + " " + e.second + "\n";
        makeDirs(dataDir + "/cache");
        writeFile(cachePath, t);
    }
}
