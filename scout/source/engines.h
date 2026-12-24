#pragma once

// Engine-specific searches in a game's files, where most engines keep the game's own names:
// Unity il2cpp global-metadata.dat (C# names + string literals), Unity Mono Assembly-CSharp.dll, GameMaker
// data.win (STRG chunk), Godot .pck, and data files named after achievements / stats / saves.
#include "analyzer.h"
#include "gamefiles.h"

#include <functional>
#include <string>
#include <vector>

namespace engines {

inline constexpr u64 kScanBudget = 768ull * 1024 * 1024;   // bytes read from the game's files, at most

// dump_dir: if set, global-metadata.dat is also saved there, for PC tools (tests/check_mains.sh, Il2CppDumper).
void scanGameFiles(const GameFiles& gf,
                   Analysis& a,
                   const std::function<void(double progress_01, const std::string& what)>& progress = nullptr,
                   const std::string& dump_dir = "");

struct Il2cppEnum {
    std::string ns, name;
    std::vector<EnumMember> members;
};
// Every enum type of an il2cpp metadata file (versions 24-31): name and constant value of each member.
std::vector<Il2cppEnum> il2cppEnums(const std::vector<u8>& metadata, std::string& why);
// Keeps the enums named after achievements (sentinels left out) in a.achievement_enums; returns how many.
size_t addAchievementEnums(const std::vector<Il2cppEnum>& enums, const std::string& where, Analysis& a);

// Exposed for the tests.
std::vector<std::string> il2cppStrings(const std::vector<u8>& metadata, std::string& why);
// Numbered ids that only count as a series of 5+ (AC01..AC46, TR_1..): sorted.
std::vector<std::string> numberedSeries(const std::vector<std::string>& strs);
std::vector<std::string> gameMakerStrings(const GameFiles& gf, const RomfsFile& f, std::string& why);

// PlayStation trophy packs (PS3 / Vita / PS4 ports that kept theirs): TROPCONF.SFM / TROP.SFM XML and the
// TROPHY.TRP / trophyNN.trp container around it. Exposed for the tests.
bool trophyConfEntries(const std::string& xml, std::vector<TrophyPackEntry>& out, std::string& comm_id,
                       std::string& why);
struct TrophyPack {
    std::vector<TrophyPackEntry> entries;   // by id; name/desc empty when only the icons could be read
    std::string comm_id;                    // NPWRxxxxx_00, when the pack says
    std::string entry;                      // container entry the list came from ("TROP.SFM", "icons only"...)
    bool encrypted = false;                 // PS4 ESFM definitions: count from TROPnnn.PNG icons, no names
};
bool trophyPackFromTrp(const std::vector<u8>& bytes, TrophyPack& out, std::string& why);

} // namespace engines
