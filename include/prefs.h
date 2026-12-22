/// @file prefs.h
/// General settings: sdmc:/switch/TrophyNX/prefs.json. Edited in the app (right stick: Settings), read by the app and
/// by the live module (shared code, like popup.json).
///   { "hide_generic": true, "hide_scout": false, "off_games": ["0100ABCD00012000"], "language": "fr" }
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Prefs {
    bool hideGeneric = false;          ///< no play-time / play-days / come-back sets: only each game's own achievements
    bool hideScout = false;            ///< no achievements added by Scout: not shown, not counted, not watched by the live module
    std::string language;              ///< "" = the console's language (when there is a file for it), else a code: "en", "fr", "es"...
    std::vector<uint64_t> offGames;    ///< games TrophyNX leaves alone (no save reading, no live module, no popups)
};

Prefs loadPrefs(const std::string& dataDir);
bool savePrefs(const std::string& dataDir, const Prefs& p);
bool gameOff(const Prefs& p, uint64_t titleId);
void setGameOff(Prefs& p, uint64_t titleId, bool off);
