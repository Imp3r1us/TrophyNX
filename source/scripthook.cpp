// Script hooks: what is installed, and taking it out (scripthook.h). Shared by the app and the live module.
#include "scripthook.h"
#include "cJSON.h"
#include "platform.h"
#include "sha256.h"
#include "tnx_paths.h"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace scripthook {

static const char* const NOTES = TNX_SCOUT_DIR "/scripts";

static std::string hex(uint64_t tid) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    return t;
}
static std::string notePath(const std::string& sdRoot, uint64_t tid) { return sdRoot + NOTES + "/" + hex(tid) + ".json"; }
static std::string romfsDir(const std::string& sdRoot, uint64_t tid) { return sdRoot + "atmosphere/contents/" + hex(tid) + "/romfs"; }

bool safePath(const std::string& file) {
    if (file.empty() || file.size() > 200 || file[0] == '/' || file.back() == '/') return false;
    if (file.find_first_of("\\:*?\"<>|") != std::string::npos || file.find("//") != std::string::npos) return false;
    for (size_t at = 0; at <= file.size();) {
        size_t end = file.find('/', at);
        if (end == std::string::npos) end = file.size();
        const std::string part = file.substr(at, end - at);
        if (part == "." || part == "..") return false;
        at = end + 1;
    }
    return true;
}

std::string copyPath(const std::string& sdRoot, uint64_t tid, const std::string& file) { return romfsDir(sdRoot, tid) + "/" + file; }

std::vector<uint64_t> list(const std::string& sdRoot) {
    std::vector<uint64_t> out;
    for (const std::string& f : listDir(sdRoot + NOTES))
        if (f.size() == 21 && f.compare(16, 5, ".json") == 0 && f.find_first_not_of("0123456789ABCDEFabcdef") == 16)
            out.push_back(strtoull(f.substr(0, 16).c_str(), nullptr, 16));
    return out;
}

bool readNote(const std::string& sdRoot, uint64_t tid, Installed& out) {
    out = Installed();
    std::vector<uint8_t> raw;
    if (!readFile(notePath(sdRoot, tid), raw)) return false;
    raw.push_back(0);
    cJSON* j = cJSON_Parse((const char*)raw.data());
    auto text = [&](const char* k) { const char* s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, k)); return std::string(s ? s : ""); };
    out.tid = tid;
    out.name = text("name");
    out.file = text("file");
    out.sha256 = text("sha256");
    cJSON* v = cJSON_GetObjectItemCaseSensitive(j, "version");
    const bool ok = cJSON_IsNumber(v) && safePath(out.file) && out.sha256.size() == 64;
    if (ok) out.version = (uint32_t)v->valuedouble;
    cJSON_Delete(j);
    return ok;
}

bool writeNote(const std::string& sdRoot, const Installed& in) {
    makeDirs(sdRoot + NOTES);
    cJSON* j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "name", in.name.c_str());
    cJSON_AddStringToObject(j, "file", in.file.c_str());
    cJSON_AddStringToObject(j, "sha256", in.sha256.c_str());
    cJSON_AddNumberToObject(j, "version", in.version);
    char* s = cJSON_Print(j);
    const bool ok = s && writeFile(notePath(sdRoot, in.tid), s);
    cJSON_free(s);
    cJSON_Delete(j);
    return ok;
}

void removeNote(const std::string& sdRoot, uint64_t tid) { remove(notePath(sdRoot, tid).c_str()); }

bool isInPlace(const std::string& sdRoot, const Installed& in) {
    return safePath(in.file) && !in.sha256.empty() && sha256File(copyPath(sdRoot, in.tid, in.file)) == in.sha256;
}

bool removeCopy(const std::string& sdRoot, const Installed& in) {
    if (!isInPlace(sdRoot, in)) return true;
    const std::string path = copyPath(sdRoot, in.tid, in.file), top = romfsDir(sdRoot, in.tid);
    if (remove(path.c_str()) != 0) return false;
    // rmdir only works on an empty folder
    for (std::string d = path.substr(0, path.rfind('/')); d.size() >= top.size(); d = d.substr(0, d.rfind('/')))
        if (rmdir(d.c_str()) != 0) return true;
    rmdir(top.substr(0, top.rfind('/')).c_str());
    return true;
}

std::vector<Installed> removeOutdated(const std::string& sdRoot, const VersionFn& version) {
    std::vector<Installed> out;
    for (uint64_t tid : list(sdRoot)) {
        Installed in;
        uint32_t now = 0;
        if (!readNote(sdRoot, tid, in) || !pathExists(copyPath(sdRoot, tid, in.file))) continue;   // already out
        if (!version(tid, now) || now == in.version || !isInPlace(sdRoot, in)) continue;
        if (removeCopy(sdRoot, in)) out.push_back(in);
    }
    return out;
}

}  // namespace scripthook
