/// @file rules.h
/// Rule engine shared by the app and the background module (sys-trophynx): definition
/// parsing and save evaluation. Nothing in here touches Switch services directly; saves are read
/// through a SaveSource.
#pragma once
#include "prefs.h"
#include "achievements.h"
#include "gamefile.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <set>
#include <string>
#include <vector>

/// Read-only access to one title's save.
/// The app reads whole files (plenty of memory). The background module has a small fixed heap, so it
/// sets streaming(): hash/value saves are then read in chunks keeping only the wanted values,
/// fixed-offset saves read only the bytes they need, and tree saves are skipped when they would not
/// fit in memoryAvailable(). Values are identical either way.
class SaveSource {
public:
    virtual ~SaveSource() {}
    virtual bool open(uint64_t titleId) = 0;
    virtual void close() = 0;
    virtual std::string lastError() = 0;
    virtual bool readAll(const std::string& rel, std::vector<uint8_t>& out) = 0;
    virtual bool streaming() const { return false; }
    /// Used when streaming() is true.
    virtual bool fileSize(const std::string& /*rel*/, uint64_t& /*size*/) { return false; }
    virtual bool readAt(const std::string& /*rel*/, uint64_t /*off*/, void* /*buf*/, size_t /*len*/) { return false; }
    virtual size_t memoryAvailable() { return (size_t)-1; }
    /// Streaming sources (live module): try to make memoryAvailable() >= `bytes` (grows the module heap if the
    /// system has room). Lets every reader read a save file too big for the module's usual heap.
    virtual bool reserveMemory(size_t /*bytes*/) { return false; }
    /// Every file of the save (relative paths with "/", sizes): what the wildcards of "save_files" are matched against.
    virtual void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) { out.clear(); }
};

/// "save_files" of a definition with its wildcards (*.d2s) replaced by the matching files of the save.
/// A list without wildcards comes back unchanged, and the save is not listed.
std::vector<std::string> expandSaveFiles(const std::vector<std::string>& patterns, SaveSource& src);

struct GameDef {
    uint64_t id = 0;
    uint64_t listHash = 0;   ///< of the text of the list alone, without what a Scout hook laid over it
    uint64_t hash = 0;       ///< of the text of its file, and of the files layered on it (loadGameDefs)
    std::string name, reader, magic, xorKey;
    std::vector<std::string> unwrap;   ///< "unwrap": layers peeled before a tree reader ("gzip", "zlib", "deflate", "auto")
    std::string decrypt;     ///< "decrypt": "aes-ecb" -> the whole save file is AES-ECB, key = <key_file> (a string of the game's code)
    int decryptSkip = 0;     ///< "decrypt_skip": header bytes dropped after decrypting
    bool decryptHeaderless = false;   ///< "decrypt_headerless": the plain save is a bare Unreal property list (no GVAS header)
    std::string keyFile;     ///< "key_file": password of an encrypted save, read from <key dir>/<key_file> (never shipped)
    bool bigEndian = false;  ///< "endian": "big" -> binary_le reads big-endian integers (Xbox 360 / PowerPC saves)
    std::string sdSaveDir;   ///< "sd_save_dir": the save is a folder of the SD card (ports, recompilations), e.g. "sdmc:/switch/re3"
    uint64_t fileSize = 0;
    std::vector<SaveVersion> otherVersions;   ///< "other_versions": [{"file_size", "shift"}], see SaveVersion
    SaveAnchor anchor;       ///< "anchor": {"offset", "bytes": "45 4D ?? 00", "repeat"}, see SaveAnchor
    bool closeScan = true;   ///< "close_scan": false -> the background module doesn't scan it when the game closes
    bool liveSave = true;    ///< "live_save": false -> the background module doesn't read the save while the game runs
    std::vector<std::string> saveFiles;
    std::map<std::string, SlotLayout> slots;   ///< binary_le "slots": save file -> slot layout
    std::vector<Achievement> achs;
    long long steamApp = 0;  ///< "steam_app": the game's number on Steam, to download the names in other languages
    SupportInfo support;     ///< "support": verification status, confirmations, known limits (shown by the app only)
    /// A list TrophyScout made for its unlock hook alone ("_trophyscout_hook": {"created_list": true}): it adds to the
    /// game's own list (built-in or downloaded) instead of replacing it. See layerHookDef().
    bool hookLayer = false;
};

