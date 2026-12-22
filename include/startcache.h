#pragma once
/// @file startcache.h
/// What the last start already worked out, so the next one only reads what changed: the values read from each save, the
/// installed games' names, the play log. Kept in <data>/cache/. A file that is missing, cut short or written by another
/// version is ignored: everything is then read as before. Portable: host/test/test_startcache.cpp.
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "achievements.h"

uint64_t fnv1a(const void* data, size_t n, uint64_t h = 1469598103934665603ULL);

/// Results of the save rules, per game, for one user.
struct SaveCache {
    struct Entry {
        std::string key;                        ///< saveCacheKey() at the time
        std::map<std::string, double> values;   ///< achievement id -> value, save rules only
        std::vector<std::string> log;           ///< the lines evaluateSave() added to Game::debug
    };
    std::map<uint64_t, Entry> games;
    bool changed = false;

    bool load(const std::string& path, const std::string& version);
    bool save(const std::string& path, const std::string& version);
    /// Fills the game's values as evaluateSave() would. False (and nothing touched): read the save.
    bool restore(Game& g, const std::string& key) const;
    /// Keeps what evaluateSave() just found: `logFrom` = size of g.debug before it. Only a save that was read (Ok).
    void keep(const Game& g, const std::string& key, size_t logFrom);
};

/// Everything a save's result depends on. "" = can't be told, always read the save. `mark`: plat::saveMarks().
std::string saveCacheKey(const Game& g, const std::string& mark);

/// Names of the installed games: "stamp" changes when the console's record of the game does (update, launch).
struct NameCache {
    struct Entry { std::string stamp, name; };
    std::map<uint64_t, Entry> games;
    bool load(const std::string& path, const std::string& version);
    bool save(const std::string& path, const std::string& version) const;
};

/// The user's opens and closes of games in the play log, up to its entry `last`.
struct PlayEventCache {
    struct Event { uint64_t program = 0, time = 0; int type = 0; };
    int32_t start = 0, last = -1;   ///< the log's first entry then, and the last entry seen
    uint64_t lastTime = 0;          ///< when that entry was written: tells a play log that was reset
    int read = 0;
    std::vector<Event> events;
    bool load(const std::string& path, const std::string& version);
    bool save(const std::string& path, const std::string& version) const;
};
