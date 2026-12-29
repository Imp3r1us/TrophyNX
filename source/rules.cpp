#include "rules.h"
#include "byml.h"
#include "json_doc.h"
#include "save_formats.h"
#include "cJSON.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

std::vector<std::string> expandSaveFiles(const std::vector<std::string>& patterns, SaveSource& src) {
    bool any = false;
    for (const std::string& p : patterns) if (hasGlob(p)) { any = true; break; }
    if (!any) return patterns;
    std::vector<std::pair<std::string, uint64_t>> files;
    src.listSaveFiles(files);
    std::vector<std::string> names;
    names.reserve(files.size());
    for (const auto& f : files) names.push_back(f.first);
    return expandGlobs(patterns, names);
}

// ---------------------------------------------------------------- crc32
uint32_t crc32str(const std::string& s) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[n] = c;
        }
        init = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char ch : s) crc = (crc >> 8) ^ table[(crc ^ ch) & 0xFF];
    return crc ^ 0xFFFFFFFFu;
}

uint32_t murmur3str(const std::string& s) {
    const uint8_t* d = (const uint8_t*)s.data();
    size_t len = s.size(), n = len / 4;
    uint32_t h = 0, c1 = 0xcc9e2d51, c2 = 0x1b873593;
    auto rotl = [](uint32_t x, int r) { return (x << r) | (x >> (32 - r)); };
    for (size_t i = 0; i < n; i++) {
        uint32_t k = d[i * 4] | (d[i * 4 + 1] << 8) | (d[i * 4 + 2] << 16) | ((uint32_t)d[i * 4 + 3] << 24);
        k *= c1; k = rotl(k, 15); k *= c2;
        h ^= k; h = rotl(h, 13); h = h * 5 + 0xe6546b64;
    }
    const uint8_t* t = d + n * 4;
    uint32_t k = 0;
    switch (len & 3) {
        case 3: k ^= t[2] << 16; // fallthrough
        case 2: k ^= t[1] << 8;  // fallthrough
        case 1: k ^= t[0]; k *= c1; k = rotl(k, 15); k *= c2; h ^= k;
    }
    h ^= (uint32_t)len;
    h ^= h >> 16; h *= 0x85ebca6b; h ^= h >> 13; h *= 0xc2b2ae35; h ^= h >> 16;
    return h;
}

// ---------------------------------------------------------------- hash/value save reader
uint32_t GamedataSave::rd(size_t off) const {
    const uint8_t* p = &m_data[off];
    if (m_le) return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

bool GamedataSave::parse(std::vector<uint8_t>&& data, const std::string& format) {
    m_data = std::move(data);
    m_index.clear();
    if (m_data.size() < 0x30) return false;
    if (format == "totk_progress") {
        m_le = true;
        if (rd(0) != 0x01020304u) return false;
        m_index.reserve(40000);
        for (size_t o = 0x28; o + 8 <= m_data.size(); o += 8) {
            uint32_t h = rd(o);
            if (h == 0xa3db7114u) break;   // MetaData.SaveTypeHash: end of the simple-value table
            m_index.emplace(h, (uint32_t)(o + 4));
        }
        return !m_index.empty();
    }
    // Header: u32 version hash (small number), u32 0xFFFFFFFF. Switch saves are little-endian,
    // Wii U saves big-endian; detect from the version field.
    m_le = true;
    if (rd(4) != 0xFFFFFFFFu) return false;
    if (rd(0) >= 0x01000000u) m_le = false;
    m_index.reserve(m_data.size() / 8);
    for (size_t o = 0x0C; o + 8 <= m_data.size(); o += 8) {
        uint32_t h = rd(o);
        m_index.emplace(h, (uint32_t)(o + 4)); // keeps first occurrence (arrays repeat the hash)
    }
    return true;
}

bool GamedataSave::get(uint32_t hash, uint32_t& out) const {
    auto it = m_index.find(hash);
    if (it == m_index.end()) return false;
    out = m_filtered ? it->second : rd(it->second);
    return true;
}

bool GamedataSave::parseStream(const std::function<bool(uint64_t, uint8_t*, size_t)>& read, uint64_t size,
                               const std::string& format, const std::unordered_set<uint32_t>& wanted) {
    m_data.clear();
    m_index.clear();
    m_filtered = true;
    m_pairs = 0;
    if (size < 0x30) return false;
    uint8_t head[0x30];
    if (!read(0, head, sizeof(head))) return false;
    m_data.assign(head, head + sizeof(head));   // rd() works on the header
    bool totk = format == "totk_progress";
    uint64_t start;
    m_le = true;
    if (totk) {
        if (rd(0) != 0x01020304u) return false;
        start = 0x28;
    } else {
        if (rd(4) != 0xFFFFFFFFu) return false;
        if (rd(0) >= 0x01000000u) m_le = false;
        start = 0x0C;
    }
    m_data.clear();
    const size_t CHUNK = 64 * 1024;   // multiple of 8: pairs never straddle two chunks
    std::vector<uint8_t> buf(CHUNK);
    auto u32 = [&](const uint8_t* p) -> uint32_t {
        return m_le ? (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)
                    : ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    };
    for (uint64_t o = start; o + 8 <= size; o += CHUNK) {
        size_t len = (size_t)std::min<uint64_t>(CHUNK, (size - o) & ~(uint64_t)7);
        if (len == 0) break;
        if (!read(o, buf.data(), len)) return false;
        for (size_t i = 0; i + 8 <= len; i += 8) {
            uint32_t h = u32(&buf[i]);
            if (totk && h == 0xa3db7114u) return true;   // MetaData.SaveTypeHash: end of the simple values
            m_pairs++;
            if (wanted.count(h)) m_index.emplace(h, u32(&buf[i + 4]));   // keeps the first occurrence
        }
    }
    return totk ? m_pairs > 0 : true;
}

// ---------------------------------------------------------------- definitions
static std::string jstr(cJSON* o, const char* k, const char* def = "") {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? std::string(v->valuestring) : std::string(def);
}
static double jnum(cJSON* o, const char* k, double def) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}
static bool jbool(cJSON* o, const char* k, bool def) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

typedef uint32_t (*HashFn)(const std::string&);

static uint32_t parseHashOrName(const std::string& s, HashFn fn) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return (uint32_t)strtoul(s.c_str(), nullptr, 16);
    return fn(s);
}

static bool parseRule(cJSON* r, Rule& rule, std::string& err, HashFn fn);

// "any" / "all": { "type": "any", "rules": [ <save rule>, <memory rule>, ... ] }. See Rule::branches.
static bool parseComposite(cJSON* r, Rule& rule, bool all, std::string& err, HashFn fn) {
    const char* name = all ? "all" : "any";
    rule.type = all ? RuleType::All : RuleType::Any;
    cJSON* list = cJSON_GetObjectItemCaseSensitive(r, "rules");
    if (!cJSON_IsArray(list) || !list->child) { err = std::string("\"") + name + "\" needs \"rules\": a list of rules"; return false; }
    int n = 0;
    size_t saves = 0;
    for (cJSON* b = list->child; b; b = b->next, n++) {
        Rule br;
        std::string e, bt = jstr(b, "type");
        if (!cJSON_IsObject(b)) e = "not an object";
        else if (bt == "any" || bt == "all") e = "\"any\" / \"all\" can't be nested";
        else if (parseRule(b, br, e, fn)) {
            if (isSaveRule(br.type)) { saves++; rule.branches.push_back(std::move(br)); }
            else if (br.type != RuleType::Memory) e = "only save rules (flag, count, sum) and memory rules can be combined";
            else if (all) for (mem::Condition& c : br.mem.all) rule.mem.all.push_back(std::move(c));   // one check for all
            else rule.branches.push_back(std::move(br));
        }
        if (!e.empty()) { err = std::string(name) + ": rules[" + std::to_string(n) + "]: " + e; return false; }
    }
    if (n > 16) { err = std::string(name) + ": at most 16 rules"; return false; }
    if (rule.mem.all.size() > 16) { err = "all: at most 16 memory conditions"; return false; }
    rule.target = all ? (double)std::max<size_t>(saves, 1) : 1;
    rule.showProgress = jbool(r, "show_progress", all && saves > 1);
    return true;
}

