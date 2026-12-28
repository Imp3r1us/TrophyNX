#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>
#include "platform.h"
#include "memrules.h"

enum class RuleType {
    /// Save-based (reader "gamedata_hash": BotW-style u32 hash / u32 value pairs)
    Flag,          ///< one flag/value >= target
    Count,         ///< number of listed flags that are non-zero
    Sum,           ///< sum of listed values
    /// Play-statistics based, available for every game
    PlaytimeHours,
    Launches,
    /// Play history (system play log) and album, available for every game
    DaysPlayed,    ///< distinct days the game was played
    StreakDays,    ///< most days in a row
    ComebackDays,  ///< most days away before playing again
    WeekendDays,   ///< distinct Saturdays / Sundays the game was played
    WeekdaysCovered,  ///< how many of the 7 days of the week the game was played on
    SpanDays,      ///< days between the first and the last time the game was played
    Screenshots,   ///< album screenshots of the game
    Videos,        ///< album video clips of the game
    /// Global (across all games)
    GamesPlayed,
    TotalHours,
    UnlockedTotal,
    DaysTotal,     ///< distinct days with any game played
    StreakTotal,   ///< most days in a row with any game played
    CapturesTotal, ///< album screenshots + videos, all games
    GamesOneDay,   ///< most different games played on one day
    /// Live: a value in the running game's memory (memrules.h), checked by the background module only
    Memory,
    /// Composite: a list of save rules and memory rules ("rules"). See Rule::branches.
    Any,           ///< "any": one rule is enough
    All,           ///< "all": every rule must hold
};

struct Rule {
    RuleType type = RuleType::Flag;
    std::vector<uint32_t> hashes;
    bool isFloat = false;
    bool hasEquals = false;   ///< count/flag: value must equal this (e.g. murmur3("Clear") in TotK)
    uint32_t equals = 0;
    double target = 1;
    double divisor = 1;   ///< progress shown as value/divisor (e.g. quarter hearts -> hearts)
    bool showProgress = true;
    /// "binary_le" reader: little-endian integers at fixed file offsets
    std::vector<uint32_t> offsets;
    /// "ranges": runs of values, "count" of them from "start", "stride" bytes apart: thousands of flags in a few numbers
    struct Range { uint32_t start = 0, count = 0, stride = 0; };
    std::vector<Range> ranges;
    /// "find": the value sits right after this text (a whole word) in the file, for saves that hold "name, value" records of
    /// changing length. Offsets are counted from the end of the text; without an offset the value is 1 when the text is there.
    std::string find;
    bool findUtf16 = false;   ///< "utf16": the text is in the file as UTF-16 (.NET / Unity binary saves)
    int item = -1;            ///< "item": >= 0: the value is this entry of the text list "[ , , 1, ]" that follows the text (blank = 0)
    std::string jsonPath;     ///< "json_path": the value is at this path in the JSON list or object that follows the text (with each_min / each_below)
    int size = 4;          ///< bytes per value (1, 2 or 4)
    double maxSane = 0;    ///< > 0: values above this are treated as garbage (offset moved in a game update)
    uint32_t mask = 0;     ///< != 0: each value becomes 1 when any of these bits is set, else 0 (bit flags)
    std::vector<uint32_t> masks;   ///< "masks": one mask per offset (same order), instead of one for all
    bool bits = false;     ///< "bits": each value counts its set bits (within mask, if any): chests opened, reports found...
    /// "needs": the rule only counts when the value at needsOffset is >= needsMin (e.g. a table long enough
    /// to hold this entry: DLC achievements in Binding of Isaac)
    bool hasNeeds = false;
    uint32_t needsOffset = 0;
    int needsSize = 4;
    double needsMin = 1;
    /// "file": only this save file (and its slots) counts, for games whose save_files hold different layouts
    std::string file;
    /// "byml" / "json" readers: paths into the document tree (see byml.h, json_doc.h), e.g. "ShineData[*]/IsGet"
    std::vector<std::string> paths;
    /// "diff": true (path readers, exactly 2 paths): each value is paths[0][i] - paths[1][i] (the lists line up), e.g. a reign's
    /// end year minus its start year. flag takes the largest difference, count the non-zero ones, sum adds them up.
    bool diff = false;
    /// "each_min" / "each_below" (path readers): only the matched values >= each_min and/or < each_below take part (after "diff").
    /// With one of them, count counts those items ("3 characters at level 50 or more"), flag takes the largest of them, sum adds them.
    bool hasEachMin = false, hasEachBelow = false;
    double eachMin = 0, eachBelow = 0;
    bool hasEqualsStr = false;  ///< byml/json: matched values must equal this (string, number, true/false)
    std::string equalsStr;
    /// "requires" (path readers): the rule only counts in a file where every condition holds. A condition
    /// reads the largest value at its path (missing = 0) and checks value >= min and/or value < below,
    /// e.g. reached the last checkpoint and never died.
    struct Require {
        std::string path;
        bool hasMin = false, hasBelow = false;
        double min = 0, below = 0;
    };
    std::vector<Require> reqs;
    /// "memory": per-build addresses, value type and comparison (target/max are copied into it)
    mem::MemRule mem;
    /// "any" / "all": the rules it combines (save rules: flag, count, sum; memory rules). No nesting.
    ///   any: the save rules here, each memory rule here too (type Memory): one of them unlocks it.
    ///   all: only the save rules are here; the memory rules are merged into `mem` (every condition on the same
    ///        check). The app (save only) never unlocks an "all" that has a memory part; the live module unlocks it
    ///        when the memory part holds while its last save read meets every save rule.
    /// value / target: any -> 1 when a save rule is met / 1; all -> save rules met / save rules (at least 1).
    std::vector<Rule> branches;
};

