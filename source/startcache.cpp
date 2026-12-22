#include "startcache.h"
#include "platform.h"
#include "rules.h"
#include <cinttypes>
#include <cstdio>
#include <cstdlib>

uint64_t fnv1a(const void* data, size_t n, uint64_t h) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ULL;
    return h;
}

// Text files: a first line with the version, one item a line, "END" last (a file cut short is ignored).
static bool loadLines(const std::string& path, const std::string& head, std::vector<std::string>& out) {
    std::vector<uint8_t> b;
    out.clear();
    if (!readFile(path, b)) return false;
    size_t at = 0;
    while (at < b.size()) {
        size_t e = at;
        while (e < b.size() && b[e] != '\n') e++;
        if (e == b.size()) return false;
        out.emplace_back((const char*)b.data() + at, e - at);
        at = e + 1;
    }
    if (out.size() < 2 || out.front() != head || out.back() != "END") { out.clear(); return false; }
    out.erase(out.begin());
    out.pop_back();
    return true;
}

static std::string oneLine(std::string s) {
    for (char& c : s) if (c == '\n' || c == '\r') c = ' ';
    return s;
}

static std::string hex16(uint64_t v) {
    char b[20];
    snprintf(b, sizeof(b), "%016" PRIX64, v);
    return b;
}

// ---------------------------------------------------------------- saves
bool SaveCache::load(const std::string& path, const std::string& version) {
    games.clear();
    changed = false;
    std::vector<std::string> lines;
    if (!loadLines(path, "TNX saves " + version, lines)) return false;
    Entry* e = nullptr;
    for (const std::string& l : lines) {
        const std::string v = l.size() > 2 ? l.substr(2) : "";
        if (l[0] == 'G' && v.size() > 17) {
            e = &games[strtoull(v.c_str(), nullptr, 16)];
            e->key = v.substr(17);
        } else if (e && l[0] == 'V') {
            char* end = nullptr;
            double d = strtod(v.c_str(), &end);
            if (end && *end == ' ') e->values[end + 1] = d;
        } else if (e && l[0] == 'L') e->log.push_back(v);
    }
    return true;
}

bool SaveCache::save(const std::string& path, const std::string& version) {
    std::string out = "TNX saves " + version + "\n";
    char b[40];
    for (const auto& kv : games) {
        out += "G " + hex16(kv.first) + " " + kv.second.key + "\n";
        for (const auto& v : kv.second.values) {
            snprintf(b, sizeof(b), "V %.17g ", v.second);
            out += b + v.first + "\n";
        }
        for (const std::string& l : kv.second.log) out += "L " + oneLine(l) + "\n";
    }
    changed = false;
    return writeFile(path, out + "END\n");
}

static bool fromSave(const Achievement& a) { return isSaveRule(a.rule.type) || isCompositeRule(a.rule.type); }

bool SaveCache::restore(Game& g, const std::string& key) const {
    auto it = games.find(g.id);
    if (key.empty() || it == games.end() || it->second.key != key) return false;
    const Entry& e = it->second;
    for (const Achievement& a : g.achs) if (fromSave(a) && !e.values.count(a.id)) return false;
    for (Achievement& a : g.achs) if (fromSave(a)) a.value = e.values.at(a.id);
    g.saveStatus = SaveStatus::Ok;
    g.debug.push_back("Save not changed since it was last read: same result (Y reads every save again).");
    g.debug.insert(g.debug.end(), e.log.begin(), e.log.end());
    return true;
}

void SaveCache::keep(const Game& g, const std::string& key, size_t logFrom) {
    bool ok = !key.empty() && g.saveStatus == SaveStatus::Ok;
    for (const Achievement& a : g.achs) if (a.id.find('\n') != std::string::npos) ok = false;
    if (!ok) {
        if (games.erase(g.id)) changed = true;
        return;
    }
    Entry e;
    e.key = key;
    for (const Achievement& a : g.achs) if (fromSave(a)) e.values[a.id] = a.value;
    if (logFrom < g.debug.size()) e.log.assign(g.debug.begin() + (std::ptrdiff_t)logFrom, g.debug.end());
    games[g.id] = std::move(e);
    changed = true;
}

std::string saveCacheKey(const Game& g, const std::string& mark) {
    // A save kept in a folder of the SD card has no mark of its own: always read.
    if (mark.empty() || g.reader.empty() || !g.sdSaveDir.empty() || !g.defHash) return "";
    // The play time too: a game that was played is read again, whatever its save's mark says.
    return hex16(g.defHash) + " " + oneLine(mark) + " " + std::to_string(g.stats.launches) + " " +
           std::to_string(g.stats.playtimeNs) + " " + std::to_string(g.stats.lastPlayed);
}

// ---------------------------------------------------------------- names
bool NameCache::load(const std::string& path, const std::string& version) {
    games.clear();
    std::vector<std::string> lines;
    if (!loadLines(path, "TNX names " + version, lines)) return false;
    for (const std::string& l : lines) {   // <title id> <stamp> <name>
        size_t s = l.find(' ', 17);
        if (l.size() < 18 || s == std::string::npos) continue;
        games[strtoull(l.c_str(), nullptr, 16)] = Entry{l.substr(17, s - 17), l.substr(s + 1)};
    }
    return true;
}

bool NameCache::save(const std::string& path, const std::string& version) const {
    std::string out = "TNX names " + version + "\n";
    for (const auto& kv : games) out += hex16(kv.first) + " " + kv.second.stamp + " " + oneLine(kv.second.name) + "\n";
    return writeFile(path, out + "END\n");
}

// ---------------------------------------------------------------- play log
bool PlayEventCache::load(const std::string& path, const std::string& version) {
    *this = PlayEventCache();
    std::vector<std::string> lines;
    if (!loadLines(path, "TNX play log " + version, lines) || lines.empty()) return false;
    if (sscanf(lines[0].c_str(), "%" SCNd32 " %" SCNd32 " %" SCNu64 " %d", &start, &last, &lastTime, &read) != 4) {
        *this = PlayEventCache();
        return false;
    }
    for (size_t i = 1; i < lines.size(); i++) {
        Event e;
        if (sscanf(lines[i].c_str(), "%" SCNx64 " %" SCNu64 " %d", &e.program, &e.time, &e.type) == 3) events.push_back(e);
    }
    return true;
}

bool PlayEventCache::save(const std::string& path, const std::string& version) const {
    char b[100];
    snprintf(b, sizeof(b), "%" PRId32 " %" PRId32 " %" PRIu64 " %d\n", start, last, lastTime, read);
    std::string out = "TNX play log " + version + "\n" + b;
    for (const Event& e : events) {
        snprintf(b, sizeof(b), "%" PRIx64 " %" PRIu64 " %d\n", e.program, e.time, e.type);
        out += b;
    }
    return writeFile(path, out + "END\n");
}
