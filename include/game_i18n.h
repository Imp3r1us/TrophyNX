/// @file game_i18n.h
/// Translates the achievements of one game (names and descriptions) with its language files, by achievement id:
/// romfs/lang/games/<code>/<TITLEID>.json (see i18n::gameText). A missing language, game or id leaves the list's own
/// English text. Call it right after applyGameDef(); the rules are never touched.
#pragma once
#include "achievements.h"
#include "i18n.h"
#include <cstdio>

inline void localizeGame(Game& g) {
    if (i18n::current() == "en") return;
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llX", (unsigned long long)g.id);
    for (Achievement& a : g.achs) {
        const char* n = i18n::gameText(hex, a.id, false);
        const char* d = i18n::gameText(hex, a.id, true);
        if (n) a.name = n;
        if (d) a.desc = d;
    }
}

/// The same for code that holds a name and a description apart from a Game (the module's memory and BotW live paths).
inline void localizeText(uint64_t titleId, const std::string& achId, std::string& name, std::string& desc) {
    if (i18n::current() == "en") return;
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llX", (unsigned long long)titleId);
    if (const char* n = i18n::gameText(hex, achId, false)) name = n;
    if (const char* d = i18n::gameText(hex, achId, true)) desc = d;
}
