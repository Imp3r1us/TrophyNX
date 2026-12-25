#include "report.h"
#include "cJSON.h"
#include "platform.h"
#include "rules.h"
#include "share.h"
#include "tnx_paths.h"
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

// ---------------------------------------------------------------- logs
static const size_t LOG_MAX = 256 * 1024, ANALYSIS_MAX = 1024 * 1024;

std::string withoutUserIds(const std::string& t) {
    std::string out;
    for (size_t i = 0; i < t.size();) {
        size_t e = i;
        bool hex = true;
        for (; e < t.size() && isalnum((unsigned char)t[e]); e++) hex = hex && isxdigit((unsigned char)t[e]);
        if (e == i) { out += t[i++]; continue; }
        out += hex && e - i == 32 ? "<id>" : t.substr(i, e - i);
        i = e;
    }
    return out;
}

/// The end of a log (its newest lines), or the start of any other file.
static void addLog(std::vector<LogFile>& out, const std::string& path, const std::string& name, size_t most, bool end) {
    std::string t;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        const long size = ftell(f), from = end && size > (long)most ? size - (long)most : 0;
        fseek(f, from, SEEK_SET);
        t.resize(size > 0 ? std::min((size_t)size, most) : 0);
        t.resize(t.empty() ? 0 : fread(&t[0], 1, t.size(), f));
        fclose(f);
        if (from) {   // not half a line, nor half an id
            const size_t nl = t.find('\n');
            t.erase(0, nl == std::string::npos ? 0 : nl + 1);
        }
    }
    std::replace(t.begin(), t.end(), '\0', ' ');   // a card pulled out while it was written
    if (!t.empty()) out.push_back({name, withoutUserIds(t)});
}

std::vector<LogFile> collectLogs(const Game& g, const std::string& dataDir, const std::string& scoutDir) {
    std::vector<LogFile> out;
    char tid[24];
    snprintf(tid, sizeof(tid), "%016llX", (unsigned long long)g.id);
    const std::string id = tid;
    addLog(out, scoutDir + "/log.txt", "scout_log.txt", LOG_MAX, true);
    addLog(out, scoutDir + "/output/" + id + "_analysis.txt", "analysis.txt", ANALYSIS_MAX, false);
    addLog(out, scoutDir + "/hooks/" + id + "/hook.txt", "hook.txt", LOG_MAX, false);
    addLog(out, scoutDir + "/lists/" + id + ".txt", "names.txt", LOG_MAX, false);
    addLog(out, dataDir + "/games/" + id + ".json", "list.json", LOG_MAX, false);
    addLog(out, dataDir + "/live_log.txt", "live_log.txt", LOG_MAX, true);
    std::string debug;
    for (const std::string& l : g.debug) debug += l + "\n";
    if (!debug.empty()) out.push_back({"debug.txt", withoutUserIds(debug)});
    return out;
}

std::string logsJson(const Game& g, const std::string& gameVersion, const std::vector<LogFile>& files, const std::string& appVersion) {
    cJSON* o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "format", "trophynx-logs");
    cJSON_AddNumberToObject(o, "version", 1);
    cJSON_AddStringToObject(o, "app_version", appVersion.c_str());
    char tid[24];
    snprintf(tid, sizeof(tid), "%016llX", (unsigned long long)g.id);
    cJSON_AddStringToObject(o, "title_id", tid);
    cJSON_AddStringToObject(o, "name", g.name.c_str());
    cJSON_AddStringToObject(o, "game_display", gameVersion.c_str());
    cJSON* a = cJSON_AddArrayToObject(o, "files");
    for (const LogFile& f : files) {
        cJSON* x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "name", f.name.c_str());
        cJSON_AddStringToObject(x, "text", f.text.c_str());
        cJSON_AddItemToArray(a, x);
    }
    return printed(o);
}

std::string sendLogs(const Game& g, std::string& err) {
    const std::vector<LogFile> files = collectLogs(g, plat::dataDir(), plat::sdRoot() + TNX_SCOUT_DIR);
    if (files.empty()) { err = "no logs"; return ""; }
    return sendJson(logsJson(g, plat::gameDisplayVersion(g.id), files, APP_VERSION), err);
}
