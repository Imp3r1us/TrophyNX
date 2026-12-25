#include "lists.h"
#include "cJSON.h"
#include "i18n.h"
#include "platform.h"
#include "rules.h"
#include "sha256.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

static std::string jstr(cJSON* o, const char* k) {
    cJSON* v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}

int compareVersions(const std::string& a, const std::string& b) {
    const char* p = a.c_str();
    const char* q = b.c_str();
    for (int i = 0; i < 4; i++) {
        long x = strtol(p, (char**)&p, 10), y = strtol(q, (char**)&q, 10);
        if (x != y) return x < y ? -1 : 1;
        if (*p == '.') p++;
        if (*q == '.') q++;
        if (!*p && !*q) break;
    }
    return 0;
}

// "<TID>.json" only: never write anything else into lists/
static bool safeListName(const std::string& n) {
    if (n.size() != 21 || n.compare(16, 5, ".json") != 0) return false;
    for (int i = 0; i < 16; i++) if (!isxdigit((unsigned char)n[i])) return false;
    return true;
}

int64_t builtinListsRev(const std::string& romfsDir) {
    std::vector<uint8_t> b;
    if (!readFile(romfsDir + "/lists_rev.txt", b)) return 0;
    b.push_back(0);
    return strtoll((const char*)b.data(), nullptr, 10);
}

struct LocalIndex { int64_t rev = 0; uint64_t checked = 0; };
static LocalIndex readLocalIndex(const std::string& dataDir) {
    LocalIndex li;
    std::vector<uint8_t> b;
    if (!readFile(dataDir + "/lists_index.json", b)) return li;
    b.push_back(0);
    cJSON* r = cJSON_Parse((const char*)b.data());
    if (!r) return li;
    cJSON* v = cJSON_GetObjectItemCaseSensitive(r, "rev");
    if (cJSON_IsNumber(v)) li.rev = (int64_t)v->valuedouble;
    v = cJSON_GetObjectItemCaseSensitive(r, "checked");
    if (cJSON_IsNumber(v)) li.checked = (uint64_t)v->valuedouble;
    cJSON_Delete(r);
    return li;
}

static void writeLocalIndex(const std::string& dataDir, cJSON* index, uint64_t now) {
    cJSON_DeleteItemFromObjectCaseSensitive(index, "checked");
    cJSON_AddNumberToObject(index, "checked", (double)now);
    char* s = cJSON_PrintUnformatted(index);
    if (s) { writeFile(dataDir + "/lists_index.json", s); free(s); }
}

// "scout_names": names players gave to Scout's numbered achievements (sharedNames in prefs.h). Kept with the index.
static std::string namesText(cJSON* index) {
    char* s = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(index, "scout_names"));
    const std::string out = s ? s : "";
    free(s);
    return out == "{}" ? "" : out;
}
static std::string savedNames(const std::string& dataDir) {
    std::vector<uint8_t> b;
    if (!readFile(dataDir + "/lists_index.json", b)) return "";
    b.push_back(0);
    cJSON* r = cJSON_Parse((const char*)b.data());
    const std::string out = namesText(r);
    cJSON_Delete(r);
    return out;
}

static int removeAllLists(const std::string& dir) {
    int n = 0;
    for (const std::string& f : listDir(dir))
        if (safeListName(f) && remove((dir + "/" + f).c_str()) == 0) n++;
    return n;
}

std::string activeListsDir(const std::string& dataDir, int64_t builtinRev) {
    std::string dir = dataDir + "/lists";
    if (!pathExists(dir)) return "";
    LocalIndex li = readLocalIndex(dataDir);
    if (li.rev <= builtinRev) {   // the app (updated since) has newer lists built in: drop the old downloads
        removeAllLists(dir);
        return "";
    }
    return dir;
}

bool listsCheckDue(const std::string& dataDir, uint64_t now, int hours) {
    LocalIndex li = readLocalIndex(dataDir);
    return li.checked == 0 || now < li.checked || now - li.checked >= (uint64_t)hours * 3600;
}

