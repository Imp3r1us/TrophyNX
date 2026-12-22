#pragma once
/// @file scripthook.h
/// Script hooks: a game whose achievements are only switched off in a readable script (Balatro's globals.lua) gets a
/// changed copy of that script in Atmosphère's LayeredFS folder, atmosphere/contents/<TITLEID>/romfs/<file>. Unlike a
/// code patch, such a copy is used whatever the game's version, and an old script in a newer game can crash it: so
/// what was installed is noted in switch/TrophyScout/scripts/<TITLEID>.json, and the copy is removed as soon as the
/// installed version of the game is another one. Making the copy: scriptinstall.h (app only). This part is shared with
/// the live module.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace scripthook {

struct Installed {
    uint64_t tid = 0;
    std::string name;       ///< the game's
    std::string file;       ///< in the game's romfs: "globals.lua"
    std::string sha256;     ///< of the changed copy: any other file there is not ours
    uint32_t version = 0;   ///< installedGameVersion() when it was made
};

/// A relative path that stays inside the romfs folder.
bool safePath(const std::string& file);
/// Where the changed copy goes. sdRoot ends with '/'.
std::string copyPath(const std::string& sdRoot, uint64_t tid, const std::string& file);
/// The games with a note, installed or out of date.
std::vector<uint64_t> list(const std::string& sdRoot);
bool readNote(const std::string& sdRoot, uint64_t tid, Installed& out);
bool writeNote(const std::string& sdRoot, const Installed& in);
void removeNote(const std::string& sdRoot, uint64_t tid);
/// The copy is there, as it was written.
bool isInPlace(const std::string& sdRoot, const Installed& in);
/// Deletes the copy, and its folders when nothing else is in them. A file that isn't ours stays. False: it couldn't be deleted.
bool removeCopy(const std::string& sdRoot, const Installed& in);

/// False when the version can't be known now: nothing is removed then.
using VersionFn = std::function<bool(uint64_t tid, uint32_t& version)>;
/// Removes the copies made for another version of their game. Their notes stay: the app shows "out of date".
std::vector<Installed> removeOutdated(const std::string& sdRoot, const VersionFn& version);

}  // namespace scripthook
