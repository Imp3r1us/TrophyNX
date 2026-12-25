#pragma once
/// "Does this work?" on a game's page: the player says whether the achievements their save unlocked are right. The answer goes to
/// the collector of the shared saves (share.h); every day tools/pc2switch/reports.js counts the answers in a GitHub issue and
/// proposes the lists that players confirmed as tested. Nothing is sent before the player answers.
#include "achievements.h"
#include "prefs.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct Report {
    uint64_t id = 0;
    std::string key;             ///< random, one per game and console: a new answer replaces the old one
    uint32_t version = 0;        ///< installed version of the game (0 = not known)
    std::string display;         ///< the same as the player sees it, "1.2.0"
    uint64_t list = 0;           ///< Game::listHash: which achievement list the answer is about
    bool works = false;
    std::vector<std::string> unlocked, wrong, missing;   ///< achievement ids. wrong: unlocked too early; missing: earned, still locked
    std::string saveId;          ///< the collector's id of the save sent with it ("" = none)
};

/// What this console answered, <data>/reports.json.
struct ReportState {
    std::string key;
    uint32_t version = 0;
    uint64_t list = 0;
    bool works = false;
};
typedef std::map<uint64_t, ReportState> ReportStates;
ReportStates loadReportStates(const std::string& dataDir);
bool saveReportStates(const std::string& dataDir, const ReportStates& states);

/// The achievements an answer is about (indices in g.achs): the list's own that read the save, not Scout's nor the play-time ones.
std::vector<int> reportAchievements(const Game& g);
/// The question makes sense: a published list, the save was read, and it unlocked at least one of them.
bool canReport(const Game& g);

/// "Share my names": what the player linked Scout's numbered achievements to (Prefs::links). tools/pc2switch/names.js proposes
/// the names two players agree on; everybody then gets them with the lists. Sent only when the player says so.
struct NameState { std::string key, sent; };       ///< key: random, one per game and console; sent: the names as they were sent
typedef std::map<uint64_t, NameState> NameStates;  ///< <data>/names_sent.json
NameStates loadNameStates(const std::string& dataDir);
bool saveNameStates(const std::string& dataDir, const NameStates& states);
/// Scout's id -> the English name, for the game's links ({} = nothing to share).
std::map<std::string, std::string> namesToShare(const Game& g, const ScoutLinks& links);
std::string namesText(const std::map<std::string, std::string>& names);   ///< JSON object
std::string namesJson(uint64_t id, const std::string& key, const std::map<std::string, std::string>& names, const std::string& appVersion);
/// Sends them. The id on the collector, or "" with err.
std::string sendNames(uint64_t id, const std::string& key, const std::map<std::string, std::string>& names, std::string& err);

std::string reportJson(const Report& r, const std::string& appVersion);
/// Sends it. Its id on the collector, or "" with err.
std::string sendReport(const Report& r, std::string& err);

/// "Send logs" on a game's page: what Scout and the live module wrote about it, for when something doesn't work and copying files
/// off the SD card isn't possible. Sent only when the player says so; stays private on the collector (tools/pc2switch/logs.js).
struct LogFile { std::string name, text; };
/// Those that exist: Scout's log, analysis, hook and names of the game, its list, the end of live_log.txt, the page's debug log.
/// Not log.txt (every game, the user's name), a save or a password file.
std::vector<LogFile> collectLogs(const Game& g, const std::string& dataDir, const std::string& scoutDir);
std::string withoutUserIds(const std::string& text);   ///< 32 hex digits on their own (a user id) -> "<id>"
std::string logsJson(const Game& g, const std::string& gameVersion, const std::vector<LogFile>& files, const std::string& appVersion);
/// Sends them. The id on the collector, or "" with err.
std::string sendLogs(const Game& g, std::string& err);