static bool parseRule(cJSON* r, Rule& rule, std::string& err, HashFn fn) {
    std::string t = jstr(r, "type");
    if (t == "any" || t == "all") return parseComposite(r, rule, t == "all", err, fn);
    if (t == "flag" || t == "value") rule.type = RuleType::Flag;
    else if (t == "count") rule.type = RuleType::Count;
    else if (t == "sum") rule.type = RuleType::Sum;
    else if (t == "playtime_hours") rule.type = RuleType::PlaytimeHours;
    else if (t == "launches") rule.type = RuleType::Launches;
    else if (t == "games_played") rule.type = RuleType::GamesPlayed;
    else if (t == "total_hours") rule.type = RuleType::TotalHours;
    else if (t == "unlocked_total") rule.type = RuleType::UnlockedTotal;
    else if (t == "days_played") rule.type = RuleType::DaysPlayed;
    else if (t == "streak_days") rule.type = RuleType::StreakDays;
    else if (t == "comeback_days") rule.type = RuleType::ComebackDays;
    else if (t == "weekend_days") rule.type = RuleType::WeekendDays;
    else if (t == "weekdays_covered") rule.type = RuleType::WeekdaysCovered;
    else if (t == "span_days") rule.type = RuleType::SpanDays;
    else if (t == "games_one_day") rule.type = RuleType::GamesOneDay;
    else if (t == "screenshots") rule.type = RuleType::Screenshots;
    else if (t == "videos") rule.type = RuleType::Videos;
    else if (t == "days_total") rule.type = RuleType::DaysTotal;
    else if (t == "streak_total") rule.type = RuleType::StreakTotal;
    else if (t == "captures_total") rule.type = RuleType::CapturesTotal;
    else if (t == "memory") {
        // live only: the background module reads the game's memory; the app shows the unlocks it stored
        rule.type = RuleType::Memory;
        if (!mem::parseMemRule(r, rule.mem, err)) return false;
        rule.target = rule.mem.all[0].target;
        rule.maxSane = rule.mem.all[0].max;
        rule.showProgress = jbool(r, "show_progress", false);   // the app never sees the live value
        return true;
    }
    else { err = "unknown rule type '" + t + "'"; return false; }

    std::string single = jstr(r, "name");
    if (single.empty()) single = jstr(r, "hash");
    if (!single.empty()) rule.hashes.push_back(parseHashOrName(single, fn));
    cJSON* names = cJSON_GetObjectItemCaseSensitive(r, "names");
    if (cJSON_IsArray(names)) {
        cJSON* n;
        cJSON_ArrayForEach(n, names) if (cJSON_IsString(n)) rule.hashes.push_back(parseHashOrName(n->valuestring, fn));
    }
    std::string pattern = jstr(r, "pattern");   // e.g. "Clear_Dungeon%03d"
    if (!pattern.empty()) {
        int from = (int)jnum(r, "from", 0), to = (int)jnum(r, "to", -1);
        for (int i = from; i <= to; i++) {
            char buf[128];
            snprintf(buf, sizeof(buf), pattern.c_str(), i);
            rule.hashes.push_back(fn(buf));
        }
    }
    cJSON* eq = cJSON_GetObjectItemCaseSensitive(r, "equals");
    if (cJSON_IsString(eq)) { rule.hasEquals = true; rule.equals = parseHashOrName(eq->valuestring, fn); rule.hasEqualsStr = true; rule.equalsStr = eq->valuestring; }
    else if (cJSON_IsNumber(eq)) {
        rule.hasEquals = true; rule.equals = (uint32_t)eq->valuedouble;
        char nb[64]; snprintf(nb, sizeof(nb), "%.17g", eq->valuedouble);
        rule.hasEqualsStr = true; rule.equalsStr = nb;
    } else if (cJSON_IsBool(eq)) { rule.hasEqualsStr = true; rule.equalsStr = cJSON_IsTrue(eq) ? "true" : "false"; }
    std::string path = jstr(r, "path");
    if (!path.empty()) rule.paths.push_back(path);
    cJSON* paths = cJSON_GetObjectItemCaseSensitive(r, "paths");
    if (cJSON_IsArray(paths)) { cJSON* pp; cJSON_ArrayForEach(pp, paths) if (cJSON_IsString(pp)) rule.paths.push_back(pp->valuestring); }
    if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(r, "each_min"))) { rule.hasEachMin = true; rule.eachMin = jnum(r, "each_min", 0); }
    if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(r, "each_below"))) { rule.hasEachBelow = true; rule.eachBelow = jnum(r, "each_below", 0); }
    rule.diff = jbool(r, "diff", false);
    if (rule.diff && rule.paths.size() != 2) { err = "\"diff\" needs exactly 2 paths (the two lists to subtract)"; return false; }
    rule.isFloat = jbool(r, "float", false);
    rule.target = jnum(r, "target", 1);
    rule.divisor = jnum(r, "divisor", 1);
    if (rule.divisor <= 0) rule.divisor = 1;
    rule.showProgress = jbool(r, "show_progress", rule.target > 1);
    auto parseOff = [](cJSON* v) -> uint32_t {
        if (cJSON_IsNumber(v)) return (uint32_t)v->valuedouble;
        if (cJSON_IsString(v)) return (uint32_t)strtoul(v->valuestring, nullptr, 0);
        return 0;
    };
    cJSON* off = cJSON_GetObjectItemCaseSensitive(r, "offset");
    if (off) rule.offsets.push_back(parseOff(off));
    cJSON* offs = cJSON_GetObjectItemCaseSensitive(r, "offsets");
    if (cJSON_IsArray(offs)) { cJSON* o; cJSON_ArrayForEach(o, offs) rule.offsets.push_back(parseOff(o)); }
    rule.size = (int)jnum(r, "size", 4);
    if (rule.size != 1 && rule.size != 2 && rule.size != 4) rule.size = 4;
    rule.maxSane = jnum(r, "max", 0);
    // "ranges": [ [start, count], [start, count, stride], ... ]: values in a row, added to those of "offsets"
    cJSON* ranges = cJSON_GetObjectItemCaseSensitive(r, "ranges");
    if (ranges) {
        bool ok = cJSON_IsArray(ranges) && cJSON_GetArraySize(ranges) > 0;
        uint64_t values = 0;
        cJSON* e;
        if (ok) cJSON_ArrayForEach(e, ranges) {
            const int n = cJSON_IsArray(e) ? cJSON_GetArraySize(e) : 0;
            Rule::Range g;
            if (n == 2 || n == 3) {
                g.start = parseOff(cJSON_GetArrayItem(e, 0));
                g.count = parseOff(cJSON_GetArrayItem(e, 1));
                g.stride = n == 3 ? parseOff(cJSON_GetArrayItem(e, 2)) : (uint32_t)rule.size;
            }
            values += g.count;
            if (!g.count || !g.stride || values > 65536) { ok = false; break; }
            rule.ranges.push_back(g);
        }
        if (!ok) { err = "\"ranges\" is a list of [start, count] or [start, count, stride], 65536 values at most"; return false; }
    }
    // "find": the value is read after this text (offset from its end), or is 1 when the text is there (no offset)
    cJSON* find = cJSON_GetObjectItemCaseSensitive(r, "find");
    if (find) {
        rule.find = cJSON_IsString(find) ? find->valuestring : "";
        if (rule.find.size() < 2 || rule.find.size() > 128 || !rule.ranges.empty()) { err = "\"find\" is a text of 2 to 128 characters, used without \"ranges\""; return false; }
        rule.findUtf16 = jbool(r, "utf16", false);
        cJSON* item = cJSON_GetObjectItemCaseSensitive(r, "item");
        if (item) {
            rule.item = cJSON_IsNumber(item) && item->valuedouble >= 0 && item->valuedouble <= 4095 ? (int)item->valuedouble : -1;
            if (rule.item < 0 || rule.item != item->valuedouble || !rule.offsets.empty() || rule.findUtf16) { err = "\"item\" is the place (from 0) in the list after the \"find\" text, used without offsets or \"utf16\""; return false; }
        }
        cJSON* json = cJSON_GetObjectItemCaseSensitive(r, "json_path");
        if (json) {
            std::vector<std::string> atoms;
            rule.jsonPath = cJSON_IsString(json) ? json->valuestring : "";
            if (!treeSplitPath(rule.jsonPath, atoms) || item || !rule.offsets.empty() || rule.findUtf16) { err = "\"json_path\" is a path in the JSON after the \"find\" text, used without offsets, \"item\" or \"utf16\""; return false; }
        }
        if (rule.findUtf16) for (char c : rule.find) if ((uint8_t)c >= 0x80) { err = "\"find\" with \"utf16\" is plain ASCII text"; return false; }
    } else if (cJSON_GetObjectItemCaseSensitive(r, "item") || cJSON_GetObjectItemCaseSensitive(r, "utf16") || cJSON_GetObjectItemCaseSensitive(r, "json_path")) {
        err = "\"item\", \"utf16\" and \"json_path\" go with \"find\"";
        return false;
    }
    cJSON* mask = cJSON_GetObjectItemCaseSensitive(r, "mask");
    if (mask) rule.mask = parseOff(mask);
    rule.bits = jbool(r, "bits", false);
    cJSON* masks = cJSON_GetObjectItemCaseSensitive(r, "masks");
    if (cJSON_IsArray(masks)) { cJSON* m; cJSON_ArrayForEach(m, masks) rule.masks.push_back(parseOff(m)); }
    cJSON* needs = cJSON_GetObjectItemCaseSensitive(r, "needs");
    if (cJSON_IsObject(needs)) {
        rule.hasNeeds = true;
        rule.needsOffset = parseOff(cJSON_GetObjectItemCaseSensitive(needs, "offset"));
        rule.needsSize = (int)jnum(needs, "size", 4);
        if (rule.needsSize != 1 && rule.needsSize != 2 && rule.needsSize != 4) rule.needsSize = 4;
        rule.needsMin = jnum(needs, "min", 1);
    }
    rule.file = jstr(r, "file");
    bool saveRule = rule.type == RuleType::Flag || rule.type == RuleType::Count || rule.type == RuleType::Sum;
    if (saveRule && rule.hashes.empty() && rule.offsets.empty() && rule.ranges.empty() && rule.find.empty() && rule.paths.empty()) { err = "rule needs name, hash, names, pattern, offset(s), ranges, find or path(s)"; return false; }
    cJSON* reqs = cJSON_GetObjectItemCaseSensitive(r, "requires");
    if (reqs) {
        if (!cJSON_IsArray(reqs) || rule.paths.empty()) { err = "\"requires\" is a list of conditions for path rules"; return false; }
        cJSON* q;
        cJSON_ArrayForEach(q, reqs) {
            Rule::Require c;
            c.path = jstr(q, "path");
            cJSON* mn = cJSON_GetObjectItemCaseSensitive(q, "min");
            cJSON* bl = cJSON_GetObjectItemCaseSensitive(q, "below");
            if (cJSON_IsNumber(mn)) { c.hasMin = true; c.min = mn->valuedouble; }
            if (cJSON_IsNumber(bl)) { c.hasBelow = true; c.below = bl->valuedouble; }
            if (c.path.empty() || (!c.hasMin && !c.hasBelow)) { err = "each \"requires\" condition needs a path and min and/or below"; return false; }
            rule.reqs.push_back(c);
        }
    }
    return true;
}

static bool parseAchList(cJSON* arr, std::vector<Achievement>& out, std::string& err, HashFn fn = crc32str) {
    if (!cJSON_IsArray(arr)) return true;
    cJSON* a;
    cJSON_ArrayForEach(a, arr) {
        Achievement ach;
        ach.id = jstr(a, "id");
        ach.name = jstr(a, "name");
        ach.desc = jstr(a, "desc");
        ach.points = (int)jnum(a, "points", 10);
        ach.hidden = jbool(a, "hidden", false);
        ach.tier = jstr(a, "tier");
        ach.steam = jstr(a, "steam");
        cJSON* r = cJSON_GetObjectItemCaseSensitive(a, "rule");
        std::string e;
        if (ach.id.empty() || !cJSON_IsObject(r) || !parseRule(r, ach.rule, e, fn)) {
            err += "achievement '" + ach.id + "': " + (e.empty() ? "missing id or rule" : e) + "\n";
            continue;
        }
        cJSON* hr = cJSON_GetObjectItemCaseSensitive(a, "_hook_rule");   // TrophyScout: its hook beside this rule
        if (cJSON_IsObject(hr)) {
            Rule h;
            std::string he;
            if (parseRule(hr, h, he, fn) && h.type == RuleType::Memory) { ach.hasHookMem = true; ach.hookMem = h.mem; }
            else err += "achievement '" + ach.id + "': _hook_rule ignored (" + (he.empty() ? "not a memory rule" : he) + ")\n";
        }
        ach.scout = jstr(a, "_source").compare(0, 11, "trophyscout") == 0;
        out.push_back(ach);
    }
    return true;
}

static cJSON* loadJson(const std::string& path) {
    std::vector<uint8_t> buf;
    if (!readFile(path, buf)) return nullptr;
    buf.push_back(0);
    return cJSON_Parse((const char*)buf.data());
}

// "support": { "status", "tested": [{ "version", "evidence", "date" }], "limits", "ref" } (also the entries of support.json).
// Nothing in it is checked here: a status this version doesn't know is kept as written and shown as unverified
// (tools/release/check_support.py checks the lists in CI).
static void supportFromJson(cJSON* o, SupportInfo& s) {
    s = SupportInfo();
    if (!cJSON_IsObject(o)) return;
    s.status = jstr(o, "status");
    s.limits = jstr(o, "limits");
    s.ref = jstr(o, "ref");
    s.name = jstr(o, "name");
    cJSON* t = cJSON_GetObjectItemCaseSensitive(o, "tested");
    cJSON* e;
    if (cJSON_IsArray(t)) cJSON_ArrayForEach(e, t) {
        if (!cJSON_IsObject(e)) continue;
        SupportTest st;
        st.version = jstr(e, "version");
        st.evidence = jstr(e, "evidence");
        st.date = jstr(e, "date");
        s.tested.push_back(st);
    }
}

// Lower case letters and digits only, accents dropped ("Épée" = "epee"). Other scripts are kept as they are, so Japanese
// names compare too; their punctuation and spaces are not.
static std::string matchKey(const std::string& s) {
    static const char LATIN[] = "aaaaaaaceeeeiiiidnooooo*ouuuuyts";   // U+00C0.. / U+00E0.. (32 each)
    std::string k;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i], d = i + 1 < s.size() ? (unsigned char)s[i + 1] : 0;
        if (c < 0x80) { if (isalnum(c)) k += (char)tolower(c); continue; }
        if (c == 0xC2) { i++; continue; }                               // (R), no-break space...
        if (c == 0xC3 && d >= 0x80) {
            char l = LATIN[(d - 0x80) & 31];
            if (l != '*') k += l;
            i++;
            continue;
        }
        if ((c == 0xE2 || (c == 0xE3 && d == 0x80)) && i + 2 < s.size()) { i += 2; continue; }   // quotes, dashes, TM, CJK marks
        k += (char)c;
    }
    return k;
}

// An id without its "ACH_" / "TROPHY_"... : "" when what is left could be anything (no letters, or very short).
static std::string idKey(const std::string& id) {
    std::string s = id;
    for (char& c : s) c = (char)tolower((unsigned char)c);
    for (const char* p : {"achievement", "achieve", "trophy", "ach"}) {
        size_t n = strlen(p);
        if (s.compare(0, n, p) == 0 && s.size() > n && !isalnum((unsigned char)s[n])) { s = s.substr(n); break; }
    }
    s = matchKey(s);
    int letters = 0;
    for (char c : s) letters += !isdigit((unsigned char)c);
    return letters >= 4 ? s : "";
}

static Achievement* sameAchievement(std::vector<Achievement>& achs, const Achievement& h) {
    for (Achievement& b : achs) if (b.id == h.id) return &b;
    const std::string id = matchKey(h.id), name = matchKey(h.name);
    for (Achievement& b : achs) if (!id.empty() && !b.steam.empty() && matchKey(b.steam) == id) return &b;
    for (Achievement& b : achs) if (!name.empty() && matchKey(b.name) == name) return &b;
    // Weaker signs: only the list's own achievements, and only when exactly one fits.
    auto only = [&](const std::string& key, auto&& fits) -> Achievement* {
        Achievement* one = nullptr;
        if (key.empty()) return nullptr;
        for (Achievement& b : achs) {
            if (b.scout || !fits(b, key)) continue;
            if (one) return nullptr;
            one = &b;
        }
        return one;
    };
    if (Achievement* b = only(idKey(h.id), [](const Achievement& x, const std::string& k) { return idKey(x.id) == k || idKey(x.steam) == k; }))
        return b;
    const std::string desc = h.hidden ? "" : matchKey(h.desc);
    return only(desc.size() >= 12 ? desc : "", [](const Achievement& x, const std::string& k) { return !x.hidden && matchKey(x.desc) == k; });
}

int layerHookDef(GameDef& base, const GameDef& hook) {
    int matched = 0;
    // A description that several hook achievements share says nothing about which one it is.
    std::map<std::string, int> descs;
    for (const Achievement& h : hook.achs) descs[matchKey(h.desc)]++;
    for (const Achievement& h : hook.achs) {
        const mem::MemRule* hm = liveMemRule(h);
        Achievement probe;
        probe.id = h.id;
        probe.name = h.name;
        probe.hidden = h.hidden;
        if (descs[matchKey(h.desc)] == 1) probe.desc = h.desc;
        Achievement* same = sameAchievement(base.achs, probe);
        if (!same) { base.achs.push_back(h); continue; }
        matched++;
        if (same->id != h.id) same->aliases.push_back(h.id);
        // beside a save rule or an "any" / "all": one more way to unlock it (a memory rule of its own already is one)
        if (hm && !same->hasHookMem && same->rule.type != RuleType::Memory) { same->hasHookMem = true; same->hookMem = *hm; }
    }
    return matched;
}

