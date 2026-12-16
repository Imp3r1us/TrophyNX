/// @file store.h
/// Unlock store shared with the app: sdmc:/switch/TrophyNX/unlocks/<user>.json,
/// key "TITLEID/achId" -> unix time of the unlock.
#pragma once
#include <switch.h>
#include <cstdint>
#include <map>
#include <string>

/// sdmc:/switch/TrophyNX, or the folder of the app's old name (sdmc:/switch/SwitchAchievements) until the
/// app has moved it: checked on each call, so the module never creates the new folder before the move.
std::string dataDir();
/// Switches the texts to the language chosen in the app (prefs.json), see i18n.h. Cheap: call it now and then.
void langSync();

/// Hex key of a user, same format as the app's unlock files.
std::string userKeyOf(const AccountUid& uid);
/// Last user who opened a game ("" if none): the one playing / who just played.
std::string lastUser(AccountUid* uidOut = nullptr);
/// The user's unlocks whose key starts with prefix ("TITLEID/": one game's; empty: all). Read in pieces (store_file.h):
/// pass the running game's prefix, the module never needs the whole file in memory.
std::map<std::string, uint64_t> loadStore(const std::string& user, const std::string& prefix = "");
/// Adds the entries of m that the file doesn't have yet (the others are left as they are): pass the map from
/// loadStore(user, prefix) with the new unlocks added. Written to a temporary file, then renamed over the old one.
void addToStore(const std::string& user, const std::map<std::string, uint64_t>& m);
