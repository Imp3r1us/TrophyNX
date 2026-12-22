#pragma once
/// @file ports.h
/// Unofficial ports that report the original game's own achievements in files on the SD card (docs/ports.md):
///   - Xbox 360 (ReXGlue):  <port>[/<folder>]/achievements/names.toml + <XBOX TITLE ID>.toml
///   - PS Vita (vitaRT):    <port>/game/<ID>/sce_sys/trophy/<SET>/TROPHY.TRP + <port>/data/trophy/<SET>/unlocked.txt
///   - PS3 (ps3recomp):     TROPDIR/<SET>/TROPHY.TRP + trophies/<SET>.json
/// The app turns them into an ordinary list, <data folder>/ports/<FORWARDER TITLE ID>.json, at each start. The live module
/// reads that list like any other ("sd_save_dir"), so the popups come while the port runs. No list is shipped.
#include "gamefile.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct PortAchievement {
    std::string id, name, desc, rule;   ///< rule: JSON text
    std::string tier;                   ///< "" = from the points
    int points = 0;
    bool hidden = false;
};

struct PortList {
    std::string kind;                    ///< "Xbox 360", "PS Vita", "PS3"; empty: nothing found
    std::string reader, saveDir;         ///< saveDir: the folder of saveFiles
    std::vector<std::string> saveFiles;
    std::vector<PortAchievement> achs;
};

/// names.toml of a ReXGlue port. lang: "en", "fr"... (English when the game has no such text). false: not such a file.
bool parsePortNames(const std::string& toml, const std::string& lang, std::string& xboxTitleId, std::vector<PortAchievement>& out);
/// The trophy list (TROP*.SFM, XML) of a TROPHY.TRP file. `rule` is left empty, `id` is the trophy's number.
bool readTrophySet(const std::string& trpPath, const std::string& lang, std::vector<PortAchievement>& out);
/// Looks for achievements in a port's folder. false + why.
bool findPortAchievements(const std::string& dir, const std::string& lang, PortList& out, std::string& why);
/// The list as a game JSON (docs/custom-achievements.md).
std::string portListJson(const PortList& p, uint64_t titleId, const std::string& name);
/// The .nro a forwarder starts ("nextNroPath" in its romfs, as Sphaira writes it) -> path under sdRoot, "" if not usable.
std::string forwarderTarget(const std::string& text, const std::string& sdRoot);
/// The name inside a .nro file (its NACP), "" if none.
std::string nroName(const std::string& path);

/// Writes the lists of the installed forwarders (title ids 05...) and removes those of ports that are gone.
/// games: title id + name. open: reads a file of an installed game. log: one line per port, for the debug log.
void refreshPortLists(const std::string& sdRoot, const std::string& dataDir, const std::vector<std::pair<uint64_t, std::string>>& games,
                      const GameFileOpener& open, const std::string& lang, std::vector<std::string>& log);