struct Achievement {
    std::string id, name, desc;
    int points = 10;
    bool hidden = false;   ///< description hidden until unlocked
    std::string tier;      ///< optional popup medal ("bronze"...); default from points
    std::string steam;     ///< "steam": the PC (Steam) API name, for lists made from Steam (matches TrophyScout's ids)
    Rule rule;
    /// "_hook_rule": a TrophyScout unlock hook's memory rule next to the list's own rule (either one unlocks it; only
    /// the live module reads memory). See liveMemRule().
    bool hasHookMem = false;
    mem::MemRule hookMem;
    /// Made by Scout ("_source": "trophyscout-..."), not written for the game's list. A list achievement that only got a
    /// hook rule beside its own (hasHookMem) is not one.
    bool scout = false;
    /// Ids of the Scout achievements merged into this one (layerHookDef): an unlock saved under one of them counts here.
    std::vector<std::string> aliases;
    /// Scout achievements the player linked to this one (applyScoutLinks): their ids (its own id when it only took a name),
    /// and their memory rules: each unlocks it too.
    std::vector<std::string> linked;
    std::vector<mem::MemRule> linkedMem;
    /// One of the list's own that a Scout hook unlocks too.
    bool hookBeside() const { return !scout && (hasHookMem || !linkedMem.empty()); }
    /// runtime
    double value = 0;
    bool unlocked = false;
    bool isNew = false;
    uint64_t unlockTime = 0;
};

/// "binary_le" reader, "slots": one save file holding many save slots at base + i * stride (Kingdom Hearts HD
/// 1.5+2.5 ReMIX keeps every slot of a game in one .png). Each slot is read like a file of its own; offsets are
/// relative to the slot. A slot counts only when its magic matches and its check value is within [min, max].
struct SlotLayout {
    uint64_t base = 0, stride = 0;
    int count = 0;
    std::string magic;          ///< required bytes at the start of the slot ("" = any)
    bool hasCheck = false;
    uint32_t checkOffset = 0;
    int checkSize = 4;
    double checkMin = 1, checkMax = 0;   ///< checkMax 0 = no upper limit
};

/// binary_le, "other_versions": the save of another version of the game, told by its size. Same values, but their
/// offsets moved by `shift` bytes (0 = the file only grew at its end).
struct SaveVersion {
    uint64_t fileSize = 0;
    int64_t shift = 0;
};

/// binary_le, "anchor": bytes that a save of any version has exactly once, next to the list's values. In a save of an unknown
/// size, the place where they are gives the shift. Found nowhere or twice: the save is refused, never guessed.
struct SaveAnchor {
    uint32_t offset = 0;                ///< where the bytes are in the version of file_size
    std::vector<uint8_t> bytes, known;  ///< known[i] 0 = "??": any byte
};