// A list the player had, with Scout's achievements added to it: the ones it already has under another id or name are
// merged, as when Scout's own list is laid over a built-in one.
static void mergeScoutDuplicates(GameDef& d) {
    GameDef own, scout;
    for (Achievement& a : d.achs) (a.scout ? scout : own).achs.push_back(a);
    if (own.achs.empty() || scout.achs.empty()) return;
    layerHookDef(own, scout);
    d.achs = std::move(own.achs);
}

void dropScoutAchievements(std::vector<Achievement>& achs) {
    achs.erase(std::remove_if(achs.begin(), achs.end(), [](const Achievement& a) { return a.scout; }), achs.end());
}

void applyScoutLinks(std::vector<Achievement>& achs, const ScoutLinks& links) {
    for (const auto& l : links) {
        auto find = [&](auto&& fits) { return std::find_if(achs.begin(), achs.end(), fits); };
        auto from = find([&](const Achievement& a) { return a.scout && a.id == l.first; });
        if (from == achs.end()) continue;
        std::string to = l.second.to;   // its target may be linked itself, and already be gone
        for (int i = 0; i < 16; i++) {
            auto next = links.find(to);
            if (next == links.end() || next->second.to.empty()) break;
            if (find([&](const Achievement& a) { return !a.scout && a.id == to; }) != achs.end()) break;   // the list's own are never linked away
            to = next->second.to;
        }
        const std::string name = matchKey(l.second.name);
        auto target = find([&](const Achievement& a) { return !to.empty() && a.id == to && a.id != l.first; });
        if (target == achs.end()) target = find([&](const Achievement& a) { return !name.empty() && a.id != l.first && matchKey(a.name) == name; });
        if (target == achs.end()) {
            if (l.second.name.empty()) continue;
            from->name = l.second.name;
            from->desc = l.second.desc;
            from->hidden = false;
            from->linked.push_back(from->id);
            continue;
        }
        std::vector<const mem::MemRule*> rules;
        liveMemRules(*from, rules);
        for (const mem::MemRule* m : rules) target->linkedMem.push_back(*m);
        target->aliases.push_back(from->id);
        target->aliases.insert(target->aliases.end(), from->aliases.begin(), from->aliases.end());
        target->linked.push_back(from->id);
        for (const std::string& id : from->linked) if (id != from->id) target->linked.push_back(id);
        achs.erase(from);
    }
}

bool scoutUnnamed(const Achievement& a) { return a.scout && a.linked.empty() && matchKey(a.name) == matchKey(a.id); }

void applySharedNames(std::vector<Achievement>& achs, const ScoutLinks& names) {
    for (Achievement& a : achs) {
        const auto n = names.find(a.id);
        if (n == names.end() || !scoutUnnamed(a)) continue;
        const std::string key = matchKey(n->second.name);   // the list has it already, or the player gave it to another one
        if (std::any_of(achs.begin(), achs.end(), [&](const Achievement& o) { return matchKey(o.name) == key; })) continue;
        a.name = n->second.name;
        a.desc = n->second.desc;
        a.hidden = false;
    }
}

void dropHiddenAchievements(std::vector<Achievement>& achs, const std::set<std::string>& ids, std::vector<Achievement>* dropped) {
    if (ids.empty()) return;
    std::vector<Achievement> keep;
    for (Achievement& a : achs) {
        if (!a.scout || !ids.count(a.id)) keep.push_back(std::move(a));
        else if (dropped) dropped->push_back(std::move(a));
    }
    achs = std::move(keep);
}

// "anchor": {"offset": "0x100", "bytes": "45 4D ?? 00", "repeat": 4} (repeat: the bytes that many times in a row)
static bool parseAnchor(cJSON* o, SaveAnchor& a) {
    cJSON *off = cJSON_GetObjectItemCaseSensitive(o, "offset"), *b = cJSON_GetObjectItemCaseSensitive(o, "bytes"), *rep = cJSON_GetObjectItemCaseSensitive(o, "repeat");
    if (cJSON_IsNumber(off) && off->valuedouble >= 0 && off->valuedouble <= UINT32_MAX) a.offset = (uint32_t)off->valuedouble;
    else if (cJSON_IsString(off)) {
        char* end = nullptr;
        const unsigned long long v = strtoull(off->valuestring, &end, 0);
        if (end == off->valuestring || *end || off->valuestring[0] == '-' || v > UINT32_MAX) return false;
        a.offset = (uint32_t)v;
    } else return false;
    if (!cJSON_IsString(b)) return false;
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (const char* p = b->valuestring; *p;) {
        if (*p == ' ') { p++; continue; }
        const bool any = p[0] == '?' && p[1] == '?';
        if (!any && (hex(p[0]) < 0 || hex(p[1]) < 0)) return false;
        a.bytes.push_back(any ? 0 : (uint8_t)(hex(p[0]) * 16 + hex(p[1])));
        a.known.push_back(!any);
        p += 2;
    }
    if (rep && !(cJSON_IsNumber(rep) && rep->valuedouble >= 1 && rep->valuedouble <= 4096)) return false;
    const size_t one = a.bytes.size(), times = rep ? (size_t)rep->valuedouble : 1;
    if (!one || one * times < 8 || one * times > 4096) return false;
    for (size_t i = one; i < one * times; i++) { a.bytes.push_back(a.bytes[i - one]); a.known.push_back(a.known[i - one]); }
    size_t known = 0;
    int first = -1;
    bool varied = false;
    for (size_t i = 0; i < a.bytes.size(); i++) {
        if (!a.known[i]) continue;
        known++;
        if (first < 0) first = a.bytes[i];
        varied = varied || a.bytes[i] != first;
    }
    return known >= 8 && varied;
}

static bool gameDefFromJson(cJSON* root, GameDef& d, std::string& err) {
    d = GameDef();
    d.id = strtoull(jstr(root, "title_id").c_str(), nullptr, 16);
    d.name = jstr(root, "name");
    d.reader = jstr(root, "reader");
    d.magic = jstr(root, "magic");
    d.xorKey = jstr(root, "xor_key");
    {
        cJSON* uw = cJSON_GetObjectItemCaseSensitive(root, "unwrap");
        if (cJSON_IsString(uw)) d.unwrap.push_back(uw->valuestring);
        else if (cJSON_IsArray(uw)) { cJSON* u; cJSON_ArrayForEach(u, uw) if (cJSON_IsString(u)) d.unwrap.push_back(u->valuestring); }
    }
    d.keyFile = jstr(root, "key_file");
    d.steamApp = (long long)jnum(root, "steam_app", 0);
    d.decrypt = jstr(root, "decrypt");
    d.decryptSkip = (int)jnum(root, "decrypt_skip", 0);
    d.decryptHeaderless = jbool(root, "decrypt_headerless", false);
    d.sdSaveDir = jstr(root, "sd_save_dir");
    d.bigEndian = jstr(root, "endian") == "big";
    d.fileSize = (uint64_t)jnum(root, "file_size", 0);
    {   // "other_versions": [{"file_size": 4036224, "shift": "-0x1D8FE0"}]
        cJSON* v;
        cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(root, "other_versions")) {
            SaveVersion o;
            o.fileSize = (uint64_t)jnum(v, "file_size", 0);
            cJSON* sh = cJSON_GetObjectItemCaseSensitive(v, "shift");
            bool ok = o.fileSize > 0 && o.fileSize != d.fileSize && d.fileSize > 0;
            if (cJSON_IsNumber(sh)) o.shift = (int64_t)sh->valuedouble;
            else if (cJSON_IsString(sh)) {
                char* end = nullptr;
                o.shift = strtoll(sh->valuestring, &end, 0);
                ok = ok && end != sh->valuestring && !*end;
            } else if (sh) ok = false;
            if (ok) d.otherVersions.push_back(o);
            else err += "other_versions: needs a file_size of its own (and the list's), and shift must be a number\n";
        }
    }
    if (cJSON* an = cJSON_GetObjectItemCaseSensitive(root, "anchor")) {
        if (d.reader != "binary_le" || !d.fileSize || cJSON_GetObjectItemCaseSensitive(root, "slots") || !parseAnchor(an, d.anchor)) {
            d.anchor = SaveAnchor();
            err += "anchor: needs binary_le, file_size, no slots, an offset and bytes (hex or ??; 8 to 4096 in all, 8 of them known and not all the same)\n";
        }
    }
    d.closeScan = jbool(root, "close_scan", true);
    d.liveSave = jbool(root, "live_save", d.closeScan);   // same reasons to be off: wrong offsets...
    cJSON* sf = cJSON_GetObjectItemCaseSensitive(root, "save_files");
    cJSON* s;
    if (cJSON_IsArray(sf)) cJSON_ArrayForEach(s, sf) if (cJSON_IsString(s)) d.saveFiles.push_back(s->valuestring);
    // "slots": { "<save file>": { "base", "stride", "count", "magic", "check": { "offset", "size", "min", "max" } } }
    auto num = [](cJSON* o, const char* k, double def) -> double {
        cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
        if (cJSON_IsNumber(v)) return v->valuedouble;
        if (cJSON_IsString(v)) return (double)strtoull(v->valuestring, nullptr, 0);
        return def;
    };
    cJSON* slots = cJSON_GetObjectItemCaseSensitive(root, "slots");
    if (cJSON_IsObject(slots)) {
        cJSON_ArrayForEach(s, slots) {
            if (!cJSON_IsObject(s) || !s->string) continue;
            SlotLayout L;
            L.base = (uint64_t)num(s, "base", 0);
            L.stride = (uint64_t)num(s, "stride", 0);
            L.count = (int)num(s, "count", 0);
            L.magic = jstr(s, "magic");
            cJSON* c = cJSON_GetObjectItemCaseSensitive(s, "check");
            if (cJSON_IsObject(c)) {
                L.hasCheck = true;
                L.checkOffset = (uint32_t)num(c, "offset", 0);
                L.checkSize = (int)num(c, "size", 4);
                if (L.checkSize != 1 && L.checkSize != 2 && L.checkSize != 4) L.checkSize = 4;
                L.checkMin = num(c, "min", 1);
                L.checkMax = num(c, "max", 0);
            }
            if (L.stride == 0 || L.count <= 0) { err += std::string("slots '") + s->string + "': needs stride and count\n"; continue; }
            d.slots[s->string] = L;
        }
    }
    HashFn fn = d.reader == "totk_progress" ? murmur3str : crc32str;
    parseAchList(cJSON_GetObjectItemCaseSensitive(root, "achievements"), d.achs, err, fn);
    supportFromJson(cJSON_GetObjectItemCaseSensitive(root, "support"), d.support);
    cJSON* hook = cJSON_GetObjectItemCaseSensitive(root, "_trophyscout_hook");
    d.hookLayer = cJSON_IsObject(hook) && jbool(hook, "created_list", false);
    if (d.hookLayer) for (Achievement& x : d.achs) x.scout = true;
    // Only Scout achievements and no save to read (its memory search writes such a list): also an addition, not the game's list
    bool onlyScout = !d.achs.empty() && d.reader.empty();
    for (const Achievement& x : d.achs) onlyScout = onlyScout && x.scout;
    d.hookLayer = d.hookLayer || onlyScout;
    if (!d.hookLayer) mergeScoutDuplicates(d);
    if (!d.id) { err += "missing title_id\n"; return false; }
    return true;
}

const mem::MemRule* liveMemRule(const Achievement& a) {
    if (a.rule.type == RuleType::Memory) return &a.rule.mem;
    if (a.rule.type == RuleType::All && !a.rule.mem.all.empty()) return &a.rule.mem;
    if (a.rule.type == RuleType::Any)
        for (const Rule& b : a.rule.branches) if (b.type == RuleType::Memory) return &b.mem;
    return a.hasHookMem ? &a.hookMem : a.linkedMem.empty() ? nullptr : &a.linkedMem[0];
}

void liveMemRules(const Achievement& a, std::vector<const mem::MemRule*>& out) {
    out.clear();
    if (a.rule.type == RuleType::Memory || (a.rule.type == RuleType::All && !a.rule.mem.all.empty())) out.push_back(&a.rule.mem);
    if (a.rule.type == RuleType::Any)
        for (const Rule& b : a.rule.branches) if (b.type == RuleType::Memory) out.push_back(&b.mem);
    if (a.hasHookMem) out.push_back(&a.hookMem);
    for (const mem::MemRule& m : a.linkedMem) out.push_back(&m);
}

bool liveNeedsSave(const Achievement& a, const mem::MemRule* m) {
    return a.rule.type == RuleType::All && m == &a.rule.mem && readsSave(a.rule);
}

bool parseGameDef(const char* text, GameDef& out, std::string& err) {
    cJSON* root = cJSON_Parse(text);
    if (!root) { err += "invalid JSON\n"; return false; }
    bool ok = gameDefFromJson(root, out, err);
    cJSON_Delete(root);
    return ok;
}

