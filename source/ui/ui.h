/// @file ui.h
/// TrophyNX app UI: what every screen shares (state, theme, layout constants, drawing helpers).
/// The screens are in source/ui/*.cpp; main.cpp holds the main loop (input) and drawAll().
#pragma once
#include <algorithm>
#include "tnx_paths.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include "achievements.h"
#include "platform.h"
#include "render.h"
#include "theme.h"
#include "popup_config.h"
#include "popup_cache.h"

#include "version.h"
#include "scan.h"
#include "share.h"
#include "report.h"
#include "update.h"
#include "lists.h"
#include "captures.h"
#include "capdiff.h"
#include "prefs.h"
#include "i18n.h"
#include "share_server.h"
#include "rules.h"
#include "touch.h"
#include "scoutlink.h"
#include "hookstate.h"

// ---------------------------------------------------------------- theme
static const uint32_t C_BG = 0xFF12141A, C_PANEL = 0xFF1B1E26, C_PANEL_HI = 0xFF272B36, C_LINE = 0xFF2E3340;
static const uint32_t C_TEXT = 0xFFEDEFF4, C_SUB = 0xFF9BA1AF, C_DIM = 0xFF5B6170;
static const uint32_t C_GOLD = 0xFFF2C14E, C_GREEN = 0xFF4CD08A, C_RED = 0xFFE5676B, C_TRACK = 0xFF2C303B;
static const uint32_t C_SCOUT = 0xFF4FC3D9;   ///< everything that comes from Scout

static const uint32_t TIER_COLORS[4] = {0xFFCD8B4E, 0xFFC3CAD4, 0xFFF2C14E, 0xFF8FE3F5};

enum { SCR_LIBRARY = 0, SCR_GAME = 1 };
enum { SORT_FEATURED, SORT_RECENT, SORT_PROGRESS, SORT_PLAYTIME, SORT_NAME, SORT_SCOUT, SORT_COUNT };
enum { MENU_NONE, MENU_SORT, MENU_FILTER, MENU_HIDDEN };   ///< the small menus of the new look
enum { TOOL_SCOUT, TOOL_CAPTURES, TOOL_DEBUG, TOOL_RELOCK, TOOL_HIDDEN, TOOL_SEND, TOOL_REPORT, TOOL_NAMES, TOOL_LOGS };   ///< on a game's page
enum { FILT_ALL, FILT_UNLOCKED, FILT_LOCKED, FILT_HIDDEN, FILT_SCOUT, FILT_COUNT };   // FILT_SCOUT: only for games with achievements from Scout

/// New look: the sections of the left rail, from top to bottom.
enum Section { SEC_OVERVIEW, SEC_LIBRARY, SEC_RECENT, SEC_SCOUT, SEC_SETTINGS, SEC_COUNT };

/// A game's pictures of the new look, made once from its icon (or from its title when it has none).
struct IconEntry {
    uint64_t id = 0;
    uint32_t used = 0;       ///< last use, for the LRU order
    bool hasIcon = false;
    uint32_t tint = 0;       ///< colour of its gradients
    Image tile;              ///< card picture, ready to copy
    Image big;               ///< hero icon (empty when hasIcon is false)
};
static const int ICON_CACHE = 32;   ///< entries kept: about 6 MB

/// What a card shows, formatted once (viewChanged() drops it).
struct CardText {
    bool ready = false;
    std::string title, sub;
    uint32_t subCol = 0;
    double frac = 0;
    bool done = false, unscouted = false;
};

