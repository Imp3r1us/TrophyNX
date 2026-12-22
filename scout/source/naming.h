#pragma once

// What a hook's achievements are called and worth, once the analysis and a list (reflist.h) are there:
//   - points from the trophy's type (PlayStation) or from how many players have it (Steam), the "grade" of a list's
//     entry: "bronze", "silver", "gold", "platinum" or a percentage ("12.3%");
//   - the player's own links, switch/TrophyScout/links/<TID>.txt: "<name in the game's code> = <id in the list>", for
//     names too different to match by themselves (ACH_KILL_BOSS_1 / "Giant Slayer"). "-" says: none of the list.
// Portable (no libnx, no network).
#include "hook.h"
#include "reflist.h"

#include <map>
#include <string>
#include <vector>

namespace naming {

// Steam's public percentages (GetGlobalAchievementPercentagesForApp, no key needed): id -> "12.3%".
std::string percentagesUrl(long long appid);
std::map<std::string, std::string> parsePercentages(const std::string& body);

// A list's text with the grades added to the entries that have none. by_id: grades by entry id; else by name
// (matchKey). Returns how many it added.
size_t addGrades(std::string& list_text, const std::map<std::string, std::string>& grades, bool by_id);
bool hasGrades(const reflist::List& list);

// Points in a TrophyNX list for what Scout added with the flat 10 of older versions: by the list entry's name.
// Returns how many changed (0: out is empty).
size_t regrade(const std::string& trophynx_list, const reflist::List& list, std::string& out);

using Links = std::map<std::string, std::string>;   // name in the code -> entry id (its name when it has none), or "-"
Links parseLinks(const std::string& text);
std::string linksText(const Links& links);
const std::string& entryId(const reflist::Entry& e);

// Names, descriptions and points on the hook's achievements: the player's links first (a name linked elsewhere is
// taken from the achievement that had guessed it), then the points of those already named.
void apply(std::vector<hook::Achievement>& achievements, const reflist::List& list, const Links& links);

// How likely an entry is the one for a name found in the code, 0-100: shared words with its id, name and description
// (kill ~ defeat, first ~ 1).
int likeness(const std::string& found, const reflist::Entry& e);
// The list's entries, the likeliest first (list order when equal).
std::vector<size_t> suggest(const std::string& found, const reflist::List& list);

// After a link changed: hook.txt with the new names, and the TrophyNX list of an installed hook (existing is "" when it
// isn't installed: out_list stays empty).
bool relink(const std::string& hook_txt, const std::string& existing, const std::string& title_id, const reflist::List& list,
            const Links& links, std::string& out_txt, std::string& out_list, std::string& why);

} // namespace naming