/// Lays a TrophyScout hook list (hook.hookLayer) over the game's own list: each hook achievement that is already in
/// base gets the hook's memory rule beside its own (hookMem) and its id as an alias; the others are added. The same one,
/// strongest first: same id, base's "steam" name = the hook's id, same name (case, accents and punctuation ignored),
/// same id without "ACH_" / "TROPHY_"..., same description. The last two only when a single achievement fits.
/// base keeps its reader, saves and texts. Returns how many were matched.
int layerHookDef(GameDef& base, const GameDef& hook);
/// "Scout achievements: hidden" (Prefs::hideScout): drops the ones Scout added, so they count nowhere. The list's own
/// achievements stay, with their hook rules.
void dropScoutAchievements(std::vector<Achievement>& achs);
/// The player's links (Prefs::links): a Scout achievement linked to another one of the list disappears into it, with its
/// memory rules and its id as an alias; one linked to a name only takes that name. A link whose achievement or target
/// is gone (list changed, hook removed) does nothing, or falls back to the name.
void applyScoutLinks(std::vector<Achievement>& achs, const ScoutLinks& links);
/// Found by Scout under a number or a code only: its name is its id ("Achievement 12"), and nobody linked it.
bool scoutUnnamed(const Achievement& a);
/// Names from other players (sharedNames), after the player's own links: only for the ones without a name.
void applySharedNames(std::vector<Achievement>& achs, const ScoutLinks& names);
/// Only from the play log (hours, days...): no save, no memory.
bool playLogOnly(const Achievement& a);
/// The single ones the player hid (Prefs::hiddenAchs): the same, for the achievements Scout added with one of these ids.
/// dropped: gets the ones taken out.
void dropHiddenAchievements(std::vector<Achievement>& achs, const std::set<std::string>& ids, std::vector<Achievement>* dropped = nullptr);
/// The memory rule the live module watches for an achievement: its rule when that is a memory rule, else its hook rule
/// ("_hook_rule"), else none. With "any" / "all" rules: the first of liveMemRules().
const mem::MemRule* liveMemRule(const Achievement& a);
/// Every memory rule the live module watches for an achievement; any of them unlocks it: a memory rule, the memory
/// rules of an "any", the merged memory part of an "all" (see liveNeedsSave), then the TrophyScout hook ("_hook_rule").
void liveMemRules(const Achievement& a, std::vector<const mem::MemRule*>& out);
/// True when m (one of liveMemRules(a)) only counts while the last save read meets every save rule: the memory part
/// of an "all" that also has save rules.
bool liveNeedsSave(const Achievement& a, const mem::MemRule* m);

/// One definition file (romfs/games/<TITLEID>.json). Returns false if the text isn't usable JSON or
/// has no title_id; achievement errors are appended to err (the definition is still returned).
bool parseGameDef(const char* text, GameDef& out, std::string& err);
/// Every *.json of dir; a later definition for the same title replaces the earlier one.
/// `only`: files named after a title ID that is not in it are skipped without being read.
void loadGameDefs(const std::string& dir, std::map<uint64_t, GameDef>& defs, std::string& errors, std::vector<std::string>& loaded,
                  const std::set<uint64_t>* only = nullptr);
void loadUniversal(const std::string& path, std::vector<Achievement>& perGame, std::vector<Achievement>& global, std::string& errors);
/// Copies the reader settings and achievements of a definition into a game.
void applyGameDef(Game& g, const GameDef& d);

