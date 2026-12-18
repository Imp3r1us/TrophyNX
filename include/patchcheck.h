/// @file patchcheck.h
/// Out-of-date TrophyScout patches. TrophyScout installs an unlock hook as
/// sdmc:/atmosphere/exefs_patches/TrophyScout_<TID>/<build id>.ips (GameUnlockNX_<TID>/ before 0.13). Atmosphere
/// applies a patch only to the game version whose build id is its file name, so after a game update the patch
/// silently does nothing. The live module compares the running build with those file names and tells the player
/// once per game version. Pure: shared by the module and the host tests.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace patchcheck {

/// The two folders TrophyScout writes for a game, relative to the SD root.
inline std::vector<std::string> patchDirs(uint64_t tid) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    return {std::string("atmosphere/exefs_patches/TrophyScout_") + t, std::string("atmosphere/exefs_patches/GameUnlockNX_") + t};
}

enum class State { None, Current, Stale };

/// files: names found in patchDirs (anything, ".ips" or not). build: the running main's build id, hex (the module's
/// 16-digit mem::buildHex, or longer). None: no patch. Current: one patch is for this build. Stale: patches, none for it.
inline State check(const std::vector<std::string>& files, const std::string& build) {
    if (build.size() < 16) return State::None;   // unknown build: never warn
    bool any = false;
    for (const std::string& f : files) {
        if (f.size() < 4) continue;
        std::string ext = f.substr(f.size() - 4);
        for (char& c : ext) c = (char)tolower((unsigned char)c);
        if (ext != ".ips") continue;
        const std::string name = f.substr(0, f.size() - 4);
        if (name.size() < 16) continue;
        any = true;
        bool same = true;
        for (size_t i = 0; i < 16 && same; i++)
            same = toupper((unsigned char)name[i]) == toupper((unsigned char)build[i]);
        if (same) return State::Current;
    }
    return any ? State::Stale : State::None;
}

/// The "already told" list (<data>/stale_patches.txt): one "<TID> <build>" line per game version the player was
/// warned about, so the popup shows once per version, not at every launch.
inline std::string key(uint64_t tid, const std::string& build) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    std::string b = build.substr(0, 16);
    for (char& c : b) c = (char)toupper((unsigned char)c);
    return std::string(t) + " " + b;
}

inline bool warned(const std::string& list, uint64_t tid, const std::string& build) {
    const std::string k = key(tid, build);
    size_t at = 0;
    while (at <= list.size()) {
        size_t end = list.find('\n', at);
        if (end == std::string::npos) end = list.size();
        std::string line = list.substr(at, end - at);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line == k) return true;
        at = end + 1;
    }
    return false;
}

/// The list with this game's lines removed (its patch is current again), then `add` appended when true.
inline std::string update(const std::string& list, uint64_t tid, const std::string& build, bool add) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    std::string out;
    size_t at = 0;
    while (at < list.size()) {
        size_t end = list.find('\n', at);
        if (end == std::string::npos) end = list.size();
        std::string line = list.substr(at, end - at);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty() && line.compare(0, 16, t) != 0) out += line + "\n";
        at = end + 1;
    }
    if (add) out += key(tid, build) + "\n";
    return out;
}

}  // namespace patchcheck
