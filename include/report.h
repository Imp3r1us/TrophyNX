#pragma once
/// "Does this work?" on a game's page: the player says whether the achievements their save unlocked are right. The answer goes to
/// the collector of the shared saves (share.h); every day tools/pc2switch/reports.js counts the answers in a GitHub issue and
/// proposes the lists that players confirmed as tested. Nothing is sent before the player answers.
#include "achievements.h"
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
std::string reportJson(const Report& r, const std::string& appVersion);
/// Sends it. Its id on the collector, or "" with err.
std::string sendReport(const Report& r, std::string& err);
