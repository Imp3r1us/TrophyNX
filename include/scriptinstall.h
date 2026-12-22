#pragma once
/// @file scriptinstall.h
/// Makes a script hook (scripthook.h) from a recipe: the "script_hook" part of a game's built-in list,
///   "script_hook": { "file": "globals.lua", "edits": [{ "find": "...", "put": "..." }], "achievements": [...] }
/// The script itself is read from the player's installed game and changed on the console: none is ever shipped. Every
/// "find" must be in it exactly once, or nothing is written. "achievements" (rules on the game's save, as in the list
/// itself) are added to the game's list the way Scout's hooks do it, so they are shown, hidden and removed like them.
#include "scripthook.h"
#include <utility>

namespace scriptinstall {

struct Recipe {
    uint64_t tid = 0;
    std::string name, reader, file;
    std::vector<std::string> saveFiles;                        ///< of the built-in list
    std::vector<std::pair<std::string, std::string>> edits;    ///< find, put
    std::string achievements;                                  ///< the JSON array
    int count = 0;
};

/// The recipe of the last of `dirs` that has a list for this game. False: none, or an unusable one.
bool findRecipe(const std::vector<std::string>& dirs, uint64_t tid, Recipe& out);
/// False (and which edit) when one of the texts isn't there exactly once.
bool applyEdits(const std::string& script, const Recipe& r, std::string& out, std::string& why);

/// Reads a file of the installed game as this version has it (with its update), and that version.
using ReadFn = std::function<bool(uint64_t tid, const std::string& file, std::vector<uint8_t>& out, uint32_t& version, std::string& why)>;

enum class Problem { None, Unreadable, OtherScript, OtherMod };   ///< OtherScript: not the script the recipe knows. OtherMod: a mod has that file
struct Prepared {
    Recipe recipe;
    scripthook::Installed note;
    std::string script;   ///< the changed copy
};
Problem prepare(const std::string& sdRoot, const Recipe& r, const ReadFn& read, Prepared& out, std::string& why);
/// added / merged: achievements new in the game's list / already in the player's own one.
bool install(const std::string& sdRoot, const Prepared& p, int& added, int& merged, std::string& why);
/// Takes the copy out. The list's part goes with hook::uninstall, like any Scout hook's.
bool uninstall(const std::string& sdRoot, uint64_t tid, std::string& why);

}  // namespace scriptinstall
