#pragma once
/// @file lists.h
/// Achievement lists updated without a new app version. On every push to main, CI publishes on the "builds" branch:
///   lists.json         {"rev": <commit time>, "commit": "...", "files": {"<TID>.json": {"sha256": "...", "min_app": "0.22.0"}}}
///   lists_bundle.json  {"rev": ..., "files": {"<TID>.json": "<the file's text>"}}
/// The app downloads the index (and the bundle only when a list changed), checks each list (SHA-256, parses, needs
/// no newer app than this one) and writes it to <data>/lists/. The index is kept as <data>/lists_index.json.
/// Lists are used only while that set is newer than the app's built-in ones (romfs/lists_rev.txt, written by CI):
/// after an app update, older downloads are removed. Load order everywhere: built-in < lists/ < games/ (the
/// player's own lists always win). The live module reads lists/ too, so it never needs an update for new lists.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct ListsResult {
    bool ok = false;
    bool changed = false;          ///< the library should be rebuilt
    int updated = 0, removed = 0, skipped = 0, total = 0;
    std::string message;           ///< one line for the player
};

/// Fetches a file of the builds branch: returns the HTTP status (200 = ok), 0 = no connection.
using ListsFetch = std::function<int(const std::string& path, std::vector<uint8_t>& out, std::string& err)>;

/// Core (host-testable): dataDir holds lists/ and lists_index.json; builtinRev = the app's romfs/lists_rev.txt;
/// appVersion = APP_VERSION; now = unix time.
ListsResult updateLists(const ListsFetch& fetch, const std::string& dataDir, int64_t builtinRev, const std::string& appVersion, uint64_t now);
/// Removes downloaded lists that are not newer than the built-in ones. Returns the folder to load ("" = none).
std::string activeListsDir(const std::string& dataDir, int64_t builtinRev);
/// The app's built-in rev (0 when the build has none: local builds).
int64_t builtinListsRev(const std::string& romfsDir);
/// True when the last check is more than `hours` old (or never happened).
bool listsCheckDue(const std::string& dataDir, uint64_t now, int hours = 24);
/// -1 / 0 / 1 for "0.21.0" style versions.
int compareVersions(const std::string& a, const std::string& b);

/// App wrapper: GitHub (update.json repo/branch/token), plat::dataDir(), romfs rev, APP_VERSION.
ListsResult updateAchievementLists();