void loadGameDefs(const std::string& dir, std::map<uint64_t, GameDef>& defs, std::string& errors, std::vector<std::string>& loaded,
                  const std::set<uint64_t>* only) {
    for (const std::string& f : listDir(dir)) {
        if (f.size() < 6 || f.substr(f.size() - 5) != ".json") continue;
        if (only && f.size() == 21 && f.find_first_not_of("0123456789ABCDEFabcdef") == 16 && !only->count(strtoull(f.c_str(), nullptr, 16)))
            continue;
        std::vector<uint8_t> text;
        cJSON* root = nullptr;
        if (readFile(dir + "/" + f, text)) {
            text.push_back(0);
            root = cJSON_Parse((const char*)text.data());
        }
        if (!root) { errors += f + ": invalid JSON\n"; continue; }
        GameDef d;
        std::string e;
        bool ok = gameDefFromJson(root, d, e);
        d.hash = 1469598103934665603ULL;   // FNV-1a
        for (uint8_t c : text) d.hash = (d.hash ^ c) * 1099511628211ULL;
        d.listHash = d.hash;
        std::vector<uint8_t>().swap(text);
        cJSON_Delete(root);
        if (!e.empty()) errors += f + ": " + e;
        if (!ok) continue;
        loaded.push_back(dir + "/" + f + " (" + std::to_string(d.achs.size()) + " achievements)");
        auto prev = defs.find(d.id);
        if (d.hookLayer && prev != defs.end()) {   // a TrophyScout hook adds to the list
            const uint64_t both = prev->second.hash * 1099511628211ULL ^ d.hash;
            layerHookDef(prev->second, d);
            prev->second.hash = both;
        }
        else defs[d.id] = std::move(d);                                        // later folders override earlier ones
    }
}

void applyGameDef(Game& g, const GameDef& d) {
    g.hasDefinition = true;
    g.defHash = d.hash;
    g.reader = d.reader;
    g.fileSize = d.fileSize;
    g.otherVersions = d.otherVersions;
    g.anchor = d.anchor;
    g.magic = d.magic;
    g.xorKey = d.xorKey;
    g.unwrap = d.unwrap;
    g.keyFile = d.keyFile;
    g.decrypt = d.decrypt;
    g.decryptSkip = d.decryptSkip;
    g.decryptHeaderless = d.decryptHeaderless;
    g.sdSaveDir = d.sdSaveDir;
    g.bigEndian = d.bigEndian;
    g.saveFiles = d.saveFiles;
    g.slots = d.slots;
    g.achs = d.achs;
    g.support = d.support;
    g.steamApp = d.steamApp;
}

bool parseSupportIndex(const char* text, std::map<uint64_t, SupportInfo>& out, std::string& errors) {
    cJSON* root = cJSON_Parse(text);
    if (!root) { errors += "support.json: invalid JSON\n"; return false; }
    cJSON* games = cJSON_GetObjectItemCaseSensitive(root, "games");
    cJSON* e;
    if (cJSON_IsObject(games)) cJSON_ArrayForEach(e, games) {
        uint64_t id = e->string ? strtoull(e->string, nullptr, 16) : 0;
        if (!id || strlen(e->string) != 16) { errors += std::string("support.json: '") + (e->string ? e->string : "") + "' is not a title ID\n"; continue; }
        const std::string known = out[id].hook;
        supportFromJson(e, out[id]);
        out[id].hook = known;
    }
    cJSON* hooks = cJSON_GetObjectItemCaseSensitive(root, "hooks");   // games Scout can hook, with or without a list
    if (cJSON_IsObject(hooks)) cJSON_ArrayForEach(e, hooks) {
        uint64_t id = e->string ? strtoull(e->string, nullptr, 16) : 0;
        if (!id || strlen(e->string) != 16) { errors += std::string("support.json: '") + (e->string ? e->string : "") + "' is not a title ID\n"; continue; }
        out[id].hook = jstr(e, "status") == "works" && !jstr(e, "evidence").empty() ? "works" : "untested";
    }
    cJSON_Delete(root);
    return true;
}

void loadSupportIndex(const std::string& path, std::map<uint64_t, SupportInfo>& out, std::string& errors) {
    std::vector<uint8_t> buf;
    if (!readFile(path, buf)) return;   // optional
    buf.push_back(0);
    parseSupportIndex((const char*)buf.data(), out, errors);
}

UnlockSource unlockSource(const Game& g) {
    const bool hook = !g.support.hook.empty() || g.hook >= HookState::Ready;
    if (!g.reader.empty()) return hook ? UnlockSource::SaveOrHook : UnlockSource::Save;
    return hook ? UnlockSource::Hook : UnlockSource::None;
}

SupportLevel supportLevel(const Game& g) {
    const std::string& st = g.support.status;
    if (!g.hasDefinition) {   // only a request or work in progress can be on record
        if (st == "in_progress") return SupportLevel::InProgress;
        if (st == "requested") return SupportLevel::Requested;
        return SupportLevel::None;
    }
    if (st == "in_progress") return SupportLevel::InProgress;
    if (g.reader.empty()) return SupportLevel::PlaytimeOnly;   // no save to verify
    if (st == "tested" && g.support.hasEvidence()) return SupportLevel::Tested;
    return SupportLevel::NeedsTesting;
}

std::vector<std::string> supportLog(const Game& g) {
    static const char* const NAMES[] = {"no list yet", "themed play-time set", "requested", "in progress",
                                        "supported, not verified yet", "supported and tested"};
    std::vector<std::string> out;
    SupportLevel lv = supportLevel(g);
    std::string line = std::string("Support: ") + NAMES[(int)lv];
    if (!g.support.ref.empty()) line += " (" + g.support.ref + ")";
    out.push_back(line);
    static const char* const SOURCES[] = {"play time only", "read from the save", "read from the save (a Scout hook is possible)", "needs a Scout hook"};
    out.push_back(std::string("Achievements: ") + SOURCES[(int)unlockSource(g)] +
                  (g.support.hook.empty() ? "" : g.support.hook == "works" ? ", hook seen working on a console" : ", hook checked on a PC only"));
    const std::string& st = g.support.status;
    if (st == "tested" && lv != SupportLevel::Tested)
        out.push_back(g.reader.empty() ? "  \"tested\" is ignored: this list doesn't read the save."
                                       : "  \"tested\" is ignored: no confirmation in \"tested\" cites its evidence.");
    else if (!st.empty() && st != "tested" && st != "needs_testing" && st != "in_progress" && st != "requested")
        out.push_back("  unknown status \"" + st + "\": shown as not verified.");
    else if (st == "requested" && g.hasDefinition)
        out.push_back("  \"requested\" is ignored: the game has a list.");
    for (const SupportTest& t : g.support.tested) {
        if (t.evidence.empty()) continue;
        std::string v = t.version.empty() ? "game version not recorded" : "version " + t.version;
        out.push_back("  confirmed (" + v + (t.date.empty() ? "" : ", " + t.date) + "): " + t.evidence);
    }
    if (!g.support.limits.empty()) out.push_back("  known limits: " + g.support.limits);
    return out;
}

bool playLogOnly(const Achievement& a) { return !isSaveRule(a.rule.type) && a.rule.type != RuleType::Memory && !isCompositeRule(a.rule.type); }

void dropPlayLogAchievements(std::vector<Achievement>& achs) { achs.erase(std::remove_if(achs.begin(), achs.end(), playLogOnly), achs.end()); }

void addTestReadAchievement(Game& g, const std::string& dataDir) {
    if (g.reader.empty() || g.saveFiles.empty()) return;   // no save to read
    FILE* f = fopen((dataDir + "/test_read.flag").c_str(), "rb");
    if (!f) return;
    fclose(f);
    Achievement a;
    a.id = TEST_READ_ID;
    a.name = "TEST: read by the live module";
    a.desc = "Only the live module unlocks it, when it reads this game's save. Delete switch/TrophyNX/test_read.flag to remove it.";
    a.points = 0;
    a.rule.type = RuleType::Flag;
    a.rule.paths = {"_test_read"};   // never found: the value is 0, and 0 meets a target of 0
    a.rule.target = 0;
    a.rule.showProgress = false;
    g.achs.push_back(std::move(a));
}

static void universalFromJson(cJSON* root, std::vector<Achievement>& perGame, std::vector<Achievement>& global, std::string& errors) {
    perGame.clear();
    global.clear();
    std::string e;
    parseAchList(cJSON_GetObjectItemCaseSensitive(root, "per_game"), perGame, e);
    parseAchList(cJSON_GetObjectItemCaseSensitive(root, "global"), global, e);
    if (!e.empty()) errors += "universal.json: " + e;
}

void loadUniversal(const std::string& path, std::vector<Achievement>& perGame, std::vector<Achievement>& global, std::string& errors) {
    cJSON* root = loadJson(path);
    if (!root) return;
    universalFromJson(root, perGame, global, errors);
    cJSON_Delete(root);
}

bool parseUniversal(const char* text, std::vector<Achievement>& perGame, std::vector<Achievement>& global, std::string& errors) {
    cJSON* root = text ? cJSON_Parse(text) : nullptr;
    if (!root) return false;
    universalFromJson(root, perGame, global, errors);
    cJSON_Delete(root);
    return true;
}

std::vector<const Achievement*> playStatsMet(const std::vector<Achievement>& achs, double hours, double launches,
                                             const std::set<std::string>& done) {
    std::vector<const Achievement*> out;
    for (const Achievement& a : achs) {
        if (!isPlayStatsRule(a.rule.type) || done.count(a.id)) continue;
        double v = a.rule.type == RuleType::PlaytimeHours ? hours : launches;
        if (v + 1e-9 >= a.rule.target) out.push_back(&a);
    }
    return out;
}

// ---------------------------------------------------------------- evaluation
static double ruleValueOnSave(const Rule& r, const GamedataSave& s) {
    double total = 0;
    for (uint32_t h : r.hashes) {
        uint32_t raw;
        if (!s.get(h, raw)) continue;
        double v;
        if (r.isFloat) { float f; memcpy(&f, &raw, 4); v = f; }
        else v = (double)(int32_t)raw;
        bool hit = r.hasEquals ? raw == r.equals : raw != 0;
        if (r.type == RuleType::Count) total += hit ? 1 : 0;
        else if (r.type == RuleType::Sum) total += v;
        else return r.hasEquals ? (hit ? 1 : 0) : v;   // Flag: single value
    }
    return total;
}

static std::string fmtd(double v) {
    char b[32];
    if (v == (long long)v) snprintf(b, sizeof(b), "%lld", (long long)v);
    else snprintf(b, sizeof(b), "%.2f", v);
    return b;
}

