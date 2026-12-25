/// @file scoutlink.h
/// The Scout tab's way into Scout's engine (scout/): analyze a game,
/// install or remove its unlock hook, fetch its Steam names, and the tools for the running game. Plain types only: of
/// Scout's headers, only the two below (standard types) reach the app's own files. scoutlink_switch.cpp is the console's
/// side and scoutlink_host.cpp a stand-in for the PC build; scoutlink_tools.cpp (the tools) is the same on both.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "../scout/source/livecheck.h"
#include "../scout/source/toolview.h"

namespace scoutlink {

struct Check { std::string name; bool ok = true; std::string detail; };

/// What the last analysis found.
struct Report {
    bool done = false;         ///< it ran to its end (a game without a possible hook is done too)
    std::string error;         ///< !done: the step that failed, and why
    bool hook = false;         ///< an unlock hook that passed its checks: it can be installed
    bool recordOnly = false;   ///< only a recording hook: it unlocks nothing, it finds the events to hook (recording())
    std::string target;        ///< what the hook watches, or why there is none
    int achievements = 0, named = 0;
    bool script = false;       ///< a script hook (scriptinstall.h); !hook: the script isn't the one TrophyNX knows, or...
    bool otherMod = false;     ///< ...another mod already replaces it
    int scriptOff = 0;         ///< switches that turn achievements off, found in the game's readable scripts (scriptscan.h)
    bool scriptCode = false;   ///< achievement code found there
    std::vector<std::string> scripts;   ///< what was found there, in English
    std::vector<Check> checks;
    std::vector<std::string> first;   ///< names of the first achievements found
};

/// How a request to Steam ended. Every reason is also written to Scout's log.
enum class Net { Ok, Offline, Cancelled, NoList };   ///< NoList: that game has no achievements there
/// Called while a request runs (at least about once a second); false stops it.
using TickFn = std::function<bool()>;

/// Where a game's names can come from. PlayStation: TrueTrophies' pages.
enum class Store { Steam, PlayStation };

struct SteamApp {
    long long id = 0;
    std::string name;
    bool sure = false;   ///< the only one with the game's own title: no need to ask
    std::string page;    ///< PlayStation: its page on TrueTrophies ("": Steam's id)
};

/// step 1..steps, frac: of that step. Called often: the caller limits its redraws.
using ProgressFn = std::function<void(int step, int steps, const std::string& title, const std::string& detail, double frac)>;

/// Takes a minute or more, and blocks. The result stays in memory for install() until the next analysis or release().
void analyze(uint64_t tid, const std::string& name, const ProgressFn& progress, Report& out);
/// Installs the last analysis' hook (tid must be that game). added / merged: achievements new in the list / already there.
bool install(uint64_t tid, int& added, int& merged, std::string& why);
/// Removes the game's hook, whatever its version, and what it added to the game's list.
bool uninstall(uint64_t tid, std::string& why);
/// This game's own achievements can be switched back on in one of its scripts: no names or analysis needed.
bool hasScript(uint64_t tid);
/// The big buffers of the last analysis.
void release();

/// Scout's folders and log, before the tools below are used (analyze() does it too).
void start();

/// Steam's store search for the game's name (typed: the player's own words, searched as they are). exact: the index of the likely one, else -1.
/// tid: when the name isn't typed and no game has that very title, its English title is searched too.
Net steamSearch(uint64_t tid, const std::string& game, bool typed, std::vector<SteamApp>& out, int& exact, const TickFn& tick, std::string& why);
/// The same among PlayStation games. tid: its English title is tried too when the name isn't typed. The name isn't sent:
/// the site's list of games is searched on the console (kept on the SD card for 30 days).
Net psnSearch(uint64_t tid, const std::string& game, bool typed, std::vector<SteamApp>& out, int& exact, const TickFn& tick, std::string& why);
/// Downloads that game's achievement names (from Steam, or its PlayStation page) for the next analysis.
Net steamFetch(const SteamApp& app, uint64_t tid, const TickFn& tick, std::string& why);
/// The names kept for a game (lists/<TID>.txt): how many, and the game they are from.
struct Names { int count = 0; std::string game; Store store = Store::Steam; long long app = 0; bool wanted = false; };
///< app: the game's number on Steam. wanted: none kept that fit, but Scout knows which Steam game has them
Names names(uint64_t tid);

/// Steam's achievement page of a game, in one of Steam's languages ("brazilian"): names in the player's language (ach_names.h).
Net steamPage(long long app, const std::string& lang, std::string& page, const TickFn& tick, std::string& why);

// ---- the running game: TrophyNX opened from the album over it (scoutlink_tools.cpp)

/// PC build only: lets the made-up game run a little, before each check.
void hostPlay();

/// Reads the running game's hook (livecheck.h). Several seconds the first time for a Unity game.
livecheck::Report check();

/// An achievement a rule or an event can be for.
struct Choice { std::string id, name, desc; };
/// shown (the app's list of the game), then what Scout's list of names has more.
std::vector<Choice> choices(uint64_t tid, const std::vector<Choice>& shown);
/// For each of `shown`, its description in the list of names kept for the game ("" when it isn't in it).
std::vector<std::string> steamDetails(uint64_t tid, const std::vector<Choice>& shown);
/// Achievements known by number ("achievement_12") when the list of names is in the game's order. known: the ones the player
/// named, id -> name. next: the name each of `ids` has in that order (none when the known ones follow no order).
struct ByOrder { std::map<std::string, Choice> next; size_t agree = 0; };
ByOrder byOrder(uint64_t tid, const std::vector<std::string>& ids, const std::map<std::string, std::string>& known);

/// Recording: the next analysis makes a hook that counts which functions run instead of an unlock hook.
bool recording(uint64_t tid);
bool setRecording(uint64_t tid, bool on, std::string& why);
/// The game's installed hook is a recording one.
bool recorderInstalled(uint64_t tid);
/// Achievements that unlock when a function runs, chosen from a recording: the next analysis hooks them.
struct Event { std::string id, function; };
std::vector<Event> events(uint64_t tid);
bool addEvent(uint64_t tid, const std::string& id, const livecheck::Ran& ran, const std::string& build, std::string& why);
bool removeEvent(uint64_t tid, const std::string& id, std::string& why);

/// The memory search (scout/source/memscreen.h). memOpen: false and why without a running game.
struct MemHost {
    std::function<std::string(uint64_t tid)> gameName;
    std::function<std::vector<Choice>(uint64_t tid)> shown;
    std::function<bool(const std::string& what, const std::string& detail, double frac)> progress;   ///< false: stop
};
bool memOpen(const MemHost& host, std::string& why);
/// keys: plat::Button bits. False: the player left the first page.
bool memKeys(uint32_t keys);
void memSelect(int row);
scout::View memView();
bool memWroteRule();   ///< a rule was written: the game's list changed
void memClose();

}  // namespace scoutlink