struct UI {
    Canvas cv;
    Font font;
    Library lib;
    std::vector<Image> icons;
    std::vector<bool> iconTried;
    bool classic = false;     ///< the original layout (game list + details side by side), saved in theme.txt
    int iconSize = 68;        ///< grid icons (new look) or list icons (classic look)
    int listScroll = 0;       ///< classic look: first visible game in the list
    int screen = SCR_LIBRARY; ///< classic look: SCR_GAME = focus on the achievement list
    int sel = 0;              ///< index in lib.games of the selected game
    int sortMode = SORT_FEATURED;
    std::vector<int> order;   ///< lib.games indices in grid order (Overview first)
    int gridPos = 0, gridScroll = 0;   ///< position in `order`, first visible row
    int achFilter = FILT_ALL;
    std::vector<int> achView; ///< achievement indices of the selected game shown with the current filter
    int achSel = 0, achScroll = 0;     ///< position in achView
    int relockAch = -1;       ///< achievement index for confirm == 1
    bool popup = false;
    bool debug = false;
    int confirm = 0;          ///< 0 none, 1 one achievement, 2 whole game, 3 everything
    bool canSend = false;     ///< the game page's save can't be read and sharing is on: "Send this save" (openGamePage)
    std::map<std::string, std::string> names;   ///< the names the player gave in this game (report.h)
    bool namesNew = false;   ///< they weren't shared yet: the page offers it
    bool canLogs = false;     ///< sharing is on: "Send logs"
    std::string logsSent;     ///< the start of the collector's id for the page's game, once sent (to quote it)
    bool canReport = false;   ///< the game page can ask "Does this work?" (report.h)
    int report = 0;           ///< 0 none, 1 the question, 2 which achievements are wrong (ui_report.cpp)
    int repSel = 0;           ///< the question: button with the focus
    ReportStates repStates;
    uint32_t repVersion = 0;  ///< installed version of the page's game
    std::vector<int> repList; ///< achievements shown, and the ones marked wrong
    std::vector<char> repMarks;
    int repCur = 0, repTop = 0;
    bool repSave = false, repCanSave = false;   ///< send the save with the answer
    bool shareAsk = false;    ///< after a compatibility scan: the games to share (share.h); nothing leaves without X
    ScanSummary shareSum;     ///< that scan; shareSum.list = the games with a save
    std::vector<char> shareSel;   ///< ticked, per shareSum.list entry
    int shareCur = 0, shareTop = 0;   ///< cursor and first row shown
    int confirmSel = 0;       ///< button of the confirmation with the focus: 0 cancel, 1 do it
    bool quit = false;        ///< leave the main loop
    std::string toast;        ///< short message shown at the bottom after an action
    std::string toastShown;   ///< the one toastUntil is for
    uint64_t toastUntil = 0;  ///< plat::ticksMs() when it goes away by itself
    // new look
    int section = SEC_LIBRARY;
    bool railFocus = false;   ///< the focus is on the rail, not in the section
    int librarySort = SORT_FEATURED;   ///< the Library's own order (Recent and Scout have theirs): sortMode is the one in use
    int menu = MENU_NONE, menuCur = 0; ///< the small menu open, its row with the focus
    int ovSel = 0;            ///< Overview: focused item of overviewItems()
    bool toolFocus = false;   ///< a game's page: the focus is on its tools
    int toolSel = 0;
    bool achInfo = false;     ///< a game's page: the details of the selected achievement
    int infoSel = 0;          ///< their button with the focus
    uint64_t steamTid = 0;    ///< game steamDesc is for
    std::vector<std::string> steamDesc;   ///< by achievement: how to unlock it, from the names kept for it ("" = not in them)
    bool steamPsn = false;    ///< those names are PlayStation's
    int setSel = 0, setScroll = 0;     ///< Settings: selected row, pixels scrolled
    uint32_t viewGen = 1;     ///< raised by viewChanged(): what is drawn from the library must be made again
    std::vector<CardText> cards;       ///< by index in lib.games
    std::vector<IconEntry> iconCache;
    uint32_t iconUse = 0;
    int iconBudget = 1;       ///< icons that may still be read on this frame
    bool iconsPending = false;         ///< a placeholder was drawn: draw again to read the next icon
    Image railBuf, heroBuf[2];         ///< drawn only when what they show changes
    std::string railKey, heroKey;
    int heroCur = 0;
    uint64_t heroStart = 0, scrollStart = 0;   ///< animations: start time
    float scrollFrom = 0;     ///< grid row the scroll animation starts from
    int debugScroll = 0;
    int lastProgress = -1;
    const char* loadingKey = "loading.reading";   // i18n key of the text under the logo while loading
    int upd = 0;              ///< update panel: 0 none, 1 check result, 2 install result
    UpdateInfo updInfo;
    std::string listsMsg;   ///< result of the achievement lists update (lists.h)
    bool listsRebuild = false;   ///< new lists were downloaded: read the library again once the update panel is closed
    bool updOk = false;
    std::string updResult;
    int cap = 0;              ///< save captures panel: 0 none, 1 panel, 2 sharing over Wi-Fi, 3 what changed
    int capDelete = 0;        ///< - pressed once: press again to delete
    CaptureSettings capSet;
    std::vector<CaptureInfo> capList;
    DiffResult capDiff;       ///< what changed between capList[capPair - 1] and capList[capPair]
    int capPair = 0;
    int capDiffSel = 0, capDiffTop = 0;   ///< selected change, first one shown
    ShareServer server;
    std::string shareIp, shareErr;
    int scout = 0;            ///< Scout panel of the selected game: 0 none, 1 panel, 2 Steam's results, 3 tools, 4 live check,
                              ///< 5 memory search, 6 which achievement, 7 chosen events, 8 last analysis, 9 link to an achievement (ui_scouttools.cpp)
    scoutlink::Report scoutRep;    ///< last analysis, of game scoutTid
    uint64_t scoutTid = 0;
    std::string scoutMsg;     ///< result of the last action, shown in the panel
    bool scoutMsgBad = false;
    bool scoutChanged = false;     ///< a hook was installed or removed: read the lists again when the panel closes
    std::string scoutRaw;     ///< the last failure in Scout's own words, for its details page only
    scoutlink::Names scoutNames;   ///< the names kept for the game, from Steam or PlayStation
    bool scoutPending = false;     ///< the last analysis made a hook that isn't installed yet
    bool scoutScript = false; // the game has a script hook: no Steam names, no search in its code
    bool scoutAuto = false;   // the Steam list was opened by the analysis, which goes on afterwards
    std::string scoutTyped;   // the last name typed in the search
    scoutlink::Store scoutStore = scoutlink::Store::Steam;   // where the names are searched
    std::vector<scoutlink::SteamApp> scoutApps;
    int scoutSel = 0, scoutTop = 0;
    int scoutRows = 10, scoutCount = 0;   ///< rows shown and in all, of the list drawn last
    bool scoutSelect = true;       ///< the list drawn last has a selected row (else it is text to scroll)
    bool scoutRecorder = false;    ///< the installed hook is a recording one
    bool scoutRecordAsk = false;   ///< asked once: recording takes the place of a hook that works
    bool scoutRecording = false;   ///< the next analysis makes a recording hook
    livecheck::Report scoutCheck;
    bool scoutDirect = false;      ///< page 4 was opened with -: B closes it
    bool scoutDetails = false;     ///< page 4: Scout's own words instead of what was recorded
    bool linkFromCheck = false;    ///< page 9 was opened from page 4
    bool scoutCheckScript = false;   // that game has a script hook instead
    int scoutPick = 0;             ///< function of scoutCheck.ran an achievement is being chosen for
    std::vector<scoutlink::Choice> scoutChoices;
    int linkLikely = -1;              ///< the one of scoutChoices that the list's order suggests
    std::map<std::string, scoutlink::Choice> orderNames;   ///< CONFIRM_ORDER: names for the achievements still without one
    uint64_t orderAsked = 0;          ///< asked once per game
    std::string linkFrom, linkName;   ///< the Scout achievement being linked to one of scoutChoices
    std::vector<scoutlink::Event> scoutEvents;
    scout::View scoutView;         ///< the memory search's page
    bool pset = false;        ///< popup settings panel (right stick)
    int psSel = 0, psKind = 0;   ///< selected row, preview kind (unlock / progress / live check / already unlocked)
    PopupSettings ps;
    bool psChanged = false;
    Prefs prefs;              ///< prefs.json, edited in the same panel
    std::vector<i18n::LangInfo> langs;   ///< languages with a file (Settings: Language row)
    std::string langBefore;   ///< prefs.language when Settings was opened (restored by Cancel)
    bool prefsChanged = false;
    std::string psWarn, psKey;   ///< psKey: what the cached preview images show
    Image psBig, psMini;
    int psMiniX = 0, psMiniY = 0;
    std::vector<touch::Hit> hits;   ///< what a finger can tap on the frame on screen (rebuilt by drawAll)
    touch::Gesture gesture;
};