// "find": where each text ends in the `size` bytes that `read` gives, or -1. Whole words only ("Goal_1" is not in "Goal_10"):
// no letter, digit or _ right before or after it. In pieces, so the live module can search a file bigger than its memory,
// and all the texts in one pass: a list of 200 names reads a file of 1 MB once, not 200 times.
struct FindText { std::string bytes; bool wide; int64_t end; };   // wide: UTF-16
template <class Read>
static void findWordEnds(std::vector<FindText>& texts, uint64_t size, const Read& read) {
    auto word = [](uint8_t c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
    // texts that start with the same byte, and what they all start with: names of a list mostly share it ("chal_")
    struct Group { std::string prefix; std::vector<size_t> members; };
    std::vector<Group> groups;
    int groupOf[256];
    std::fill(groupOf, groupOf + 256, -1);
    size_t longest = 0, left = 0;
    for (size_t i = 0; i < texts.size(); i++) {
        const std::string& t = texts[i].bytes;
        texts[i].end = -1;
        if (t.empty()) continue;
        left++;
        longest = std::max(longest, t.size());
        int& g = groupOf[(uint8_t)t[0]];
        if (g < 0) { g = (int)groups.size(); groups.push_back(Group{t, {}}); }
        std::string& p = groups[g].prefix;
        size_t same = 0;
        while (same < p.size() && same < t.size() && p[same] == t[same]) same++;
        p.resize(same);
        groups[g].members.push_back(i);
    }
    const size_t before = 2, after = 2;   // the character next to a text: up to 2 bytes
    std::vector<uint8_t> piece;
    for (uint64_t base = 0, from = 0; left && from < size;) {   // from: the first place not looked at yet
        base = from > before ? from - before : 0;
        const size_t len = (size_t)std::min<uint64_t>(size - base, 16 * 1024);
        piece.resize(len);
        if (!read(base, piece.data(), len)) { for (FindText& t : texts) t.end = -1; return; }
        const bool last = base + len >= size;
        const size_t stop = last ? len : len - longest - after;
        size_t p = (size_t)(from - base);
        for (; p < stop && left; p++) {
            const int g = groupOf[piece[p]];
            if (g < 0) continue;
            const Group& G = groups[g];
            if (len - p < G.prefix.size() || memcmp(&piece[p], G.prefix.data(), G.prefix.size()) != 0) continue;
            for (size_t m : G.members) {
                FindText& t = texts[m];
                const size_t n = t.bytes.size();
                if (t.end >= 0 || len - p < n || memcmp(&piece[p], t.bytes.data(), n) != 0) continue;
                const size_t e = p + n;
                if (t.wide ? (p >= 2 && !piece[p - 1] && word(piece[p - 2])) || (e + 1 < len && !piece[e + 1] && word(piece[e]))
                           : (p >= 1 && word(piece[p - 1])) || (e < len && word(piece[e]))) continue;
                t.end = (int64_t)(base + e);
                left--;
            }
        }
        if (last) break;
        from = base + stop;
    }
}

// "item": entry `index` of the list "[ 1, , 0, true ]" written as text at `at` (only spaces, quotes, ':' or '=' before the '[').
// A blank or missing entry, a text or a list in it: 0.
template <class Read>
static double textListItem(int index, uint64_t at, uint64_t size, const Read& read) {
    const uint64_t end = std::min<uint64_t>(size, at + 64 * 1024);
    uint8_t b[512];
    bool inside = false;
    int i = 0;
    std::string v;
    while (at < end) {
        const size_t n = (size_t)std::min<uint64_t>(end - at, sizeof(b));
        if (!read(at, b, n)) return 0;
        at += n;
        for (size_t k = 0; k < n; k++) {
            const char c = (char)b[k];
            const bool space = c == ' ' || c == '\t' || c == '\r' || c == '\n';
            if (!inside) {
                if (c == '[') inside = true;
                else if (!space && c != ':' && c != '=' && c != '"') return 0;
                continue;
            }
            if (c == '[' || c == '{' || c == '"') return 0;   // not a plain list of values
            if (c != ',' && c != ']') { if (i == index && !space && v.size() < 32) v += c; continue; }
            if (i == index) {
                if (v == "true") return 1;
                char* e = nullptr;
                const double d = v.empty() ? 0 : strtod(v.c_str(), &e);
                return e && !*e && d > 0 && d <= 4294967295.0 ? d : 0;
            }
            if (c == ']') return 0;
            i++;
        }
    }
    return 0;
}

// "json_path": the numbers at `path` in the JSON list or object at `at` (only spaces, quotes, ':' or '=' before it; 64 KB at
// most). Nothing when there is none, or when it is cut or broken.
template <class Read>
static std::vector<double> jsonAfterText(const std::string& path, uint64_t at, uint64_t size, const Read& read) {
    std::vector<double> out;
    const uint64_t end = std::min<uint64_t>(size, at + 64 * 1024);
    std::vector<uint8_t> text;
    uint8_t b[512];
    int depth = 0;
    bool quoted = false, escaped = false, whole = false;
    while (at < end && !whole) {
        const size_t n = (size_t)std::min<uint64_t>(end - at, sizeof(b));
        if (!read(at, b, n)) return out;
        at += n;
        for (size_t k = 0; k < n && !whole; k++) {
            const char c = (char)b[k];
            if (!depth && c != '[' && c != '{') {
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ':' || c == '=' || c == '"') continue;
                return out;
            }
            text.push_back(b[k]);
            if (quoted) {
                if (escaped) escaped = false;
                else if (c == '\\') escaped = true;
                else if (c == '"') quoted = false;
            } else if (c == '"') quoted = true;
            else if (c == '[' || c == '{') depth++;
            else if (c == ']' || c == '}') whole = --depth == 0;
        }
    }
    JsonDoc doc;
    std::vector<BymlValue> found;
    if (!whole || !doc.parse(std::move(text)) || !doc.query(path, found)) return out;
    for (const BymlValue& v : found)
        if (v.kind == BymlValue::Bool || v.kind == BymlValue::Int || v.kind == BymlValue::Float) out.push_back(v.num);
    return out;
}

// Where the anchor's bytes are, or -1 with `why`. The whole file is read (in pieces): a second place refuses the save.
template <class Read>
static int64_t findAnchor(const SaveAnchor& a, uint64_t size, const Read& read, std::string& why) {
    const size_t n = a.bytes.size();
    size_t key = 0;   // the byte to look for first: a known one, not 0 when there is one (saves are full of zeros)
    while (key < n && !(a.known[key] && a.bytes[key])) key++;
    if (key == n) { key = 0; while (!a.known[key]) key++; }
    int64_t at = -1;
    std::vector<uint8_t> piece;
    for (uint64_t base = 0; base + n <= size;) {
        const size_t len = (size_t)std::min<uint64_t>(size - base, 16 * 1024);
        piece.resize(len);
        if (!read(base, piece.data(), len)) { why = "can't be searched"; return -1; }
        const uint8_t *p = piece.data(), *first = p + key, *last = p + (len - n) + key;
        while (first <= last && (first = (const uint8_t*)memchr(first, a.bytes[key], (size_t)(last - first) + 1))) {
            const uint8_t* start = first++ - key;
            size_t i = 0;
            while (i < n && (!a.known[i] || start[i] == a.bytes[i])) i++;
            if (i < n) continue;
            if (at >= 0) { why = "its values are not clear (pattern found twice)"; return -1; }
            at = (int64_t)(base + (uint64_t)(start - p));
        }
        if (base + len >= size) break;
        base += len - n + 1;   // the next piece starts where a place cut by this one can begin
    }
    if (at < 0) why = "its values were not found";
    return at;
}

// Fixed-offset little-endian saves (Smash Ultimate system_data.bin, MK8D userdata.dat).
static void evaluateBinary(Game& g, SaveSource& src) {
    if (!src.open(g.id)) {
        g.debug.push_back("Save " + src.lastError());
        g.saveStatus = SaveStatus::NoSave;
        return;
    }
    g.debug.push_back("Save mounted (read-only).");
    const bool stream = src.streaming();
    // every recognised file (save slots): each achievement takes its best value over them, like the tree readers
    // A "slots" file gives one BinFile per valid slot: offsets are relative to `base`, limited to the slot's size.
    struct BinFile { std::string name, file; uint64_t base, size; int buf; int64_t shift; };   // buf: index in bufs (app only)
    std::vector<std::vector<uint8_t>> bufs;   // whole files (app only), shared by their slots
    std::vector<BinFile> usable;
    for (const std::string& f : expandSaveFiles(g.saveFiles, src)) {
        std::vector<uint8_t> buf;
        uint64_t size = 0;
        if (stream) {
            if (!src.fileSize(f, size)) { g.debug.push_back("  " + f + ": not present"); continue; }
            if (!g.magic.empty()) {
                buf.resize(g.magic.size());
                if (size < g.magic.size() || !src.readAt(f, 0, buf.data(), buf.size())) buf.clear();
            }
        } else {
            if (!src.readAll(f, buf)) { g.debug.push_back("  " + f + ": not present"); continue; }
            size = buf.size();
        }
        std::string why;
        const SaveVersion* other = nullptr;
        for (const SaveVersion& v : g.otherVersions) if (v.fileSize == size) other = &v;
        int64_t shift = other ? other->shift : 0;
        const bool magicOk = g.magic.empty() || (buf.size() >= g.magic.size() && memcmp(buf.data(), g.magic.data(), g.magic.size()) == 0);
        bool anchored = false;   // an unknown size: the anchor can still tell where the values are
        std::string anchorWhy;
        if (g.fileSize && size != g.fileSize && !other && magicOk && !g.anchor.bytes.empty()) {
            const int64_t at = findAnchor(g.anchor, size, [&](uint64_t off, uint8_t* out, size_t n) {
                if (stream) return src.readAt(f, off, out, n);
                memcpy(out, buf.data() + off, n);
                return true;
            }, anchorWhy);
            anchored = at >= 0;
            if (anchored) shift = at - (int64_t)g.anchor.offset;
        }
        if (g.fileSize && size != g.fileSize && !other && !anchored) {
            why = "size " + std::to_string(size) + ", expected " + std::to_string(g.fileSize);
            for (const SaveVersion& v : g.otherVersions) why += " or " + std::to_string(v.fileSize);
            why += " (other game version?)";
            if (!anchorWhy.empty()) why += ", " + anchorWhy;
        } else if (!magicOk)
            why = "header is not '" + g.magic + "'";
        if (!why.empty()) { g.otherVersion = true; g.debug.push_back("  " + f + ": " + why + " -> NOT RECOGNISED"); continue; }
        int bi = -1;
        if (!stream) { bufs.push_back(std::move(buf)); bi = (int)bufs.size() - 1; }
        auto layout = g.slots.find(f);
        if (layout == g.slots.end()) {
            g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes" + (other ? " (another version of the game)" : anchored ? " (new version of the game: values found " + std::to_string(shift) + " bytes further)" : "") + " -> OK");
            usable.push_back(BinFile{f, f, 0, size, bi, shift});
            continue;
        }
        const SlotLayout& L = layout->second;
        int found = 0;
        for (int i = 0; i < L.count; i++) {
            uint64_t start = L.base + (uint64_t)i * L.stride;
            if (start >= size) break;
            uint64_t len = std::min<uint64_t>(L.stride, size - start);
            auto readSlot = [&](uint32_t off, void* out, size_t n) {
                if ((uint64_t)off + n > len) return false;
                if (stream) return src.readAt(f, start + off, out, n);
                memcpy(out, &bufs[bi][start + off], n);
                return true;
            };
            if (!L.magic.empty()) {
                std::string m(L.magic.size(), '\0');
                if (!readSlot(0, &m[0], m.size()) || m != L.magic) continue;
            }
            if (L.hasCheck) {
                uint8_t b[4] = {0, 0, 0, 0};
                if (!readSlot(L.checkOffset, b, L.checkSize)) continue;
                uint32_t v = 0;
                for (int k = 0; k < L.checkSize; k++) v |= (uint32_t)b[k] << (8 * (g.bigEndian ? L.checkSize - 1 - k : k));
                if (v < L.checkMin || (L.checkMax > 0 && v > L.checkMax)) continue;
            }
            usable.push_back(BinFile{f + " slot " + std::to_string(i), f, start, len, bi, shift});
            found++;
        }
        g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes, " + std::to_string(found) + " save slot(s) -> " +
                          (found ? "OK" : "NONE"));
    }
    if (usable.empty()) {
        src.close();
        g.saveStatus = SaveStatus::Unreadable;
        g.debug.push_back("No usable save file: nothing is unlocked from the save (safety).");
        return;
    }
    g.saveStatus = SaveStatus::Ok;
    g.debug.push_back("");
    g.debug.push_back("Achievement values:");
    // File (slot) by file, every achievement on it: each slot is read once. Streaming (live module): a slot that
    // fits in memory is read in one piece, instead of one read per value spread over a big file (Kingdom Hearts:
    // ~100 slots in 18 MB, which missed the save image cache on almost every value).
    struct Acc { double best = 0; int bestFile = -1; bool anyBad = false, allSkipped = true; std::string skipNote; };
    std::vector<Acc> accs(g.achs.size());
    std::vector<uint8_t> slotBuf;
    std::vector<FindText> texts;             // the "find" texts of the list, each once
    std::vector<int> textOf(g.achs.size(), -1);
    std::map<std::string, int> textIndex;
    for (size_t ai = 0; ai < g.achs.size(); ai++) {
        const Rule& r = g.achs[ai].rule;
        if (!isSaveRule(r.type) || r.find.empty()) continue;
        std::string t = r.find;
        if (r.findUtf16) { t.clear(); for (char c : r.find) { t += c; t += '\0'; } }
        auto it = textIndex.emplace((r.findUtf16 ? "w" : "b") + t, (int)texts.size());
        if (it.second) texts.push_back(FindText{t, r.findUtf16, -1});
        textOf[ai] = it.first->second;
    }
    const bool anyFind = !texts.empty();   // the file is searched, then read here and there: worth reading it once
    for (size_t fi = 0; fi < usable.size(); fi++) {
        const BinFile& bf = usable[fi];
        const uint8_t* mem = stream ? nullptr : bufs[bf.buf].data() + bf.base;
        if (stream && (g.slots.count(bf.file) || anyFind) && bf.size <= 512 * 1024 &&
            src.memoryAvailable() > bf.size + 128 * 1024) {
            slotBuf.resize((size_t)bf.size);
            if (src.readAt(bf.file, bf.base, slotBuf.data(), slotBuf.size())) mem = slotBuf.data();
        }
        auto readLe = [&](uint64_t at, int size, uint32_t& v) {
            const int64_t off = (int64_t)at + bf.shift;
            if (off < 0 || (uint64_t)off + size > bf.size) return false;
            uint8_t b[4] = {0, 0, 0, 0};
            if (mem) memcpy(b, mem + off, size);
            else if (!src.readAt(bf.file, bf.base + off, b, size)) return false;
            v = 0;
            for (int i = 0; i < size; i++) v |= (uint32_t)b[i] << (8 * (g.bigEndian ? size - 1 - i : i));
            return true;
        };
        auto readRaw = [&](uint64_t off, uint8_t* out, size_t n) {
            if (mem) { memcpy(out, mem + off, n); return true; }
            return src.readAt(bf.file, bf.base + off, out, n);
        };
        if (anyFind) findWordEnds(texts, bf.size, readRaw);
        for (size_t ai = 0; ai < g.achs.size(); ai++) {
            const Achievement& a = g.achs[ai];
            RuleType t = a.rule.type;
            if (!isSaveRule(t)) continue;
            if (!a.rule.file.empty() && a.rule.file != bf.file) continue;
            Acc& acc = accs[ai];
            double& best = acc.best;
            int& bestFile = acc.bestFile;
            bool& anyBad = acc.anyBad;
            bool& allSkipped = acc.allSkipped;
            std::string& skipNote = acc.skipNote;
            if (a.rule.hasNeeds) {
                uint32_t nv = 0;
                if (!readLe(a.rule.needsOffset, a.rule.needsSize, nv) || nv < a.rule.needsMin) {
                    skipNote = "not in this save: needs " + fmtd(a.rule.needsMin) + ", has " + std::to_string(nv);
                    continue;
                }
            }
            allSkipped = false;
            double total = 0;
            bool bad = false;
            auto useValue = [&](uint32_t v, uint32_t mask) {
                if (a.rule.maxSane > 0 && v > a.rule.maxSane) { bad = true; return; }
                if (a.rule.hasEquals) v = (mask ? v & mask : v) == a.rule.equals ? 1 : 0;   // "equals": 1 when the value is exactly that (a class id, a mode)
                else if (a.rule.bits) v = (uint32_t)__builtin_popcount(mask ? v & mask : v);
                else if (mask) v = (v & mask) ? 1 : 0;
                if (t == RuleType::Count) total += v ? 1 : 0;
                else total += v;
            };
            auto addValue = [&](uint64_t off, uint32_t mask) {
                uint32_t v = 0;
                if (readLe(off, a.rule.size, v)) useValue(v, mask);
                else bad = true;
            };
            uint64_t from = 0;   // "find": offsets start at the end of the text. Text not there: 0, not a bad value
            if (!a.rule.find.empty()) {
                const int64_t at = texts[textOf[ai]].end;
                if (at < 0) { if (bestFile < 0) bestFile = (int)fi; continue; }
                from = (uint64_t)at;
                if (a.rule.item >= 0) useValue((uint32_t)textListItem(a.rule.item, from, bf.size, readRaw), a.rule.mask);
                else if (!a.rule.jsonPath.empty()) {
                    for (double x : jsonAfterText(a.rule.jsonPath, from, bf.size, readRaw)) {
                        if ((a.rule.hasEachMin && x < a.rule.eachMin) || (a.rule.hasEachBelow && !(x < a.rule.eachBelow))) continue;
                        if (t == RuleType::Count && (a.rule.hasEachMin || a.rule.hasEachBelow)) x = 1;   // each value that passes
                        useValue(x > 0 && x <= 4294967295.0 ? (uint32_t)x : 0, a.rule.mask);
                    }
                }
                else if (a.rule.offsets.empty()) total = 1;
            }
            for (size_t oi = 0; oi < a.rule.offsets.size(); oi++)
                addValue(a.rule.find.empty() ? a.rule.offsets[oi] : from + a.rule.offsets[oi] - bf.shift, oi < a.rule.masks.size() ? a.rule.masks[oi] : a.rule.mask);
            for (const Rule::Range& r : a.rule.ranges)
                for (uint32_t k = 0; k < r.count && !bad; k++) {
                    const uint64_t off = r.start + (uint64_t)k * r.stride;
                    if (off > UINT32_MAX) bad = true;
                    else addValue(off, a.rule.mask);
                }
            if (bad) { anyBad = true; continue; }   // a suspicious value never unlocks anything
            if (bestFile < 0 || total > best) { best = total; bestFile = (int)fi; }
        }
    }
    std::vector<uint8_t>().swap(slotBuf);
    for (size_t ai = 0; ai < g.achs.size(); ai++) {
        Achievement& a = g.achs[ai];
        if (!isSaveRule(a.rule.type)) continue;
        const Acc& acc = accs[ai];
        a.value = acc.best;
        std::string line = "  " + a.id + ": " + fmtd(a.value) + " / " + fmtd(a.rule.target);
        line += a.value + 1e-9 >= a.rule.target ? "  [MET]" : "  [not yet]";
        if (acc.bestFile >= 0 && usable.size() > 1 && acc.best > 0) line += "  in " + usable[acc.bestFile].name;
        if (acc.allSkipped && !acc.skipNote.empty()) line += "  [" + acc.skipNote + "]";
        if (acc.anyBad) line += "  !! value out of range: offset probably moved in a game update";
        g.debug.push_back(line);
    }
    src.close();
}

