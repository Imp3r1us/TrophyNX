/// @file universal_i18n.h
/// Translates the generic play-time achievements (romfs/universal.json) with the language files: the keys
/// "univ.<achievement id>.name" and "univ.<achievement id>.desc". English keeps the text of universal.json
/// (a copy on the SD card with its own wording is left alone); a missing key leaves the English text.
#pragma once
#include "achievements.h"
#include "i18n.h"
#include <string>
#include <vector>

inline void localizeUniversal(std::vector<Achievement>& achs) {
    if (i18n::current() == "en") return;
    for (Achievement& a : achs) {
        const char* n = i18n::find(("univ." + a.id + ".name").c_str());
        const char* d = i18n::find(("univ." + a.id + ".desc").c_str());
        if (n) a.name = n;
        if (d) a.desc = d;
    }
}