/// Layout constants that the main loop needs too (scrolling, paging)
static const int COLS = 5, GRID_PAGE_ROWS = 3;   ///< library grid; ZL / ZR move by GRID_PAGE_ROWS rows
static const int ACH_X = 48, ACH_W = 840, ACH_Y = 168, ACH_H = 58, ACH_ROWS = 8;
static const int LIST_X = 24, LIST_Y = 100, LIST_W = 420, ROW_H = 78, LIST_ROWS = 7;
static const int DET_X = 464, DET_W = 792, CL_ACH_Y = 236, CL_ACH_H = 84, CL_ACH_ROWS = 5;
static const int DBG_LINES = 22;

enum { PS_CARD, PS_SHOW, PS_DURATION, PS_LIVE, PS_PROGRESS, PS_POSITION, PS_CTHEME, PS_ACCENT, PS_OPACITY, PS_BORDER,
       PS_ICON, PS_LABEL, PS_THEME, PS_ICONSIDE, PS_SIZE, PS_SOUND, PS_VOLUME, PS_HIDEGEN, PS_HIDESCOUT, PS_GAMEOFF, PS_LANGUAGE };

struct TierCount { int got[4] = {0, 0, 0, 0}, all[4] = {0, 0, 0, 0}; };

/// Shared helpers (ui_common.cpp)
int tierOf(const Achievement& a);
uint32_t tierColor(const Achievement& a);
uint32_t mixColor(uint32_t a, uint32_t b, float t);
std::string fmtInt(long long v);
std::string fmtNum(double v);
std::string fmtDate(uint64_t t);
void drawTrophy(Canvas& c, float cx, float cy, float s, uint32_t col);
void drawLock(Canvas& c, float cx, float cy, float s, uint32_t col);
void drawCheck(Canvas& c, float cx, float cy, float s, uint32_t col);
void progressBar(Canvas& c, int x, int y, int w, int h, double frac, uint32_t col);
void buttonHint(UI& ui, int& x, int y, const char* btn, const char* label);
/// Touch: a region of the frame being drawn (touch.h). Dialogs call modalHits first: what is under them can't be tapped.
void addHit(UI& ui, int x, int y, int w, int h, int kind, int value, int step = 0);
void modalHits(UI& ui);
/// The plat::Button mask of a hint's button text ("A", "ZR", "-", "L/R" = R...), 0 when unknown.
uint32_t hintButton(const char* btn);
std::string fmtHours(uint64_t ns);
const Image* gameIcon(UI& ui, int gi);
void drawIconTile(UI& ui, int gi, int x, int y, int size, const Image* img);
void addTiers(TierCount& t, const Game& g);
bool isComplete(const Game& g);
void buildOrder(UI& ui);
void buildAchView(UI& ui);
void setLook(UI& ui, bool classic);
void loadLook(UI& ui);
bool saveLook(UI& ui);
void themeChip(UI& ui, int x, int y);
/// What the screens draw from the library changed (scan, sort, language, hook...): the cached pictures are made again.
void viewChanged(UI& ui);
/// "49 %": rounded, and never 100 % while something is left.
int percent(int done, int total);
std::string fmtPercent(int pct);
std::string fmtAgo(uint64_t t);         ///< "today", "3 days ago", then fmtDateShort
std::string fmtDateShort(uint64_t t);   ///< "17 Nov", with the year when it is not this one
const char* filterKey(int filter);
bool savedClassic();      ///< the look saved in theme.txt
std::string overviewStatus(const Library& lib, uint32_t& scol);
std::string gameStatus(const Game& g, uint32_t& scol);
const char* supportLabel(SupportLevel lv, bool shortForm, uint32_t& col);
std::string supportDetails(const Game& g, SupportLevel lv);
std::string unlockLabel(const Game& g, bool shortForm, uint32_t& col);
int drawSupportPill(UI& ui, int right, int cy, SupportLevel lv, uint32_t bg);