// ---------------------------------------------------------------- BYML reader (Super Mario Odyssey File*.bin, ...)
// Value of a rule on one document: flag/value -> largest matched value, count -> matched values that
// are truthy (or equal to `equals`), sum -> sum of matched values. `found` = paths that matched something.
// Works for any path-addressed document (BymlDoc, JsonDoc).
template <class Doc>
double treeRuleValue(const Rule& rule, const Doc& doc, size_t& found) {
    double total = 0, best = 0;
    bool any = false;
    found = 0;
    if (rule.diff && rule.paths.size() == 2) {   // paths[0][i] - paths[1][i]
        std::vector<BymlValue> a, b;
        const bool fa = doc.query(rule.paths[0], a) && !a.empty(), fb = doc.query(rule.paths[1], b) && !b.empty();
        found = (fa ? 1 : 0) + (fb ? 1 : 0);
        for (size_t i = 0; fa && fb && i < a.size() && i < b.size(); i++) {
            const double x = a[i].num - b[i].num;
            if ((rule.hasEachMin && x < rule.eachMin) || (rule.hasEachBelow && !(x < rule.eachBelow))) continue;
            if (rule.type == RuleType::Count) total += (rule.hasEachMin || rule.hasEachBelow) ? 1 : (x != 0 ? 1 : 0);
            else if (rule.type == RuleType::Sum) total += x;
            else if (!any || x > best) best = x;
            any = true;
        }
        return rule.type == RuleType::Flag ? best : total;
    }
    for (const std::string& p : rule.paths) {
        std::vector<BymlValue> vals;
        if (!doc.query(p, vals) || vals.empty()) continue;
        found++;
        for (const BymlValue& v : vals) {
            double x;
            if (rule.hasEqualsStr) {
                BymlValue w = v;
                bool eq;
                if (w.kind == BymlValue::String) eq = w.str == rule.equalsStr;
                else if (rule.equalsStr == "true") eq = w.num == 1;
                else if (rule.equalsStr == "false") eq = w.num == 0;
                else eq = w.num == strtod(rule.equalsStr.c_str(), nullptr);
                x = eq ? 1 : 0;
            } else {
                x = v.kind == BymlValue::String ? (v.str.empty() ? 0 : 1) : v.num;
            }
            const bool filtered = rule.hasEachMin || rule.hasEachBelow;
            if ((rule.hasEachMin && x < rule.eachMin) || (rule.hasEachBelow && !(x < rule.eachBelow))) continue;
            if (rule.type == RuleType::Count) total += filtered ? 1 : (rule.hasEqualsStr ? x : (v.truthy() ? 1 : 0));
            else if (rule.type == RuleType::Sum) total += x;
            else if (!any || x > best) best = x;
            any = true;
        }
    }
    return rule.type == RuleType::Flag ? best : total;
}

// First "requires" condition that fails on this document (nullptr: all hold). Value = largest at the path, missing = 0.
template <class Doc>
const Rule::Require* failedRequire(const Rule& rule, const Doc& doc) {
    for (const Rule::Require& c : rule.reqs) {
        std::vector<BymlValue> vals;
        double v = 0;
        bool any = false;
        if (doc.query(c.path, vals))
            for (const BymlValue& w : vals) {
                double x = w.kind == BymlValue::String ? (w.str.empty() ? 0 : 1) : w.num;
                if (!any || x > v) v = x;
                any = true;
            }
        if ((c.hasMin && v < c.min) || (c.hasBelow && !(v < c.below))) return &c;
    }
    return nullptr;
}

static std::string describeDoc(const BymlDoc& d) {
    if (d.streamed()) return "BYML v" + std::to_string(d.version()) + (d.bigEndian() ? " BE" : " LE") + " (read in pages, " + std::to_string(d.pageReads()) + " page reads)";
    char info[64];
    snprintf(info, sizeof(info), "BYML v%d %s at 0x%zX", d.version(), d.bigEndian() ? "BE" : "LE", d.base());
    return info;
}
static std::string describeDoc(const JsonDoc& d) { return "JSON, " + std::to_string(d.topLevelCount()) + " top-level entries"; }
static std::string describeDoc(const GvasDoc& d) {
    return "GVAS " + d.info.summary + (d.info.skipped ? ", " + std::to_string(d.info.skipped) + " value(s) not decoded" : "");
}
static std::string describeDoc(const NrbfDoc& d) { return "NRBF, " + d.info.summary; }
static std::string describeDoc(const SgbDoc& d) { return d.info.summary; }
static std::string describeDoc(const DeltaruneDoc& d) { return d.info.summary; }
static std::string describeDoc(const DrifterDoc& d) { return d.info.summary; }
static std::string describeDoc(const FezDoc& d) { return d.info.summary; }
static std::string describeDoc(const MhriseDoc& d) { return d.info.summary; }
static std::string describeDoc(const LuaDoc& d) { return d.info.summary; }
static std::string describeDoc(const XmlDoc& d) { return d.info.summary; }
static std::string describeDoc(const TheatrhythmDoc& d) { return d.info.summary; }
static std::string describeDoc(const RpgMakerDoc& d) { return d.info.summary; }
static std::string describeDoc(const GameMakerDoc& d) { return d.info.summary; }
static std::string describeDoc(const Es3Doc& d) { return d.info.summary; }

// Rough peak memory of a parsed document per byte of file (BymlDoc keeps the file; the others build
// a cJSON tree, ~10 bytes of tree per byte of text, more for dense binary formats).
static size_t memoryFactor(const BymlDoc*) { return 1; }
static size_t memoryFactor(const JsonDoc*) { return 12; }
static size_t memoryFactor(const GvasDoc*) { return 2; }   // live module: only the rule values are built, and it fails cleanly past its budget (AES saves: + a decrypted copy)
static size_t memoryFactor(const NrbfDoc*) { return 1; }   // streaming (live module): pruned, and it fails cleanly past its budget
static size_t memoryFactor(const SgbDoc*) { return 160; }   // LZ4 (x4..x40) then a Lua state tree
static size_t memoryFactor(const XmlDoc*) { return 2; }   // streaming (live module): only the rule values are built, and it fails cleanly past its budget
static size_t memoryFactor(const LuaDoc*) { return 12; }   // raw DEFLATE (~x3..x10) then only the rule values (the text is kept whole)
static size_t memoryFactor(const DrifterDoc*) { return 6; }   // gzip (~x4) of .NET streams, only the rule values of the Global object are kept
static size_t memoryFactor(const FezDoc*) { return 2; }   // a handful of values and the achievement ids
static size_t memoryFactor(const MhriseDoc*) { return 2; }   // read in pieces in the live module
static size_t memoryFactor(const DeltaruneDoc*) { return 3; }   // parsed JSON text (~1x) + a small tree (flags kept sparse)
static size_t memoryFactor(const RpgMakerDoc*) { return 48; }   // LZString / zlib (x3..x10) then a JSON tree
static size_t memoryFactor(const GameMakerDoc*) { return 16; }
static size_t memoryFactor(const TheatrhythmDoc*) { return 4; }   // pre-check only: the reader checks its real need after decrypting
static size_t memoryFactor(const Es3Doc*) { return 14; }   // decrypted copy + JSON tree
// (live module: only the rule values are built, ~2.3 MB peak for musicBackup.inf instead of ~11 MB)

// Password of an encrypted save ("key_file"), given to the readers that need one.
static std::string g_keyDir;
static std::vector<std::string> g_metaDirs;
void setSaveKeyDir(const std::string& dir) { g_keyDir = dir; }
void setSaveKeySearchDirs(const std::vector<std::string>& dirs) { g_metaDirs = dirs; }
static GameFileOpener g_gameReader;
void setSaveKeyGameReader(GameFileOpener fn) { g_gameReader = std::move(fn); }
static std::set<uint64_t> g_keySearched;   // live module: each game's files are searched once per boot

