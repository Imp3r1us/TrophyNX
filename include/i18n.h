/// @file i18n.h
/// Texts in several languages. Every user-facing text lives in a language file (romfs/lang/<code>.json, a flat JSON
/// object "key": "text"); the code only knows the keys. English is the fallback for a missing key, then the key itself.
///   Placeholders are written {name} in the text and filled by fmt(): "{n} / {total} achievements".
///   Plurals use two keys, "<key>.one" and "<key>.other": see plural().
/// Shared by the app and the live module (sysmodule/source/shared_i18n.cpp). See docs/translating.md.
#pragma once
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace i18n {

typedef std::initializer_list<std::pair<const char*, std::string>> Args;

/// The text of a key in the current language (English, then the key itself when missing).
const char* tr(const char* key);
/// The text of a key, or nullptr when neither the language nor English has it (tr() would give the key back).
const char* find(const char* key);
/// The same with the {name} placeholders replaced.
std::string fmt(const char* key, Args args);
/// Picks "<key>.one" or "<key>.other" for `n` (French counts 0 as singular: "lang.plural": "n01" in its file; Russian
/// has more forms, "slavic": "<key>.few" for 2-4, 22-24..., "<key>.one21" for 21, 31... when ".one" has no number) and
/// fills {n} with the number, plus the other args.
std::string plural(const char* key, long long n, Args args = {});

/// Where the built-in language files are. The app: a folder (romfs/lang). The live module: one JSON object holding all
/// of them, {"en": {...}, "fr": {...}}, embedded at build time (sysmodule/make_data.sh).
void setBuiltinDir(const std::string& dir);
void setBuiltinBundle(const char* json, size_t size);
/// Language files a player or translator puts on the SD card (sdmc:/switch/TrophyNX/lang/<code>.json) win over the
/// built-in ones, so a translation can be tried without a new build.
void setUserDir(const std::string& dir);

/// "" or "auto" -> the console's language when a file exists for it, else "en". Any other code is kept as it is.
std::string resolve(const std::string& pref);
/// The console's system language as a two-letter code ("en" when unknown or on the host).
std::string systemLanguage();

/// Loads English, then `code` on top of it. Returns false when `code` has no file (English stays active).
/// Pointers returned by tr() before the call stay valid.
bool load(const std::string& code);
/// load(resolve(pref)) unless it is already the active language: cheap to call before every popup.
void select(const std::string& pref);
const std::string& current();

struct LangInfo { std::string code, name; };
/// Languages with a file (built-in or on the SD card), "en" first, then by code. `name` is the language's own name.
std::vector<LangInfo> available();

/// Names and descriptions of one game's achievements in the current language (romfs/lang/games/<code>/<TITLEID>.json,
/// SD card: switch/TrophyNX/lang/games/<code>/<TITLEID>.json, which wins; the live module gets them packed in its
/// bundle as "g.<TITLEID>.<achievement id>.name|desc" keys). `titleId` is 16 upper-case hex digits. nullptr when the
/// language has no text for it: the caller keeps the list's own (English) text. See docs/translating.md.
const char* gameText(const std::string& titleId, const std::string& achId, bool desc);

/// The names downloaded from Steam for a game in the current language (ach_names.h): calls back with each achievement's
/// id, name and description ("" when Steam hides it). <user dir>/steam/<code>/<TITLEID>.txt, read line by line: the live
/// module keeps nothing of it in memory. gameText() wins over them. See localizeGame().
void downloadedTexts(const std::string& titleId, const std::function<void(const std::string& id, const std::string& name, const std::string& desc)>& each);

/// Parses one language file / bundle entry. Exposed for the tests.
bool parseFlat(const std::string& json, std::vector<std::pair<std::string, std::string>>& out);
/// The {name} placeholders of a text, in order of appearance without duplicates (the tests compare them across languages).
std::vector<std::string> placeholders(const std::string& text);

}  // namespace i18n

/// TR("key"): the text as a const char*. For a std::string with values use i18n::fmt / i18n::plural.
#define TR(key) i18n::tr(key)