/// The loading screen and a rebuild of the library with the lists now on the SD card (main.cpp)
void drawLoading(UI& ui, int done, int total);
void applyNewLists(UI& ui);

/// What a button or a Settings row starts (ui_actions.cpp), the same in both looks
void loadProgress(int done, int total, void* ui);   ///< plat::ProgressFn that draws the loading screen
void clampScroll(UI& ui);                           ///< keeps the cursors and scroll positions valid (main.cpp)
void actRescan(UI& ui);
void actCompatScan(UI& ui);
void actCheckUpdate(UI& ui);
void actToggleLook(UI& ui);
void actConfirm(UI& ui, int what);                  ///< opens the confirmation (UI::confirm), focus on the safe button
void confirmInput(UI& ui, uint32_t down);
enum { INFO_CLOSE, INFO_RELOCK, INFO_HIDE, INFO_MARK, INFO_LINK, INFO_UNLINK };   ///< buttons of an achievement's details
std::vector<int> infoButtons(const UI& ui);
void openLink(UI& ui, const std::string& achId, const std::string& name);   ///< page 9 of the Scout panel: which achievement is it?
scoutlink::ByOrder linkOrder(UI& ui, const std::vector<std::string>& ids);   ///< for the selected game, from the player's links
void actOrder(UI& ui);   ///< gives ui.orderNames
void actLink(UI& ui, const scoutlink::Choice& target);   ///< ui.linkFrom is this one
void actUnlink(UI& ui, int ach);
void actHide(UI& ui, const std::string& achId, bool hide);   ///< one of the selected game's Scout achievements

