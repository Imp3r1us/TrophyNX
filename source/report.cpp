#include "report.h"
#include "cJSON.h"
#include "platform.h"
#include "rules.h"
#include "share.h"
#include "version.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

static std::string hex64(uint64_t v) {
    char t[24];
    snprintf(t, sizeof(t), "%016llx", (unsigned long long)v);
    return t;
}

ReportStates loadReportStates(const std::string& dataDir) {
    ReportStates out;
    std::vector<uint8_t> b;
    if (!readFile(dataDir + "/reports.json", b)) return out;
    b.push_back(0);
    cJSON* root = cJSON_Parse((const char*)b.data());
    cJSON* e;
    cJSON_ArrayForEach(e, root) {
        cJSON *k = cJSON_GetObjectItem(e, "key"), *v = cJSON_GetObjectItem(e, "version"), *l = cJSON_GetObjectItem(e, "list");
        if (!e->string || !cJSON_IsString(k) || !cJSON_IsNumber(v) || !cJSON_IsString(l)) continue;
        ReportState s;
        s.key = k->valuestring;
        s.version = (uint32_t)v->valuedouble;
        s.list = strtoull(l->valuestring, nullptr, 16);
        s.works = cJSON_IsTrue(cJSON_GetObjectItem(e, "works"));
        out[strtoull(e->string, nullptr, 16)] = s;
    }
    cJSON_Delete(root);
    return out;
}

bool saveReportStates(const std::string& dataDir, const ReportStates& states) {
    std::string s = "{";
    for (const auto& kv : states)
        s += (s.size() > 1 ? ",\n" : "\n") + std::string(" \"") + hex64(kv.first) + "\": {\"key\": \"" + kv.second.key + "\", \"version\": " +
             std::to_string(kv.second.version) + ", \"list\": \"" + hex64(kv.second.list) + "\", \"works\": " + (kv.second.works ? "true" : "false") + "}";
    return writeFile(dataDir + "/reports.json", s + "\n}\n");
}

std::vector<int> reportAchievements(const Game& g) {
    std::vector<int> out;
    for (size_t i = 0; i < g.achs.size(); i++) if (!g.achs[i].scout && readsSave(g.achs[i].rule)) out.push_back((int)i);
    return out;
}

bool canReport(const Game& g) {
    if (!g.listHash || g.off || g.reader.empty() || g.saveStatus != SaveStatus::Ok) return false;
    for (int i : reportAchievements(g)) if (g.achs[i].unlocked) return true;
    return false;
}

std::string reportJson(const Report& r, const std::string& appVersion) {
    cJSON* o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "format", "trophynx-report");
    cJSON_AddNumberToObject(o, "version", 1);
    cJSON_AddStringToObject(o, "app_version", appVersion.c_str());
    char tid[24];
    snprintf(tid, sizeof(tid), "%016llX", (unsigned long long)r.id);
    cJSON_AddStringToObject(o, "title_id", tid);
    cJSON_AddStringToObject(o, "key", r.key.c_str());
    cJSON_AddNumberToObject(o, "game_version", r.version);
    if (!r.display.empty()) cJSON_AddStringToObject(o, "game_display", r.display.c_str());
    cJSON_AddStringToObject(o, "list", hex64(r.list).c_str());
    cJSON_AddBoolToObject(o, "works", r.works);
    auto ids = [&](const char* name, const std::vector<std::string>& v) {
        cJSON* a = cJSON_AddArrayToObject(o, name);
        for (const std::string& id : v) cJSON_AddItemToArray(a, cJSON_CreateString(id.c_str()));
    };
    ids("unlocked", r.unlocked);
    ids("wrong", r.wrong);
    ids("missing", r.missing);
    if (!r.saveId.empty()) cJSON_AddStringToObject(o, "save", r.saveId.c_str());
    char* t = cJSON_PrintUnformatted(o);
    std::string s = t ? t : "";
    cJSON_free(t);
    cJSON_Delete(o);
    return s;
}

