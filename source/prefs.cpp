#include "prefs.h"
#include "platform.h"
#include "cJSON.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

Prefs loadPrefs(const std::string& dataDir) {
    Prefs p;
    std::vector<uint8_t> buf;
    if (!readFile(dataDir + "/prefs.json", buf)) return p;
    buf.push_back(0);
    cJSON* root = cJSON_Parse((const char*)buf.data());
    if (!root) return p;
    cJSON* h = cJSON_GetObjectItem(root, "hide_generic");
    if (cJSON_IsBool(h)) p.hideGeneric = cJSON_IsTrue(h);
    cJSON* hs = cJSON_GetObjectItem(root, "hide_scout");
    if (cJSON_IsBool(hs)) p.hideScout = cJSON_IsTrue(hs);
    cJSON* lg = cJSON_GetObjectItem(root, "language");
    if (cJSON_IsString(lg) && lg->valuestring && strcmp(lg->valuestring, "auto") != 0) p.language = lg->valuestring;
    cJSON* e;
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(root, "off_games")) {
        if (!cJSON_IsString(e)) continue;
        uint64_t id = strtoull(e->valuestring, nullptr, 16);
        if (id) p.offGames.push_back(id);
    }
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(root, "hidden_achievements")) {
        const uint64_t id = e->string ? strtoull(e->string, nullptr, 16) : 0;
        const cJSON* a;
        cJSON_ArrayForEach(a, e) if (id && cJSON_IsString(a) && a->valuestring[0]) p.hiddenAchs[id].insert(a->valuestring);
    }
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(root, "linked_achievements")) {
        const uint64_t id = e->string ? strtoull(e->string, nullptr, 16) : 0;
        const cJSON* a;
        cJSON_ArrayForEach(a, e) {
            auto str = [&](const char* k) { const cJSON* s = cJSON_GetObjectItem(a, k); return std::string(cJSON_IsString(s) ? s->valuestring : ""); };
            const ScoutLink l = {str("to"), str("name"), str("desc"), (bool)cJSON_IsTrue(cJSON_GetObjectItem(a, "guess"))};
            if (id && a->string && a->string[0] && (!l.to.empty() || !l.name.empty())) p.links[id][a->string] = l;
        }
    }
    cJSON_Delete(root);
    return p;
}

bool savePrefs(const std::string& dataDir, const Prefs& p) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "hide_generic", p.hideGeneric);
    cJSON_AddBoolToObject(root, "hide_scout", p.hideScout);
    cJSON_AddStringToObject(root, "language", p.language.c_str());
    cJSON* g = cJSON_AddArrayToObject(root, "off_games");
    for (uint64_t id : p.offGames) {
        char b[24];
        snprintf(b, sizeof(b), "%016llX", (unsigned long long)id);
        cJSON_AddItemToArray(g, cJSON_CreateString(b));
    }
    cJSON* hidden = cJSON_AddObjectToObject(root, "hidden_achievements");
    for (const auto& h : p.hiddenAchs) {
        char b[24];
        snprintf(b, sizeof(b), "%016llX", (unsigned long long)h.first);
        cJSON* list = cJSON_AddArrayToObject(hidden, b);
        for (const std::string& a : h.second) cJSON_AddItemToArray(list, cJSON_CreateString(a.c_str()));
    }
    cJSON* linked = cJSON_AddObjectToObject(root, "linked_achievements");
    for (const auto& g : p.links) {
        if (g.second.empty()) continue;
        char b[24];
        snprintf(b, sizeof(b), "%016llX", (unsigned long long)g.first);
        cJSON* list = cJSON_AddObjectToObject(linked, b);
        for (const auto& l : g.second) {
            cJSON* o = cJSON_AddObjectToObject(list, l.first.c_str());
            cJSON_AddStringToObject(o, "to", l.second.to.c_str());
            cJSON_AddStringToObject(o, "name", l.second.name.c_str());
            cJSON_AddStringToObject(o, "desc", l.second.desc.c_str());
            if (l.second.guess) cJSON_AddBoolToObject(o, "guess", true);
        }
    }
    char* txt = cJSON_Print(root);
    cJSON_Delete(root);
    if (!txt) return false;
    makeDirs(dataDir);
    bool ok = writeFile(dataDir + "/prefs.json", std::string(txt) + "\n");
    free(txt);
    return ok;
}

bool gameOff(const Prefs& p, uint64_t id) { return std::find(p.offGames.begin(), p.offGames.end(), id) != p.offGames.end(); }

void setGameOff(Prefs& p, uint64_t id, bool off) {
    auto it = std::find(p.offGames.begin(), p.offGames.end(), id);
    if (off && it == p.offGames.end()) p.offGames.push_back(id);
    if (!off && it != p.offGames.end()) p.offGames.erase(it);
}

void setAchievementHidden(Prefs& p, uint64_t id, const std::string& achId, bool hidden) {
    if (hidden) { p.hiddenAchs[id].insert(achId); return; }
    auto it = p.hiddenAchs.find(id);
    if (it == p.hiddenAchs.end()) return;
    it->second.erase(achId);
    if (it->second.empty()) p.hiddenAchs.erase(it);
}

const ScoutLinks& scoutLinks(const Prefs& p, uint64_t id) {
    static const ScoutLinks none;
    auto it = p.links.find(id);
    return it == p.links.end() ? none : it->second;
}

ScoutLinks sharedNames(const std::string& dataDir, uint64_t id) {
    ScoutLinks out;
    std::vector<uint8_t> b;
    char tid[24];
    snprintf(tid, sizeof(tid), "%016llX", (unsigned long long)id);
    if (!readFile(dataDir + "/lists_index.json", b)) return out;
    b.push_back(0);
    if (!strstr((const char*)b.data(), (std::string("\"") + tid + "\":").c_str())) return out;   // most games: not even parsed
    cJSON* root = cJSON_Parse((const char*)b.data());
    const cJSON* a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItem(cJSON_GetObjectItem(root, "scout_names"), tid)) {
        const cJSON *n = cJSON_GetObjectItem(a, "name"), *d = cJSON_GetObjectItem(a, "desc");
        if (a->string && cJSON_IsString(n) && n->valuestring[0]) out[a->string] = {"", n->valuestring, cJSON_IsString(d) ? d->valuestring : ""};
    }
    cJSON_Delete(root);
    return out;
}

const std::set<std::string>& hiddenAchievements(const Prefs& p, uint64_t id) {
    static const std::set<std::string> none;
    auto it = p.hiddenAchs.find(id);
    return it == p.hiddenAchs.end() ? none : it->second;
}