/// What Scout did for a game, from its files on the SD card (hookstate.h).
enum class HookState {
    None,        ///< never analyzed
    Analyzed,    ///< analyzed, no hook could be made
    Ready,       ///< a hook was made, but its patch isn't installed
    Installed,   ///< the patch is in atmosphere/exefs_patches
    Stale,       ///< installed, but for another version of the game (seen by the live module)
};

enum class SaveStatus { None, Ok, NoSave, Unreadable, NeedsKey };   ///< NeedsKey: encrypted save, its password file is missing

/// How far a game's support goes, as the repository can show it ("support" of a definition, romfs/support.json for games
/// without a list). Only what has evidence is claimed: a list that nobody confirmed is NeedsTesting, never Tested.
enum class SupportLevel {
    None,           ///< no list and no request on record: play-time achievements only
    PlaytimeOnly,   ///< a themed play-time set (the save can't be read yet)
    Requested,      ///< asked for (an issue), no list yet
    InProgress,     ///< being worked on (save batch shared, reader in the making...)
    NeedsTesting,   ///< a save-based list that no player has confirmed yet
    Tested,         ///< a player confirmed it unlocks correctly (evidence on record)
};

/// Where a game's own achievements come from, for the player: read in the save, or only with an unlock hook made by Scout.
enum class UnlockSource { None, Save, SaveOrHook, Hook };   ///< SaveOrHook: from the save, a hook can be added

/// One confirmation of a list: "evidence" is required (an issue / PR / report saying it works), "version" when known.
struct SupportTest {
    std::string version, evidence, date;
};

struct SupportInfo {
    std::string status;               ///< as written: "tested", "needs_testing", "in_progress", "requested" ("" = not given)
    std::vector<SupportTest> tested;  ///< confirmations
    std::string limits;               ///< known compatibility limits ("" = none on record)
    std::string ref;                  ///< where the work is tracked ("issue #35")
    std::string name;                 ///< romfs/support.json only: the game's name (games without a list)
    std::string hook;                 ///< romfs/support.json "hooks": "works" (seen on a console), "untested", "" = none known
    bool hasEvidence() const {
        for (const SupportTest& t : tested) if (!t.evidence.empty()) return true;
        return false;
    }
};

struct Game {
    uint64_t id = 0;
    std::string name;
    std::vector<uint8_t> iconJpeg;
    PlayStats stats;
    std::string reader;                 ///< "" when the game only has universal achievements
    std::vector<std::string> saveFiles; ///< relative paths inside the save
    uint64_t fileSize = 0;              ///< binary_le: required file size (0 = any)
    std::vector<SaveVersion> otherVersions;   ///< binary_le: other sizes the save can have ("other_versions")
    SaveAnchor anchor;                  ///< binary_le: finds the values in a save of an unknown size ("anchor"); no bytes = none
    std::string magic;                  ///< binary_le: required bytes at offset 0
    std::map<std::string, SlotLayout> slots;   ///< binary_le: save file -> its slot layout ("slots")
    std::string xorKey;                 ///< tree readers: repeating-key XOR undone before parsing ("xor_key")
    std::vector<std::string> unwrap;    ///< tree readers: layers peeled after the XOR ("unwrap": gzip, zlib, deflate, auto)
    std::string decrypt;                ///< "decrypt": "aes-ecb": the save file is AES-ECB, the key is <key_file> (see aesSaveUnwrap)
    int decryptSkip = 0;                ///< "decrypt_skip": header bytes dropped after decrypting
    bool decryptHeaderless = false;     ///< "decrypt_headerless": the plain save is a bare Unreal property list
    std::string keyFile;                ///< encrypted saves: password file in <data folder>/keys ("key_file")
    bool bigEndian = false;             ///< binary_le: integers are big-endian ("endian": "big")
    uint64_t defHash = 0;               ///< of the list's files (GameDef::hash): a list that changed reads the save again
    uint64_t listHash = 0;              ///< which published list this is (built in or downloaded); 0: the player's own, or a port's (report.h)
    std::string sdSaveDir;              ///< save kept in a folder of the SD card instead of the console's save data ("sd_save_dir")
    std::vector<Achievement> achs;
    long long steamApp = 0;             ///< "steam_app": the game's number on Steam (names in other languages, ach_names.h); 0 = not known
    std::map<std::string, std::string> englishNames;   ///< the list's own names by id, when another language replaced them (app only)
    SaveStatus saveStatus = SaveStatus::None;
    bool otherVersion = false;          ///< Unreadable because the save's size or header isn't the list's: another version of the game
    bool hasDefinition = false;
    SupportInfo support;                ///< the definition's "support", or the romfs/support.json entry of a game without a list
    bool off = false;                  ///< prefs.json "off_games": TrophyNX does not read this game's save
    HookState hook = HookState::None;
    int scoutAdded = 0;                 ///< achievements Scout added to the list (also counted when they are hidden)
    std::vector<Achievement> hiddenAchs;   ///< Scout's, hidden one by one by the player: not in achs, listed to show them again
    int scoutBeside = 0;                ///< the list's own achievements that also have a hook rule
    int unlocked = 0, points = 0, maxPoints = 0;
    std::vector<std::string> debug;     ///< what happened during the last scan (shown with X)
};

