/// @file hookstate.h
/// Which games Scout analyzed and which have its hook installed, read from the SD card (folder names only, one
/// listing per folder, whatever the number of games).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include "achievements.h"

/// sdRoot ends with '/'. dataDir: TrophyNX's folder, for the live module's stale_patches.txt.
std::map<uint64_t, HookState> readHookStates(const std::string& sdRoot, const std::string& dataDir);
/// The title's hook was just made again or removed: the live module's "out of date" note no longer applies.
void forgetStalePatch(const std::string& dataDir, uint64_t tid);
