/// @file prefs.h
/// General settings: sdmc:/switch/TrophyNX/prefs.json. Edited in the app (right stick: Settings), read by the app and
/// by the live module (shared code, like popup.json).
///   { "hide_generic": true, "hide_scout": false, "off_games": ["0100ABCD00012000"], "language": "fr",
///     "hidden_achievements": { "0100ABCD00012000": ["trophy_50"] },
///     "linked_achievements": { "0100ABCD00012000": { "trophy_7": { "to": "first_boss", "name": "First boss", "desc": "" } } } }
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

/// What a Scout achievement really is, chosen by the player: `to` is the id of one in the game's list; "" when only its
/// name is known (Steam's or PlayStation's list), then the Scout one takes that name and description.
struct ScoutLink {
    std::string to, name, desc;
    bool guess = false;   ///< not chosen one by one: from the list's order, once other links followed it
    ScoutLink() {}
    ScoutLink(const std::string& t, const std::string& n, const std::string& d, bool g = false) : to(t), name(n), desc(d), guess(g) {}
};
using ScoutLinks = std::map<std::string, ScoutLink>;   ///< by id of the Scout achievement

struct Prefs {
    bool hideGeneric = false;          ///< no play-time / play-days / come-back sets: only each game's own achievements
    bool hideScout = false;            ///< no achievements added by Scout: not shown, not counted, not watched by the live module
    std::string language;              ///< "" = the console's language (when there is a file for it), else a code: "en", "fr", "es"...
    std::vector<uint64_t> offGames;    ///< games TrophyNX leaves alone (no save reading, no live module, no popups)
    std::map<uint64_t, std::set<std::string>> hiddenAchs;   ///< single achievements of Scout the player hid, by game: like hideScout
    std::map<uint64_t, ScoutLinks> links;   ///< by game
};

Prefs loadPrefs(const std::string& dataDir);
bool savePrefs(const std::string& dataDir, const Prefs& p);
bool gameOff(const Prefs& p, uint64_t titleId);
void setGameOff(Prefs& p, uint64_t titleId, bool off);
void setAchievementHidden(Prefs& p, uint64_t titleId, const std::string& achId, bool hidden);
/// The ids hidden in this game (empty: none).
const ScoutLinks& scoutLinks(const Prefs& p, uint64_t titleId);
/// Names other players gave this game's Scout achievements ("scout_names" of the lists index the app downloads, lists.h): by id.
ScoutLinks sharedNames(const std::string& dataDir, uint64_t titleId);
const std::set<std::string>& hiddenAchievements(const Prefs& p, uint64_t titleId);