static std::string sendJson(const std::string& text, std::string& err) {
    const std::string url = shareUrl(), json = plat::dataDir() + "/report_upload.json";
    if (url.empty()) { err = "sharing is off"; return ""; }
    if (text.empty() || !writeFile(json, text)) { err = "cannot write " + json; return ""; }
    return postShareFile(url, json, nullptr, nullptr, err);
}

std::string sendReport(const Report& r, std::string& err) { return sendJson(reportJson(r, APP_VERSION), err); }

// ---------------------------------------------------------------- names of Scout's achievements
static std::string printed(cJSON* o) {
    char* t = cJSON_PrintUnformatted(o);
    const std::string s = t ? t : "";
    cJSON_free(t);
    cJSON_Delete(o);
    return s;
}

NameStates loadNameStates(const std::string& dataDir) {
    NameStates out;
    std::vector<uint8_t> b;
    if (!readFile(dataDir + "/names_sent.json", b)) return out;
    b.push_back(0);
    cJSON* root = cJSON_Parse((const char*)b.data());
    cJSON* e;
    cJSON_ArrayForEach(e, root) {
        cJSON *k = cJSON_GetObjectItem(e, "key"), *s = cJSON_GetObjectItem(e, "sent");
        if (e->string && cJSON_IsString(k) && cJSON_IsString(s)) out[strtoull(e->string, nullptr, 16)] = {k->valuestring, s->valuestring};
    }
    cJSON_Delete(root);
    return out;
}

bool saveNameStates(const std::string& dataDir, const NameStates& states) {
    cJSON* root = cJSON_CreateObject();
    for (const auto& kv : states) {
        cJSON* o = cJSON_AddObjectToObject(root, hex64(kv.first).c_str());
        cJSON_AddStringToObject(o, "key", kv.second.key.c_str());
        cJSON_AddStringToObject(o, "sent", kv.second.sent.c_str());
    }
    return writeFile(dataDir + "/names_sent.json", printed(root) + "\n");
}

std::map<std::string, std::string> namesToShare(const Game& g, const ScoutLinks& links) {
    std::map<std::string, std::string> out;
    for (const auto& l : links) {
        if (l.second.guess) continue;   // two players who agree must both have seen it
        const bool there = std::any_of(g.achs.begin(), g.achs.end(), [&](const Achievement& a) {   // else its hook is gone
            return std::find(a.linked.begin(), a.linked.end(), l.first) != a.linked.end();
        });
        const auto en = g.englishNames.find(l.second.to);   // an achievement of the list, shown in the player's language
        const std::string& name = en != g.englishNames.end() ? en->second : l.second.name;
        if (there && !name.empty()) out[l.first] = name;
    }
    return out;
}

static cJSON* namesObject(const std::map<std::string, std::string>& names) {
    cJSON* o = cJSON_CreateObject();
    for (const auto& n : names) cJSON_AddStringToObject(o, n.first.c_str(), n.second.c_str());
    return o;
}

std::string namesText(const std::map<std::string, std::string>& names) { return printed(namesObject(names)); }

std::string namesJson(uint64_t id, const std::string& key, const std::map<std::string, std::string>& names, const std::string& appVersion) {
    cJSON* o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "format", "trophynx-names");
    cJSON_AddNumberToObject(o, "version", 1);
    cJSON_AddStringToObject(o, "app_version", appVersion.c_str());
    char tid[24];
    snprintf(tid, sizeof(tid), "%016llX", (unsigned long long)id);
    cJSON_AddStringToObject(o, "title_id", tid);
    cJSON_AddStringToObject(o, "key", key.c_str());
    cJSON_AddItemToObject(o, "names", namesObject(names));
    return printed(o);
}

std::string sendNames(uint64_t id, const std::string& key, const std::map<std::string, std::string>& names, std::string& err) {
    return sendJson(namesJson(id, key, names, APP_VERSION), err);
}