// No password file yet -> read the game's global-metadata.dat from the installed game, else from a dump (nxdumptool,
// or copied to the keys folder), find the password in it with one of the save files, and save it as the key file.
// Easy Save 3 games ("es3"): same, with the game's resources.assets (it holds the ES3Defaults settings).
// Game files are read in pieces, so the live module (small heap) does it too, as soon as the game closes:
// nothing to dump, nothing to do in the app. The module only searches Easy Save 3 games (a THEATRHYTHM save needs
// ~11 MB to confirm a password) and each game once per boot.
static std::string findKeyFromGame(Game& g, SaveSource& src, const std::string& keyPath) {
    const bool es3 = g.reader == "es3";
    const bool aes = g.decrypt == "aes-ecb";   // the key is a string of the game's code (exefs "main"); the app only: the module reads the key file
    if (g.reader != "theatrhythm" && !es3 && !aes) return "";
    if (src.streaming()) {
        if (!es3 || !g_keySearched.insert(g.id).second) return "";
    }
    const char* fileName = aes ? "main" : es3 ? "resources.assets" : "global-metadata.dat";
    std::vector<uint8_t> save;
    for (const std::string& f : expandSaveFiles(g.saveFiles, src)) {
        if (src.streaming()) {   // module: only a small save is read whole
            uint64_t sz = 0;
            if (!src.fileSize(f, sz) || sz > (2u << 20)) continue;
        }
        if (src.readAll(f, save)) break;
    }
    if (save.empty()) return "";
    auto tryFile = [&](const std::string& label, const ByteReader& rd, uint64_t size) -> std::string {
        std::string pw;
        int idx = -1;
        bool found = aes ? aesSaveFindKeyIn(rd, size, save.data(), save.size(), (size_t)std::max(g.decryptSkip, 0), g.decryptHeaderless, pw)
                   : es3 ? es3FindPasswordIn(rd, size, save.data(), save.size(), pw)
                         : theatrhythmFindPasswordIn(rd, size, save.data(), save.size(), pw, &idx);
        if (!found) {
            g.debug.push_back("Password search: " + label + " -> no string decrypts this save (other game or version?)");
            return "";
        }
        makeDirs(g_keyDir);
        bool saved = writeFile(keyPath, pw);
        g.debug.push_back("Password found in " + label + (idx >= 0 ? " (string #" + std::to_string(idx) + ")" : std::string()) +
                          (saved ? ", saved to " + keyPath : ", but " + keyPath + " could not be written"));
        return pw;
    };
    // 1. the installed game itself: nothing to dump
    if (g_gameReader) {
        std::string rel = aes ? "exefs:main" : es3 ? "Data/resources.assets" : "Data/Managed/Metadata/global-metadata.dat", why;
        GameFile gf;
        if (g_gameReader(g.id, rel, gf, why)) {
            std::string pw = tryFile("the installed game (" + rel + ", " + std::to_string(gf.size) + " bytes)", gf.read, gf.size);
            if (gf.close) gf.close();
            if (!pw.empty()) return pw;
        } else {
            g.debug.push_back("Password search: can't read " + rel + " from the installed game (" + why + ")");
        }
    }
    // 2. a dump (nxdumptool output, or the file copied to the keys folder)
    std::vector<std::string> metas;
    for (const std::string& root : g_metaDirs) findFilesNamed(root, fileName, metas);
    for (const std::string& m : metas) {
        FILE* fp = fopen(m.c_str(), "rb");
        if (!fp) continue;
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        ByteReader rd = [fp](uint64_t off, void* buf, size_t len) {
            return fseek(fp, (long)off, SEEK_SET) == 0 && fread(buf, 1, len, fp) == len;
        };
        std::string pw = sz > 0 ? tryFile(m, rd, (uint64_t)sz) : "";
        fclose(fp);
        if (!pw.empty()) return pw;
    }
    return "";
}
template <class Doc> static void giveKey(Doc&, const std::string&) {}
static void giveKey(TheatrhythmDoc& d, const std::string& k) { d.password = k; }
static void giveKey(Es3Doc& d, const std::string& k) { d.password = k; }
// Live module (small heap): readers that can, build only what the rule paths reach, within `budget` bytes.
template <class Doc> static void givePruning(Doc&, const std::vector<std::string>&, size_t) {}
static void givePruning(TheatrhythmDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
static void givePruning(NrbfDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
static void givePruning(GvasDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
static void givePruning(XmlDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
static void givePruning(LuaDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
static void givePruning(DrifterDoc& d, const std::vector<std::string>& paths, size_t budget) { d.keepPaths = paths; d.memoryBudget = budget; }
// Live module: readers that read a file in pieces and keep only the rule values, so any save size fits.
// The others read the whole file; when it doesn't fit, the module heap is grown for it (SaveSource::reserveMemory).
typedef std::function<bool(uint64_t, void*, size_t)> ReadFn;
template <class Doc> static bool readsInPieces(const Doc*) { return false; }
static bool readsInPieces(const SgbDoc*) { return true; }
static bool readsInPieces(const BymlDoc*) { return true; }
static bool readsInPieces(const DeltaruneDoc*) { return true; }   // the derived values only, from a window over the file
static bool readsInPieces(const MhriseDoc*) { return true; }   // the start of the file only
static bool readsInPieces(const GvasDoc*) { return true; }   // Unreal: a window over the file, only the rule values built
static bool readsInPieces(const JsonDoc*) { return true; }   // only plain JSON (GVAS, NRBF... derive from JsonDoc)
template <class Doc> static bool parseInPieces(Doc&, const ReadFn&, uint64_t, const std::vector<std::string>&, size_t) { return false; }
static bool parseInPieces(SgbDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>& paths, size_t avail) {
    size_t budget = avail > 160 * 1024 ? avail - 160 * 1024 : 1;   // the reader itself takes ~100 KB
    return d.parseStream(rd, size, paths, budget);
}
// DELTARUNE: a window over the file; the trophies are derived from the facts of each chapter file as it is read.
static bool parseInPieces(DeltaruneDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>& paths, size_t avail) {
    size_t budget = avail > 32 * 1024 ? avail - 32 * 1024 : 1;
    return d.parseStream(rd, size, paths, budget);
}
// Monster Hunter Rise: the awards are near the start of the save, the rest isn't read.
static bool parseInPieces(MhriseDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>&, size_t avail) {
    size_t budget = avail > 32 * 1024 ? avail - 32 * 1024 : 1;
    return d.parseStream(rd, size, budget);
}
// Unreal GVAS (OCTOPATH, Poppy Playtime...): a 64 KB window, properties nobody needs are skipped with a seek.
static bool parseInPieces(GvasDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>& paths, size_t avail) {
    size_t budget = avail > 32 * 1024 ? avail - 32 * 1024 : 1;
    return d.parseStream(rd, size, paths, budget);
}
// Plain JSON (Hollow Knight, Unity games...): read 16 KB at a time, only the rule values are built.
static bool parseInPieces(JsonDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>& paths, size_t avail) {
    size_t budget = avail > 64 * 1024 ? avail - 64 * 1024 : 1;
    return d.parseStream(rd, size, paths, budget);
}
// BYML (Super Mario Odyssey, ~2 MB per file): offsets everywhere, so the file is read in 16 KB pages as the
// rule paths are walked; every path is walked here once (results kept by the document) to catch read errors.
static bool parseInPieces(BymlDoc& d, const ReadFn& rd, uint64_t size, const std::vector<std::string>& paths, size_t avail) {
    size_t budget = avail > 96 * 1024 ? avail - 96 * 1024 : 1;
    if (!d.parseStream(rd, size, budget)) return false;
    std::vector<BymlValue> v;
    for (const std::string& p : paths) { v.clear(); d.query(p, v); }
    if (d.readFailed()) { d.error = "read error"; return false; }
    return true;
}

// Best value of each achievement over the save files (several slots), shared by every reader.
// Files are read and evaluated one at a time, so only one document is in memory.
struct BestValues {
    std::vector<double> best;
    std::vector<int> bestFile;     // -1 = no usable file yet
    std::vector<size_t> foundMax;  // paths / hashes found in the best-covered file
    std::vector<std::string> files;
    void init(size_t n) { best.assign(n, 0); bestFile.assign(n, -1); foundMax.assign(n, 0); files.clear(); }
    void add(size_t i, double v, size_t found) {
        if (bestFile[i] < 0 || v > best[i]) { best[i] = v; bestFile[i] = (int)files.size() - 1; }
        if (found > foundMax[i]) foundMax[i] = found;
    }
};

static void reportValues(Game& g, const BestValues& bv, const char* header, const char* fileLabel, bool paths) {
    g.debug.push_back(std::to_string(bv.files.size()) + " usable save file(s).");
    g.debug.push_back("");
    g.debug.push_back(header);
    for (size_t i = 0; i < g.achs.size(); i++) {
        Achievement& a = g.achs[i];
        if (!isSaveRule(a.rule.type)) continue;
        a.value = bv.best[i];
        std::string line = "  " + a.id + ": " + fmtd(a.value) + " / " + fmtd(a.rule.target);
        line += a.value + 1e-9 >= a.rule.target ? "  [MET]" : "  [not yet]";
        if (bv.bestFile[i] >= 0 && bv.files.size() > 1) line += std::string("  ") + fileLabel + bv.files[bv.bestFile[i]];
        size_t want = paths ? a.rule.paths.size() : a.rule.hashes.size();
        if ((paths ? !bv.files.empty() : true) && bv.foundMax[i] < want)
            line += "  !! " + std::to_string(want - bv.foundMax[i]) + "/" + std::to_string(want) +
                    (paths ? " path(s) not found" : " flag(s) missing in save");
        g.debug.push_back(line);
    }
}

template <class Doc>
static void evaluateTree(Game& g, SaveSource& src) {
    if (!src.open(g.id)) {
        g.debug.push_back("Save " + src.lastError());
        g.saveStatus = SaveStatus::NoSave;
        return;
    }
    g.debug.push_back("Save mounted (read-only).");
    std::string key;
    if (!g.keyFile.empty()) {   // encrypted save: the password is never shipped, the player provides it
        std::string kp = (g_keyDir.empty() ? std::string("keys") : g_keyDir) + "/" + g.keyFile;
        std::vector<uint8_t> kb;
        if (!g_keyDir.empty() && readFile(kp, kb)) key.assign(kb.begin(), kb.end());
        auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0; };
        while (!key.empty() && blank(key.back())) key.pop_back();
        size_t lead = 0;
        while (lead < key.size() && blank(key[lead])) lead++;
        key = key.substr(lead);
        if (key.empty() && !g_keyDir.empty()) key = findKeyFromGame(g, src, kp);
        if (key.empty()) {
            src.close();
            g.saveStatus = SaveStatus::NeedsKey;
            const bool aesKey = g.decrypt == "aes-ecb";
            const char* gameFile = aesKey ? "exefs/main" : g.reader == "es3" ? "Data/resources.assets" : "Data/Managed/Metadata/global-metadata.dat";
            g.debug.push_back("Encrypted save: password file " + kp + " is missing or empty. Save skipped.");
            if (g.reader == "es3")
                g.debug.push_back("  The live module (0.16.0+) looks for it in the installed game by itself: close the game once, then reopen TrophyNX.");
            g.debug.push_back(std::string("  Else, on the Switch: dump the game's ") + (aesKey ? "ExeFS file " : "RomFS file ") + gameFile + " with nxdumptool,");
            g.debug.push_back("  then reopen TrophyNX: it finds the password in sdmc:/nxdumptool and writes the key file itself.");
            g.debug.push_back("  With a phone or PC: imp3r1us.github.io/TrophyNX/#key makes " + g.keyFile + " from that file and a save.");
            return;
        }
        g.debug.push_back("Save password: " + kp + " (" + std::to_string(key.size()) + " bytes).");
    }
    BestValues bv;
    bv.init(g.achs.size());
    std::vector<std::string> rulePaths;
    for (const Achievement& a : g.achs) if (isSaveRule(a.rule.type)) {
        rulePaths.insert(rulePaths.end(), a.rule.paths.begin(), a.rule.paths.end());
        for (const Rule::Require& c : a.rule.reqs) rulePaths.push_back(c.path);
    }
    auto use = [&](Doc& d, const std::string& f, uint64_t size) {
        g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes, " + (g.xorKey.empty() ? "" : "XOR key, ") + describeDoc(d) + " -> OK");
        bv.files.push_back(f);
        for (size_t i = 0; i < g.achs.size(); i++) {
            const Achievement& a = g.achs[i];
            if (!isSaveRule(a.rule.type)) continue;
            if (!a.rule.file.empty() && a.rule.file != f) continue;   // "file": only this save file counts
            size_t found = 0;
            double v = treeRuleValue(a.rule, d, found);
            if (const Rule::Require* c = failedRequire(a.rule, d)) {
                if (v + 1e-9 >= a.rule.target)
                    g.debug.push_back("    " + a.id + ": not counted, requires " + c->path +
                                      (c->hasMin ? " >= " + fmtd(c->min) : "") + (c->hasBelow ? " < " + fmtd(c->below) : ""));
                v = 0;
            }
            bv.add(i, v, found);
        }
    };
    for (const std::string& f : expandSaveFiles(g.saveFiles, src)) {
        if (src.streaming() && readsInPieces((const Doc*)nullptr) && g.unwrap.empty() && g.decrypt.empty()) {
            uint64_t size = 0;
            if (!src.fileSize(f, size)) { g.debug.push_back("  " + f + ": not present"); continue; }
            const std::string& k = g.xorKey;   // e.g. SIGNALIS: undone as the pieces are read
            ReadFn rd = [&src, &f, &k](uint64_t off, void* buf, size_t len) {
                if (!src.readAt(f, off, buf, len)) return false;
                uint8_t* b = (uint8_t*)buf;
                if (!k.empty()) for (size_t i = 0; i < len; i++) b[i] ^= (uint8_t)k[(off + i) % k.size()];
                return true;
            };
            Doc d;
            bool ok = parseInPieces(d, rd, size, rulePaths, src.memoryAvailable());
            if (!ok && d.error.find("not enough memory") != std::string::npos) {   // the rule values alone don't fit: more heap
                size_t want = std::max<size_t>(src.memoryAvailable() * 2, (size_t)4 << 20);
                if (src.reserveMemory(want)) {
                    g.debug.push_back("  " + f + ": " + d.error + " - memory grown to " + std::to_string(src.memoryAvailable() >> 10) + " KB, read again");
                    d = Doc();
                    ok = parseInPieces(d, rd, size, rulePaths, src.memoryAvailable());
                }
            }
            if (!ok) {
                g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes -> NOT RECOGNISED (" + d.error + ")");
                continue;
            }
            use(d, f, size);
            continue;
        }
        if (src.streaming()) {   // background module: don't start what can't fit in its heap
            uint64_t size = 0;
            if (!src.fileSize(f, size)) { g.debug.push_back("  " + f + ": not present"); continue; }
            uint64_t need = size * memoryFactor((const Doc*)nullptr) + size + 128 * 1024;
            size_t avail = src.memoryAvailable();
            if (need > avail && need < ((uint64_t)1 << 31) && src.reserveMemory((size_t)need)) {   // any reader: grow the heap for this file
                g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes, needs ~" + std::to_string(need >> 10) + " KB: memory grown from " +
                                  std::to_string(avail >> 10) + " to " + std::to_string(src.memoryAvailable() >> 10) + " KB");
                avail = src.memoryAvailable();
            }
            if (need > avail) {
                g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes -> SKIPPED (needs ~" + std::to_string(need >> 10) +
                                  " KB, " + std::to_string(avail >> 10) + " KB free even after trying to grow the memory; the app reads it)");
                continue;
            }
        }
        Doc d;
        size_t size = 0;
        bool ok = false, present = true;
        for (int attempt = 0; attempt < 2; attempt++) {
            std::vector<uint8_t> buf;
            if (!src.readAll(f, buf)) { present = false; break; }
            size = buf.size();
            if (g.decrypt == "aes-ecb") {   // e.g. SMT V, Sifu: AES-ECB with a string of the game's code as the key
                std::string ue;
                if (!aesSaveUnwrap(buf, key, (size_t)std::max(g.decryptSkip, 0), g.decryptHeaderless, ue)) { d.error = "decrypt: " + ue; ok = false; break; }
            }
            if (!g.xorKey.empty()) {   // e.g. SIGNALIS: JSON XORed with a fixed phrase
                const std::string& k = g.xorKey;
                for (size_t i = 0; i < buf.size(); i++) buf[i] ^= (uint8_t)k[i % k.size()];
            }
            if (!g.unwrap.empty()) {   // e.g. a gzip / zlib / raw DEFLATE layer around the tree
                std::string ue;
                if (!unwrapLayers(g.unwrap, buf, ue)) { d.error = "unwrap: " + ue; ok = false; break; }
            }
            d = Doc();
            giveKey(d, key);
            if (src.streaming()) givePruning(d, rulePaths, src.memoryAvailable() > size ? src.memoryAvailable() - size : 0);
            ok = d.parse(std::move(buf));
            // the reader found it needs more memory than estimated (any reader): grow the heap once and read again
            if (ok || attempt || !src.streaming() || d.error.find("not enough memory") == std::string::npos) break;
            size_t want = std::max<size_t>(src.memoryAvailable() * 2, (size_t)6 << 20);
            if (!src.reserveMemory(want)) break;
            g.debug.push_back("  " + f + ": " + d.error + " - memory grown to " + std::to_string(src.memoryAvailable() >> 10) + " KB, read again");
        }
        if (!present) { g.debug.push_back("  " + f + ": not present"); continue; }
        if (!ok) {
            g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes -> NOT RECOGNISED (" + d.error + ")");
            continue;
        }
        use(d, f, size);
    }
    src.close();
    g.saveStatus = bv.files.empty() ? SaveStatus::Unreadable : SaveStatus::Ok;
    reportValues(g, bv, "Achievement values (best file):", "", true);
}

static void evaluateHashSave(Game& g, SaveSource& src) {
    if (!src.open(g.id)) {
        g.debug.push_back("Save " + src.lastError());
        g.saveStatus = SaveStatus::NoSave;
        return;
    }
    g.debug.push_back("Save mounted (read-only).");
    const bool stream = src.streaming();
    std::unordered_set<uint32_t> wanted;
    if (stream) for (const Achievement& a : g.achs) if (isSaveRule(a.rule.type)) wanted.insert(a.rule.hashes.begin(), a.rule.hashes.end());
    BestValues bv;
    bv.init(g.achs.size());
    for (const std::string& f : expandSaveFiles(g.saveFiles, src)) {
        GamedataSave s;
        bool ok;
        uint64_t size = 0;
        if (stream) {
            if (!src.fileSize(f, size)) { g.debug.push_back("  " + f + ": not present"); continue; }
            ok = s.parseStream([&](uint64_t off, uint8_t* b, size_t len) { return src.readAt(f, off, b, len); }, size, g.reader, wanted);
        } else {
            std::vector<uint8_t> buf;
            if (!src.readAll(f, buf)) { g.debug.push_back("  " + f + ": not present"); continue; }
            size = buf.size();
            ok = s.parse(std::move(buf), g.reader);
        }
        if (!ok) {
            g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes -> NOT RECOGNISED (unknown header)");
            continue;
        }
        g.debug.push_back("  " + f + ": " + std::to_string(size) + " bytes, " + (s.littleEndian() ? "LE" : "BE") + ", " +
                          std::to_string(s.entryCount()) + (stream ? " pairs (streamed)" : " values") + "  -> OK");
        bv.files.push_back(f);
        for (size_t i = 0; i < g.achs.size(); i++) {
            const Achievement& a = g.achs[i];
            if (!isSaveRule(a.rule.type)) continue;
            size_t found = 0;
            uint32_t raw;
            for (uint32_t h : a.rule.hashes) if (s.get(h, raw)) found++;
            bv.add(i, ruleValueOnSave(a.rule, s), found);
        }
    }
    src.close();
    g.saveStatus = bv.files.empty() ? SaveStatus::Unreadable : SaveStatus::Ok;
    reportValues(g, bv, "Achievement values (best slot):", "slot ", false);
}

// Save kept in a plain folder of the SD card ("sd_save_dir"): ports and recompilations write there, not into the
// console's save data. The wrapped source only supplies the memory limits (the live module's small heap).
class SdDirSource : public SaveSource {
public:
    SdDirSource(const std::string& dir, SaveSource& limits) : m_dir(dir), m_lim(limits) {
        if (!m_dir.empty() && m_dir.back() != '/') m_dir += '/';
    }
    ~SdDirSource() override { close(); }
    bool open(uint64_t) override {
        std::vector<std::string> probe = listDir(m_dir.substr(0, m_dir.size() - 1));
        if (probe.empty()) { m_err = "no save folder " + m_dir + " (or it is empty): play the game once"; return false; }
        m_err.clear();
        return true;
    }
    void close() override { if (m_file) { fclose(m_file); m_file = nullptr; m_rel.clear(); } }
    std::string lastError() override { return m_err; }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        uint64_t size;
        if (!fileSize(rel, size)) return false;
        if (m_lim.streaming() && size + 64 * 1024 > m_lim.memoryAvailable()) return false;
        return readFile(m_dir + rel, out);
    }
    bool streaming() const override { return m_lim.streaming(); }
    bool fileSize(const std::string& rel, uint64_t& size) override {
        FILE* f = fopen((m_dir + rel).c_str(), "rb");
        if (!f) return false;
        bool ok = fseek(f, 0, SEEK_END) == 0;
        long n = ok ? ftell(f) : -1;
        fclose(f);
        if (n < 0) return false;
        size = (uint64_t)n;
        return true;
    }
    bool readAt(const std::string& rel, uint64_t off, void* buf, size_t len) override {
        if (!m_file || m_rel != rel) {
            close();
            m_file = fopen((m_dir + rel).c_str(), "rb");
            if (!m_file) return false;
            m_rel = rel;
        }
        return fseek(m_file, (long)off, SEEK_SET) == 0 && fread(buf, 1, len, m_file) == len;
    }
    size_t memoryAvailable() override { return m_lim.memoryAvailable(); }
    bool reserveMemory(size_t bytes) override { return m_lim.reserveMemory(bytes); }
    void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) override { out.clear(); listFilesRecursive(m_dir, "", out); }

private:
    std::string m_dir, m_err, m_rel;
    SaveSource& m_lim;
    FILE* m_file = nullptr;
};

static void evaluateSaveFrom(Game& g, SaveSource& src);

// "any" / "all": every reader evaluates achievements one rule each, so each save rule of a composite is read as an
// achievement of its own ("<id>.rules[k]", added at the end of g.achs), then folded back into the composite. Rules are
// moved out and back, not copied (the live module's heap is small).
void evaluateSave(Game& g, SaveSource& src) {
    const size_t own = g.achs.size();
    size_t extra = 0;
    for (const Achievement& a : g.achs)
        if (isCompositeRule(a.rule.type)) for (const Rule& b : a.rule.branches) extra += isSaveRule(b.type) ? 1 : 0;
    if (extra) {
        g.achs.reserve(own + extra);   // no reallocation below: the references stay valid
        for (size_t i = 0; i < own; i++) {
            Achievement& a = g.achs[i];
            if (!isCompositeRule(a.rule.type)) continue;
            for (size_t k = 0; k < a.rule.branches.size(); k++) {
                if (!isSaveRule(a.rule.branches[k].type)) continue;
                Achievement b;
                b.id = a.id + ".rules[" + std::to_string(k) + "]";
                b.rule = std::move(a.rule.branches[k]);
                g.achs.push_back(std::move(b));
            }
        }
    }
    if (g.sdSaveDir.empty()) evaluateSaveFrom(g, src);
    else {
        SdDirSource sd(g.sdSaveDir, src);
        g.debug.push_back("Save folder on the SD card: " + g.sdSaveDir);
        evaluateSaveFrom(g, sd);
    }
    if (!extra) return;
    size_t j = own;
    bool header = false;
    for (size_t i = 0; i < own; i++) {
        Achievement& a = g.achs[i];
        if (!isCompositeRule(a.rule.type)) continue;
        size_t met = 0, saves = 0;
        for (size_t k = 0; k < a.rule.branches.size(); k++) {
            if (!isSaveRule(a.rule.branches[k].type)) continue;
            Achievement& b = g.achs[j++];
            saves++;
            if (b.value + 1e-9 >= b.rule.target) met++;
            a.rule.branches[k] = std::move(b.rule);
        }
        if (!saves) continue;
        const bool any = a.rule.type == RuleType::Any;
        a.value = any ? (met ? 1 : 0) : (double)met;
        if (g.saveStatus != SaveStatus::Ok) continue;
        if (!header) { g.debug.push_back("Combined rules:"); header = true; }
        std::string line = "  " + a.id + ": " + (any ? "any" : "all") + ", " + std::to_string(met) + " of " +
                           std::to_string(saves) + " save rule(s) met";
        const bool memPart = any ? saves < a.rule.branches.size() : !a.rule.mem.all.empty();
        if (saveUnlocks(a.rule)) line += a.value + 1e-9 >= a.rule.target ? "  [MET]" : "  [not yet]";
        else line += a.value + 1e-9 >= a.rule.target ? "  [save part met: the memory part is up to the live module]"
                                                      : "  [not yet]";
        if (memPart && any) line += "  (or its memory rules, live module)";
        g.debug.push_back(line);
    }
    g.achs.erase(g.achs.begin() + (std::ptrdiff_t)own, g.achs.end());
}

static void evaluateSaveFrom(Game& g, SaveSource& src) {
    g.saveStatus = SaveStatus::None;
    g.otherVersion = false;
    if (g.reader.empty()) {
        g.debug.push_back(g.hasDefinition ? "Themed set based on the play log (this game's save format isn't supported yet)."
                                          : "No game-specific definition: play-time achievements only.");
        return;
    }
    g.debug.push_back("Reader: " + g.reader);
    if (g.reader == "binary_le") evaluateBinary(g, src);
    else if (g.reader == "byml") evaluateTree<BymlDoc>(g, src);
    else if (g.reader == "json") evaluateTree<JsonDoc>(g, src);
    else if (g.reader == "gvas") evaluateTree<GvasDoc>(g, src);
    else if (g.reader == "nrbf") evaluateTree<NrbfDoc>(g, src);
    else if (g.reader == "sgb") evaluateTree<SgbDoc>(g, src);
    else if (g.reader == "deltarune") evaluateTree<DeltaruneDoc>(g, src);
    else if (g.reader == "drifter") evaluateTree<DrifterDoc>(g, src);
    else if (g.reader == "fez") evaluateTree<FezDoc>(g, src);
    else if (g.reader == "mhrise") evaluateTree<MhriseDoc>(g, src);
    else if (g.reader == "lua") evaluateTree<LuaDoc>(g, src);
    else if (g.reader == "xml") evaluateTree<XmlDoc>(g, src);
    else if (g.reader == "theatrhythm") evaluateTree<TheatrhythmDoc>(g, src);
    else if (g.reader == "es3") evaluateTree<Es3Doc>(g, src);
    else if (g.reader == "rpgmaker") evaluateTree<RpgMakerDoc>(g, src);
    else if (g.reader == "gamemaker") evaluateTree<GameMakerDoc>(g, src);
    else if (g.reader == "gamedata_hash" || g.reader == "totk_progress") evaluateHashSave(g, src);
    else {
        g.debug.push_back("ERROR: unknown reader");
        g.saveStatus = SaveStatus::Unreadable;
    }
}
