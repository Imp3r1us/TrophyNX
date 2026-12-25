#pragma once

// A game's PlayStation trophy list from TrueTrophies (TrueAchievements' PlayStation site), fetched by the console
// when the hook step hooks a PS3 / Vita / PS4 / PS5 port's trophy code (a Sony hook) and no list names it.
// TrueTrophies' search is closed to programs (robots.txt); its sitemap of game pages is the published way in, and
// the game pages themselves are allowed. The page lists the trophies in the game's PSN order (the Platinum first,
// number 0), so the list's ids are TROPHY_000.. and the Sony hook's numbers name them directly.
//
// Portable (no network): sitemap, candidates, page parsing and the list's text, so the tests run it on a PC. The
// downloads are in truetrophies_switch.cpp.
#include "reflist.h"

#include <string>
#include <vector>

namespace truetrophies {

extern const char* const kSitemapUrl;   // the sitemap of every game's trophy page
std::string pageUrl(const std::string& path);   // "/game/Undertale/trophies" -> https://www.truetrophies.com/...

// "/game/<slug>/trophies" paths in the sitemap, in its order.
std::vector<std::string> pathsFromSitemap(const std::string& xml);

struct Page {
    std::string path;       // "/game/Persona-4-Golden-Vita/trophies"
    std::string platform;   // "Vita", "PS3", "PS4", "PS5" or "" (not said)
    std::string region;     // "European", "Japanese"... or "" (the main one)
    std::string name;       // "Persona 4 Golden": the slug's words without those two
    int rank = 0;           // lower = tried first
};

// Letters and digits only, lower case, accents dropped as the site's addresses do ("Ragnarök" -> "ragnarok"):
// "Ni no Kuni: Wrath of the White Witch™" -> "ninokuniwrathofthewhitewitch".
std::string key(const std::string& s);

// The pages for a Switch title: slugs whose name, without its platform and region words, is the title (or the
// title + Remastered / HD...). The main region first, then European, Asian, the rest; a Switch remaster's
// "Remastered" pages after the exact ones.
std::vector<Page> candidates(const std::vector<std::string>& paths, const std::string& switch_title);

// The pages to show for a name (a Switch title, or what the player typed), best first: the exact title, the title +
// Remastered..., names with all its words, then names with most of them (a typo, a subtitle that differs).
std::vector<Page> search(const std::vector<std::string>& paths, const std::string& term, size_t limit = 30);
// The page to take without asking, -1 when the player should choose: the exact title, without a PS3 or Vita version
// whose list can be another one.
int sure(const std::vector<Page>& pages);
// "Persona 4 Golden (Vita, Japanese)".
std::string label(const Page& page);

// A trophy page: one entry per trophy in page order, id TROPHY_<nnn> from its position (--t), hidden when secret.
std::vector<reflist::Entry> parseTrophies(const std::string& html);

// A hook that names trophies by the game's own keys (a GameMaker script's "ruins", "mouse"...): the keys in the
// game's order, and each one's PSN number when the game says it (else -1).
struct Keys {
    std::vector<std::string> order;
    std::vector<int> numbers;
    std::string from;   // where the order came from ("gml_Script_trophy_init")
};

// Gives the page's entries the game's keys: by number when every key has one, else by position (the Platinum
// first, unkeyed, when the page has one trophy more). False when the page doesn't fit the keys.
bool rekey(std::vector<reflist::Entry>& entries, const Keys& keys);

// The reference list file (the same header lines as Steam's). keys: set when rekey named the ids.
std::string listText(const std::string& path, const std::string& retrieved, const std::string& tid,
                     const std::vector<reflist::Entry>& entries, const Keys* keys = nullptr);

// Whether a page's list fits a hook of `slots` trophy numbers (0 = unknown: any): the same count, or one less
// (no Platinum on the page).
bool fits(size_t entries, size_t slots);

// Steam gives no description of a hidden achievement; the PlayStation list usually has the same one, with its text.
// A Steam list's file with those blanks filled from a trophy page (same name, letters and digits compared). It must be
// the same game: at least 3 names and half of the shorter list in common, else filled = 0 and the text is returned as it is.
// slug: noted in the file.
std::string withDescriptions(const std::string& list_text, const std::vector<reflist::Entry>& trophies, const std::string& slug, size_t& filled);
// A Steam list with blanks that nothing was looked up for yet.
bool wantsDescriptions(const std::string& list_text);
extern const char* const kNoDescriptions;   // the line added when no page had any, so it isn't asked at each analysis

// The console (truetrophies_switch.cpp): finds the title's page (the sitemap kept on the SD card for 30 days),
// reads at most a few candidates and writes lists/<tid>.txt from the first that fits (an older list kept as
// .txt.bak). summary: one line for the log and the hook's checks.
// keys: for a hook by key, the page must fit them (rekey) and the list gets the game's keys as ids.
bool fetchList(const std::string& switch_title, const std::string& tid, size_t slots, const Keys* keys,
               std::string& out_path, std::string& summary, std::string& why);

// The same in two steps, for the player's own search: the pages found (none: true and empty), then the chosen one's
// list, whatever its size. empty_page: the page was read, but it has no trophies.
// Fills the blanks of lists/<tid>.txt, when it wants any. titles: the game's names to look for. False: nothing was filled (why).
bool fillDescriptions(const std::string& tid, const std::vector<std::string>& titles, size_t& filled, std::string& why);
bool searchGames(const std::string& term, std::vector<Page>& out, std::string& why);
bool fetchPage(const std::string& path, const std::string& tid, std::string& out_path, std::string& summary,
               bool& empty_page, std::string& why);

} // namespace truetrophies