enum { CONFIRM_ACH = 1, CONFIRM_GAME, CONFIRM_ALL, CONFIRM_QUIT, CONFIRM_HOOK, CONFIRM_NAMES, CONFIRM_ORDER, CONFIRM_LOGS };

/// New look, shared parts (ui_widgets.cpp). Text is placed by its baseline, so it lands the same with any font.
int text(UI& ui, int x, int base, int px, const std::string& s, uint32_t col, int weight = REGULAR, int maxW = -1);
int textRight(UI& ui, int right, int base, int px, const std::string& s, uint32_t col, int weight = REGULAR);
void textCenter(UI& ui, int cx, int base, int px, const std::string& s, uint32_t col, int weight = REGULAR);
void bar(Canvas& c, int x, int y, int w, int h, double frac, uint32_t col);   ///< progress bar on theme::TRACK
struct Action { const char* btn; std::string label; };
void actionFooter(UI& ui, const std::vector<Action>& actions);   ///< 6 at most, always what the buttons do now
int buttonGlyph(UI& ui, int x, int cy, const char* btn);         ///< the button's round or pill, returns its width
void screenTitle(UI& ui, const std::string& title, const std::string& sub);
void modalFrame(UI& ui, int w, int h, uint32_t accent, int& x, int& y);   ///< centred
void dialogFrame(UI& ui, int x, int y, int w, int h, uint32_t accent);    ///< veil, box, accent line; blocks the taps under it
int modalActions(UI& ui, int x, int cy, const std::vector<Action>& actions);   ///< a dialog's own footer; returns where it ends
/// Buttons side by side, the first the safe one; the others take `danger` when focused.
void choiceButtons(UI& ui, int x, int y, const std::vector<std::string>& labels, int sel, uint32_t safe, uint32_t danger, int good = 0);   ///< good: how many buttons after the first take nothing away
/// 0..1 since `start` (theme::ANIM_MS long, eased); 1 when over or when there is no clock.
float animPos(uint64_t start);
void drawToast(UI& ui);
void drawSkeleton(UI& ui, const std::string& what, double frac);   ///< the loading screen (ui_library.cpp)

/// Icons of the new look (ui_icons.cpp)
static const int TILE_W = 150, TILE_H = 88, HERO_ICON = 184;
const IconEntry* cardIcon(UI& ui, int gi);          ///< nullptr: not read yet (ui.iconsPending is set)
uint32_t titleTint(uint64_t id);                    ///< a colour that is always the same for a title id
void drawTile(UI& ui, Canvas& c, int gi, int x, int y, int w, int h, const Image* icon, uint32_t tint, int letterPx);

/// Rail, sections and the button map of the new look (ui_rail.cpp, ui_menu.cpp, ui_nav.cpp)
static const int RAIL_W = 264, CONTENT_X = 304, CONTENT_W = 936, FOOTER_Y = 648;
void drawRail(UI& ui);
void setSection(UI& ui, int section);
void applySort(UI& ui, int mode);
void sectionInput(UI& ui, uint32_t down);
void openMenu(UI& ui, int menu);
void menuInput(UI& ui, uint32_t down);
void drawMenu(UI& ui);
std::vector<int> menuItems(const UI& ui);          ///< sort modes or filters, in the order shown
void gameInput(UI& ui, uint32_t down);
void drawGameFooter(UI& ui);
void achInfoInput(UI& ui, uint32_t down);
struct OverviewItems { std::vector<int> recent, almost; int count() const { return (int)(recent.size() + almost.size()) + 1; } };   ///< then the whole-library set
OverviewItems overviewItems(const UI& ui);
void drawCard(UI& ui, int gi, int x, int y, bool sel);   ///< a game card, CARD_W x CARD_H
static const int CARD_W = 174, CARD_H = 186, CARD_PITCH = 190;
void drawOverview(UI& ui);
void drawSettings(UI& ui);
int settingsCount(UI& ui);
void settingsActivate(UI& ui);
void drawSectionFooter(UI& ui);
void openGamePage(UI& ui);
std::vector<int> gameTools(const UI& ui);
void drawAchInfo(UI& ui);
void loadSteamDetails(UI& ui);      ///< ui.steamDesc for the selected game

