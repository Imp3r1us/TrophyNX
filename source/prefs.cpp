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