struct Library {
    std::vector<Game> games;        ///< games[0] is the global "Overview"
    int totalUnlocked = 0, totalCount = 0, totalPoints = 0;
    std::vector<std::pair<int, int>> newlyUnlocked; ///< (game index, ach index)
    std::string loadErrors;
    std::vector<std::string> defsLoaded; ///< "romfs:/games/X.json (33 achievements)"
    std::vector<std::string> portLog;    ///< what was found for the forwarders of unofficial ports (ports.h)
    std::string liveStatus;
    int liveTone = 0;   ///< of liveStatus: 1 running, -1 a problem, 0 neutral (not installed)
    std::string phase;   ///< what buildLibrary is doing now ("Loading games", "Checking saves"): shown on the loading screen
};

uint32_t crc32str(const std::string& s);

/// Loads definitions, scans the console, evaluates everything and persists unlocks.
/// reuseListing: keep the games (names, icons) already in `lib` instead of asking the console again: only the lists and saves are read
/// (after new achievement lists were downloaded, nothing about the installed games has changed).
void buildLibrary(Library& lib, plat::ProgressFn progress, void* ctx, bool reuseListing = false);
/// Re-reads saves and stats for already listed games (Y = rescan).
/// Reads everything again (the Y button), also the saves that did not change.
void rescanLibrary(Library& lib, plat::ProgressFn progress, void* ctx);
/// Re-locks achievements (removes them from the unlock file).
/// gameIndex = -1 -> everything for this user; achIndex = -1 -> the whole game.
/// Returns how many unlocks were removed.
int relockAchievements(Library& lib, int gameIndex, int achIndex);
/// The player says they already have this one (earned before Scout's hook was there): unlocked now, like any other.
/// false: the unlock file could not be written, nothing changes.
bool markUnlocked(Library& lib, int gameIndex, int achIndex);

uint32_t murmur3str(const std::string& s);

/// Reader for saves made of u32 hash / u32 value pairs:
///  "gamedata_hash": BotW game_data.sav (crc32 names, pairs from 0x0C, LE on Switch / BE on Wii U)
///  "totk_progress": TotK progress.sav (murmur3 names, magic 01020304, pairs from 0x28 until MetaData.SaveTypeHash)
class GamedataSave {
public:
    bool parse(std::vector<uint8_t>&& data, const std::string& format);
    /// Low-memory variant (background module): reads the file in chunks through `read(offset, buf, len)`
    /// and keeps only the values of `wanted` hashes. Same results as parse() for those hashes.
    bool parseStream(const std::function<bool(uint64_t, uint8_t*, size_t)>& read, uint64_t size,
                     const std::string& format, const std::unordered_set<uint32_t>& wanted);
    bool get(uint32_t hash, uint32_t& out) const;
    bool littleEndian() const { return m_le; }
    size_t entryCount() const { return m_filtered ? m_pairs : m_index.size(); }
private:
    std::vector<uint8_t> m_data;
    std::unordered_map<uint32_t, uint32_t> m_index; ///< hash -> offset of first value (parseStream: hash -> value)
    bool m_filtered = false;
    size_t m_pairs = 0;     ///< parseStream: distinct hashes seen (estimate shown in the log)
    bool m_le = true;
    uint32_t rd(size_t off) const;
};