/// Screens (one file each in source/ui/) and what the main loop calls in them
void drawLibrary(UI& ui);

void drawGamePage(UI& ui);

void classicHeader(UI& ui);
void classicGameList(UI& ui);
void classicDetails(UI& ui);
void classicFooter(UI& ui);

void drawPopup(UI& ui);
void drawDebug(UI& ui);
void drawConfirm(UI& ui);

static const int SHARE_ROWS = 11;   ///< games shown at once in the share list
/// Over SHARE_BATCH_BYTES: can't go in one upload, so it can't be ticked.
bool shareTooBig(const ScanGame& g);
/// Opens the share list for a finished scan: every game ticked except the too big ones.
void openShareList(UI& ui, const ScanSummary& sum);
/// The same list with this page's game alone: its save is one its achievement list can't read.
void openShareGame(UI& ui);
/// The game with all its save files, ready to share. False: the save can't be opened (plat::lastError()).
bool saveToShare(const Game& g, ScanGame& out);
/// "Does this work?" (ui_report.cpp)
static const int REPORT_ROWS = 10;
void loadReportTool(UI& ui);              ///< ui.canReport for the page's game
std::string reportAnswer(const UI& ui);   ///< what the player already said, "" = nothing yet
void openReport(UI& ui);
void loadNamesToShare(UI& ui);           ///< ui.namesNew for the selected game
void shareLogs(UI& ui);                  ///< sends the selected game's logs (after CONFIRM_LOGS)
void shareNames(UI& ui);                 ///< sends them (after CONFIRM_NAMES)
void reportInput(UI& ui, uint32_t down);
void drawReport(UI& ui);
/// The share list: games with a save, ticked to share; what is sent and what for. Only X sends.
void drawShareAsk(UI& ui);

std::string fmtSize(uint64_t b);
void drawUpdate(UI& ui);

void openCaptures(UI& ui);
void startSharing(UI& ui);
void drawCaptures(UI& ui);
static const int CAPDIFF_ROWS = 11;   ///< changes shown at once
/// Compares capList[pair - 1] -> capList[pair] (the one before marks what changes every session) and opens the view.
void openCapDiff(UI& ui, int pair);

/// Scout (ui_scout.cpp): the panel of the selected game, and what the other screens show about hooks
static const int SCOUT_ROWS = 5;   ///< search results shown at once
void openScout(UI& ui);
void scoutInput(UI& ui, uint32_t down);
void drawScout(UI& ui);
void scoutAnalyze(UI& ui);
void scoutStart(UI& ui);   ///< takes the names from Steam first, when there are none
void scoutUninstall(UI& ui);
bool scoutCanRemove(const Game& g);   ///< a hook, or achievements one left in the list
void scoutInstall(UI& ui);   ///< installs the hook the last analysis made
void scoutRecordOff(UI& ui);   ///< recording off: the normal hook is made again, and installed if the recorder was
void drawScoutProgress(UI& ui, const std::string& what, const std::string& detail, double frac);   ///< a loading screen
/// Its tools for the running game (ui_scouttools.cpp), pages 3 and up of UI::scout
void closeScout(UI& ui, bool seeAchievements);
void openScoutTools(UI& ui);
void openRunningGame(UI& ui);   ///< - on any page: what the running game's hook recorded, without its Scout panel first
void scoutToolInput(UI& ui, uint32_t down);
void drawScoutTool(UI& ui);
std::string hookLabel(HookState s, uint32_t& col);
std::string scoutSummary(const Game& g, uint32_t& col);   ///< "Hook installed · 24 achievements"
/// Small pill at (x, y): "SCOUT" for an achievement Scout made, "+ SCOUT" for a list's own with a hook rule beside.
/// Returns its width, 0 for the others. measureOnly: nothing drawn.
int scoutPill(UI& ui, const Achievement& a, int x, int y, uint32_t bg, bool measureOnly = false);

std::string popupJsonPath();
std::vector<int> psRows(const PopupSettings& s);
void changeLanguage(UI& ui, int dir);
void psChange(PopupSettings& s, int row, int dir);
void openPopupSettings(UI& ui);
void drawPopupSettings(UI& ui);
