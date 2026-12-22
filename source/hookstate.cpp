// Scout's state for each game, from the files it leaves on the SD card (hookstate.h).
#include "hookstate.h"
#include "patchcheck.h"
#include "scripthook.h"
#include "platform.h"
#include "tnx_paths.h"
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <vector>

// "<16 hex digits><tail>" -> the title id, else 0.
static uint64_t titleOf(const std::string& name, const char* tail) {
    if (name.size() != 16 + strlen(tail) || strcasecmp(name.c_str() + 16, tail) != 0) return 0;
    const std::string hex = name.substr(0, 16);
    if (hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return 0;
    return strtoull(hex.c_str(), nullptr, 16);
}

static bool hasPatch(const std::string& dir) {
    for (const std::string& f : listDir(dir))
        if (f.size() > 4 && strcasecmp(f.c_str() + f.size() - 4, ".ips") == 0) return true;
    return false;
}

static std::string staleList(const std::string& dataDir) {
    std::vector<uint8_t> raw;
    if (!readFile(dataDir + "/stale_patches.txt", raw)) return "";
    return std::string(raw.begin(), raw.end());
}

std::map<uint64_t, HookState> readHookStates(const std::string& sdRoot, const std::string& dataDir) {
    std::map<uint64_t, HookState> out;
    auto raise = [&](uint64_t id, HookState s) { if (id && out[id] < s) out[id] = s; };
    for (const std::string& f : listDir(sdRoot + TNX_SCOUT_DIR "/drafts")) raise(titleOf(f, ".json"), HookState::Analyzed);
    for (const std::string& f : listDir(sdRoot + TNX_SCOUT_DIR "/hooks")) raise(titleOf(f, ""), HookState::Ready);
    const std::string patches = sdRoot + TNX_EXEFS_PATCHES;
    for (const std::string& f : listDir(patches))
        for (const char* prefix : {"TrophyScout_", "GameUnlockNX_"})
            if (strncasecmp(f.c_str(), prefix, strlen(prefix)) == 0) {
                uint64_t id = titleOf(f.substr(strlen(prefix)), "");
                if (id && hasPatch(patches + "/" + f)) raise(id, HookState::Installed);
            }
    const std::string stale = staleList(dataDir);   // "<TITLEID> <build>" lines
    for (size_t at = 0; at < stale.size();) {
        size_t end = stale.find('\n', at);
        if (end == std::string::npos) end = stale.size();
        auto it = out.find(titleOf(stale.substr(at, 16), ""));
        if (it != out.end() && it->second == HookState::Installed) it->second = HookState::Stale;
        at = end + 1;
    }
    for (uint64_t id : scripthook::list(sdRoot)) {   // a note without its copy: taken out after a game update (removeOutdated)
        scripthook::Installed in;
        if (scripthook::readNote(sdRoot, id, in))
            raise(id, pathExists(scripthook::copyPath(sdRoot, id, in.file)) ? HookState::Installed : HookState::Stale);
    }
    return out;
}

void forgetStalePatch(const std::string& dataDir, uint64_t tid) {
    const std::string before = staleList(dataDir), after = patchcheck::update(before, tid, "", false);
    if (after != before) writeFile(dataDir + "/stale_patches.txt", after);
}
