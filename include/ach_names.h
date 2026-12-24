/// @file ach_names.h
/// Achievement names in the player's language, downloaded from Steam. Steam's public achievement page of a game exists
/// in many languages: the app reads the one of the chosen language and keeps, for each achievement of the game's list,
/// its name and description there in <data>/lang/steam/<code>/<TITLEID>.txt (format: i18n::downloadedTexts, which the
/// app and the live module read). Translations made by hand (romfs/lang/games, SD card lang/games) win over it.
/// Only the game's Steam number is sent. App only; no console calls here (host/test/test_ach_names.cpp).
#pragma once
#include "achievements.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace achnames {

/// Steam's name of a language ("pt" -> "brazilian"), "" when Steam doesn't have it or for English.
std::string steamLanguage(const std::string& code);

enum class Page { Ok, Failed, Cancelled };
/// Downloads the achievement page of a Steam game in one of Steam's languages.
using Fetch = std::function<Page(long long app, const std::string& steamLang, std::string& page)>;

/// One achievement to find on the page. `name`: its English one.
struct Want { std::string id, steam, name; };
/// The achievements of a game that can have a name on Steam: made from Steam's list ("steam"), or found by Scout.
std::vector<Want> wanted(const Game& g);

/// The file of a game has to be downloaded: missing, made for another number of achievements, or a month old.
bool due(const std::string& dataDir, const std::string& code, uint64_t titleId, size_t wanted, uint64_t now);

/// Downloads one game's names. When Steam has none in that language (or it isn't that game), the file is written
/// without texts, so it isn't asked again for a month. `texts`: how many were written.
Page download(const Fetch& fetch, const std::string& dataDir, const std::string& code, uint64_t titleId, long long app,
              const std::vector<Want>& want, uint64_t now, int& texts);

/// At start-up, at most once a day for a language.
bool checkDue(const std::string& dataDir, const std::string& code, uint64_t now);
void checked(const std::string& dataDir, const std::string& code, uint64_t now);

}  // namespace achnames
