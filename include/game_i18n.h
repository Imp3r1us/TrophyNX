/// @file game_i18n.h
/// Translates the achievements of one game (names and descriptions) with its language files, by achievement id:
/// romfs/lang/games/<code>/<TITLEID>.json (see i18n::gameText). A missing language, game or id leaves the list's own
/// English text, or the name downloaded from Steam in that language (i18n::downloadedTexts). Call it right after applyGameDef(); the rules are never touched.
#pragma once
#include "achievements.h"
#include "i18n.h"
#include <algorithm>
#include <cstdio>

inline void localizeAchs(uint64_t titleId, std::vector<Achievement>& achs) {
    if (i18n::current() == "en" || achs.empty()) return;
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llX", (unsigned long long)titleId);
    i18n::downloadedTexts(hex, [&](const std::string& id, const std::string& name, const std::string& desc) {
        for (Achievement& a : achs) {
            if (a.id != id) continue;
            if (std::find(a.linked.begin(), a.linked.end(), a.id) != a.linked.end()) break;   // the player chose its name
            a.name = name;
            if (!desc.empty()) a.desc = desc;
            break;
        }
    });
    for (Achievement& a : achs) {
        const char* n = i18n::gameText(hex, a.id, false);
        const char* d = i18n::gameText(hex, a.id, true);
        if (n) a.name = n;
        if (d) a.desc = d;
    }
}

inline void localizeGame(Game& g) { localizeAchs(g.id, g.achs); }

/// The same for code that holds a name and a description apart from a Game (the module's memory and BotW live paths).
inline void localizeText(uint64_t titleId, const std::string& achId, std::string& name, std::string& desc) {
    if (i18n::current() == "en") return;
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llX", (unsigned long long)titleId);
    i18n::downloadedTexts(hex, [&](const std::string& id, const std::string& n, const std::string& d) {
        if (id != achId) return;
        name = n;
        if (!d.empty()) desc = d;
    });
    if (const char* n = i18n::gameText(hex, achId, false)) name = n;
    if (const char* d = i18n::gameText(hex, achId, true)) desc = d;
}
