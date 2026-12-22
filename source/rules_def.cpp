// Achievement definitions: the JSON of a game, of the universal ones and of the support list; Scout's part merged in.
// Evaluating them against a save is rules.cpp.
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
    if (saveRule && rule.hashes.empty() && rule.offsets.empty() && rule.paths.empty()) { err = "rule needs name, hash, names, pattern, offset(s) or path(s)"; return false; }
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
    d.decrypt = jstr(root, "decrypt");
    d.decryptSkip = (int)jnum(root, "decrypt_skip", 0);
    d.decryptHeaderless = jbool(root, "decrypt_headerless", false);
    d.sdSaveDir = jstr(root, "sd_save_dir");
    d.bigEndian = jstr(root, "endian") == "big";
    d.fileSize = (uint64_t)jnum(root, "file_size", 0);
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
    return a.hasHookMem ? &a.hookMem : nullptr;
}

void liveMemRules(const Achievement& a, std::vector<const mem::MemRule*>& out) {
    out.clear();
    if (a.rule.type == RuleType::Memory || (a.rule.type == RuleType::All && !a.rule.mem.all.empty())) out.push_back(&a.rule.mem);
    if (a.rule.type == RuleType::Any)
        for (const Rule& b : a.rule.branches) if (b.type == RuleType::Memory) out.push_back(&b.mem);
    if (a.hasHookMem) out.push_back(&a.hookMem);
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
}

bool parseSupportIndex(const char* text, std::map<uint64_t, SupportInfo>& out, std::string& errors) {
    cJSON* root = cJSON_Parse(text);
    if (!root) { errors += "support.json: invalid JSON\n"; return false; }
    cJSON* games = cJSON_GetObjectItemCaseSensitive(root, "games");
    cJSON* e;
    if (cJSON_IsObject(games)) cJSON_ArrayForEach(e, games) {
        uint64_t id = e->string ? strtoull(e->string, nullptr, 16) : 0;
        if (!id || strlen(e->string) != 16) { errors += std::string("support.json: '") + (e->string ? e->string : "") + "' is not a title ID\n"; continue; }
        supportFromJson(e, out[id]);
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

void dropPlayLogAchievements(std::vector<Achievement>& achs) {
    achs.erase(std::remove_if(achs.begin(), achs.end(),
                              [](const Achievement& a) {
                                  return !isSaveRule(a.rule.type) && a.rule.type != RuleType::Memory && !isCompositeRule(a.rule.type);
                              }),
               achs.end());
}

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
