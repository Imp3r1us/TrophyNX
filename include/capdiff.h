#pragma once
/// @file capdiff.h
/// "What changed" between two save captures (captures.h), on the console: the app's own save readers turn each file
/// into a tree, the trees are flattened into rule paths (the path language of json_doc.h / byml.h) and compared.
/// Files no tree reader understands are compared as little-endian words, by offset.
///
/// Paths are written so they can go straight into a rule:
///   playerData/geo                      object keys
///   UnlockedAchievements[=ACH_BOSS]     a list of plain values is a set: one path per value ("is it in the list")
///   Stats[Key=Kills]/Value              a list of objects that all have a distinct Key / key / Id / id / name...
///   Slots[2]/Level                      any other list: by index
///   0x1A2C (u32)                        a binary file: the word at that offset
///
/// Changes are ranked by how much they look like progress: a value added to a list, false -> true, a small whole
/// number going up first; floats (timers, positions) last. A path that also changed in the previous pair of captures
/// is marked noisy (it changes every session: play time, a random seed...) and goes to the end of the list.
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

struct DiffChange {
    enum Kind { Added, Removed, Changed };
    Kind kind = Changed;
    std::string file;       ///< save file, relative to the save's root
    std::string path;       ///< rule path, or "0x1A2C" for a binary file
    std::string before, after;   ///< values as text (empty when absent)
    bool numeric = false;   ///< both sides are numbers (or a number appeared)
    double oldNum = 0, newNum = 0;
    bool binary = false;    ///< path is an offset in a file without a tree reader
    bool noisy = false;     ///< also changed in the previous pair of captures
    int score = 0;          ///< higher = more likely an achievement's condition
};

struct DiffFileNote {
    std::string file;
    std::string what;       ///< "added", "removed", "size 120 -> 128", "too big", "unreadable: ..."
};

struct DiffResult {
    std::vector<DiffChange> changes;   ///< best first, at most `maxChanges`
    int total = 0;                     ///< changes found before the cut
    std::vector<DiffFileNote> notes;   ///< files that could not be compared value by value
    std::map<std::string, std::string> formats;   ///< file -> reader used ("json", "nrbf", ..., "binary")
    std::string error;                 ///< the captures could not be read at all
};

/// One leaf of a flattened save.
struct DiffLeaf {
    enum Type { Null, Bool, Num, Str, Member };   ///< Member: a value of a list of strings (the path ends in [=value])
    Type type = Null;
    double num = 0;       ///< Bool: 0 / 1
    std::string str;
    std::string text() const;   ///< as shown: 12, true, "text", null, (in list)
};

/// One save file as a flat map rule path -> value. format: the tree reader that parsed it, or "" when none did
/// (false: not a tree, error says why when a reader recognised the file but failed). At most `maxLeaves` values.
bool flattenSave(const std::vector<uint8_t>& data, std::map<std::string, DiffLeaf>& out, std::string& format,
                 std::string& error, size_t maxLeaves = 300000);

/// Two sets of files (relative path -> bytes). noisy: paths ("file|path") to mark as noisy.
DiffResult diffSaveFiles(const std::map<std::string, std::vector<uint8_t>>& before,
                         const std::map<std::string, std::vector<uint8_t>>& after, size_t maxChanges = 400,
                         const std::set<std::string>* noisy = nullptr);

/// Capture `stampBefore` -> capture `stampAfter` of one game. stampEarlier (optional, the capture before stampBefore):
/// the changes of that earlier pair mark the noisy paths.
DiffResult diffCaptures(const std::string& dataDir, uint64_t titleId, const std::string& stampBefore,
                        const std::string& stampAfter, const std::string& stampEarlier = "", size_t maxChanges = 400);

/// A rule for a change, in the list format ({"type":"count",...}), or "" when none fits (a value went down, a string,
/// a binary word). `file` is added when the game has more than one save file.
std::string diffRuleJson(const DiffChange& c, bool withFile);