/// Support status of games that have no list yet (romfs/support.json, then the SD card's support.json):
/// { "games": { "<TITLEID>": { "name", "status": "requested" | "in_progress", "ref", "limits" } } }.
/// A later file replaces an earlier entry. Returns false when the file exists but is not usable JSON.
bool parseSupportIndex(const char* text, std::map<uint64_t, SupportInfo>& out, std::string& errors);
void loadSupportIndex(const std::string& path, std::map<uint64_t, SupportInfo>& out, std::string& errors);
UnlockSource unlockSource(const Game& g);
/// What the app shows for g: only claims what g.support (and g.reader) back up. "tested" without any confirmation that
/// cites evidence is NeedsTesting; a status that doesn't fit the game (e.g. "tested" on a play-time set) is ignored.
SupportLevel supportLevel(const Game& g);
/// English description for the log (X): the level, the confirmations, the limits, and why a written status was not used.
std::vector<std::string> supportLog(const Game& g);

/// Folder of the save passwords ("key_file" of a definition), e.g. sdmc:/switch/TrophyNX/keys. Empty = none.
void setSaveKeyDir(const std::string& dir);
/// Where the app looks for a game's global-metadata.dat to find a missing password (recursively), e.g. the keys
/// folder and nxdumptool's output folder (sdmc:/nxdumptool/NCA FS/User/Extracted/...).
void setSaveKeySearchDirs(const std::vector<std::string>& dirs);
/// Reads files of the installed game itself (romfs with its update, e.g. "Data/resources.assets"), so a missing
/// password can be found with no dump at all. Set by the app and the live module. Not set: dumps only.
void setSaveKeyGameReader(GameFileOpener fn);

/// Reads the save of g (g.reader, g.saveFiles...) and sets a.value of its save-based achievements,
/// g.saveStatus and g.debug.
void evaluateSave(Game& g, SaveSource& src);
/// Play-log achievements ("playtime_hours", "launches") of `achs` met by these statistics and not in `done`
/// (ids), in list order. Used by the live module while a game runs; the app evaluates the same rules on its scans.
std::vector<const Achievement*> playStatsMet(const std::vector<Achievement>& achs, double hours, double launches,
                                             const std::set<std::string>& done);
/// universal.json from its text (the live module embeds it). False when the text is not JSON.
bool parseUniversal(const char* text, std::vector<Achievement>& perGame, std::vector<Achievement>& global, std::string& errors);
inline bool isPlayStatsRule(RuleType t) { return t == RuleType::PlaytimeHours || t == RuleType::Launches; }
inline bool isSaveRule(RuleType t) { return t == RuleType::Flag || t == RuleType::Count || t == RuleType::Sum; }
inline bool isCompositeRule(RuleType t) { return t == RuleType::Any || t == RuleType::All; }
/// Read from the save, so evaluateSave sets a.value: save rules, and "any" / "all" rules that have a save rule.
inline bool readsSave(const Rule& r) {
    if (isSaveRule(r.type)) return true;
    if (!isCompositeRule(r.type)) return false;
    for (const Rule& b : r.branches) if (isSaveRule(b.type)) return true;
    return false;
}
/// Unlocked by reading the save alone (the app, and the live module's save reads) once a.value >= rule.target: save
/// rules, an "any" with a save rule, an "all" made of save rules only (one with a memory part is the live module's).
inline bool saveUnlocks(const Rule& r) {
    return readsSave(r) && (r.type != RuleType::All || r.mem.all.empty());
}
/// "Play-time achievements: hidden" (Prefs::hideGeneric): also drops the ones inside a game's own list that only count
/// playing (play time, launches, days, screenshots...). Save and live-memory achievements stay.
void dropPlayLogAchievements(std::vector<Achievement>& achs);
/// Testing aid for the live module: when <dataDir>/test_read.flag exists, every game with a save reader gets one extra
/// achievement that is met as soon as the MODULE reads its save. The app shows it but never unlocks it (it would
/// prove nothing about the module). Delete the file to remove it.
inline const char* const TEST_READ_ID = "test_live_read";
void addTestReadAchievement(Game& g, const std::string& dataDir);