ListsResult updateLists(const ListsFetch& fetch, const std::string& dataDir, int64_t builtinRev, const std::string& appVersion, uint64_t now) {
    ListsResult r;
    int newer = 0;   // lists that need a newer TrophyNX
    std::string dir = dataDir + "/lists", err;
    std::vector<uint8_t> body;
    int st = fetch("lists.json", body, err);
    if (st != 200) {
        r.message = st == 0 ? std::string(TR("lists.no_connection")) : i18n::fmt("lists.not_available", {{"status", std::to_string(st)}});
        return r;
    }
    body.push_back(0);
    cJSON* index = cJSON_Parse((const char*)body.data());
    cJSON* files = index ? cJSON_GetObjectItemCaseSensitive(index, "files") : nullptr;
    cJSON* revv = index ? cJSON_GetObjectItemCaseSensitive(index, "rev") : nullptr;
    if (!cJSON_IsObject(files) || !cJSON_IsNumber(revv)) {
        cJSON_Delete(index);
        r.message = TR("lists.bad_index");
        return r;
    }
    int64_t rev = (int64_t)revv->valuedouble;
    const bool newNames = namesText(index) != savedNames(dataDir);   // shown at the next library read, like a new list
    makeDirs(dir);
    if (rev <= builtinRev) {   // this app already has these lists (or newer) built in
        r.removed = removeAllLists(dir);
        r.changed = r.removed > 0 || newNames;
        r.ok = true;
        writeLocalIndex(dataDir, index, now);
        cJSON_Delete(index);
        r.message = TR("lists.builtin");
        return r;
    }
    // which lists this app can use, and which of them differ from what is on the SD card
    std::map<std::string, std::string> want;   // name -> sha256
    std::vector<std::string> fetchList;
    cJSON* f;
    cJSON_ArrayForEach(f, files) {
        std::string name = f->string ? f->string : "", sha = jstr(f, "sha256"), minApp = jstr(f, "min_app");
        if (!safeListName(name) || sha.size() != 64) continue;
        r.total++;
        if (!minApp.empty() && compareVersions(appVersion, minApp) < 0) { r.skipped++; newer++; continue; }   // needs a newer app
        want[name] = sha;
        std::vector<uint8_t> have;
        if (!readFile(dir + "/" + name, have) || sha256Hex(have.data(), have.size()) != sha) fetchList.push_back(name);
    }
    if (!fetchList.empty()) {
        std::vector<uint8_t> bundle;
        st = fetch("lists_bundle.json", bundle, err);
        if (st != 200) {
            cJSON_Delete(index);
            r.message = st == 0 ? std::string(TR("lists.no_connection")) : i18n::fmt("lists.download_failed", {{"status", std::to_string(st)}});
            return r;
        }
        bundle.push_back(0);
        cJSON* b = cJSON_Parse((const char*)bundle.data());
        cJSON* bf = b ? cJSON_GetObjectItemCaseSensitive(b, "files") : nullptr;
        for (const std::string& name : fetchList) {
            cJSON* t = cJSON_GetObjectItemCaseSensitive(bf, name.c_str());
            std::string text = cJSON_IsString(t) && t->valuestring ? t->valuestring : "";
            GameDef def;
            std::string perr;
            if (text.empty() || sha256Hex(text.data(), text.size()) != want[name] || !parseGameDef(text.c_str(), def, perr)) {
                r.skipped++;          // damaged or unreadable here: keep whatever this app already has
                want.erase(name);
                continue;
            }
            std::string tmp = dir + "/" + name + ".new";
            if (!writeFile(tmp, text)) { r.skipped++; want.erase(name); continue; }
            remove((dir + "/" + name).c_str());
            if (rename(tmp.c_str(), (dir + "/" + name).c_str()) != 0) { remove(tmp.c_str()); r.skipped++; want.erase(name); continue; }
            r.updated++;
        }
        cJSON_Delete(b);
    }
    // lists that were removed upstream, or that this app can't use any more
    for (const std::string& n : listDir(dir)) {
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".new") == 0) { remove((dir + "/" + n).c_str()); continue; }
        if (safeListName(n) && !want.count(n) && remove((dir + "/" + n).c_str()) == 0) r.removed++;
    }
    writeLocalIndex(dataDir, index, now);
    cJSON_Delete(index);
    r.ok = true;
    r.changed = r.updated > 0 || r.removed > 0 || newNames;
    if (r.updated) r.message = i18n::fmt("lists.updated", {{"n", std::to_string(r.updated)}});
    else r.message = TR("lists.uptodate");
    if (newer) r.message += " " + i18n::fmt("lists.need_newer", {{"n", std::to_string(newer)}});
    if (r.skipped > newer) r.message += " " + i18n::fmt("lists.unreadable", {{"n", std::to_string(r.skipped - newer)}});
    return r;
}
