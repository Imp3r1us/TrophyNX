// PC test harness: fake games and stats, scripted input, frames written as PNG.
#ifndef __SWITCH__
#include <random>
#include "gamefile.h"
#include "tnx_paths.h"
#include "platform.h"
#include "i18n.h"
#include "history.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>
#include <sstream>
#include <unistd.h>
#include "stb_image_write.h"

static std::vector<uint32_t> g_px(1280 * 720);
static std::vector<std::string> g_script;
static size_t g_step = 0;
static bool g_touching = false;   // script "TAP x y": touching for one step, lifted on the next
static int g_touchX = 0, g_touchY = 0;
static uint32_t g_down = 0;
static int g_frame = 0;
static std::vector<uint8_t> g_font;
static uint64_t g_mounted = 0;
static std::string g_root;

bool plat::init(std::string& err) {
    const char* r = getenv("ACH_HOST_ROOT");
    g_root = r ? r : "host";
    const char* s = getenv("ACH_SCRIPT");
    if (s) {
        std::stringstream ss(s);
        std::string t;
        while (std::getline(ss, t, ',')) g_script.push_back(t);
    }
    const char* fp = getenv("ACH_FONT");   // any .ttf (e.g. on Windows: C:/Windows/Fonts/segoeui.ttf)
    if (!readFile(fp ? fp : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", g_font)) { err = "no host font"; return false; }
    return true;
}
void plat::exit() {}
std::string plat::userName() { return "Player"; }
std::string plat::userKey() { return "host-user"; }

void plat::listGames(std::vector<GameInfo>& out, ProgressFn progress, void* ctx) {
    struct { uint64_t id; const char* name; } fake[] = {
        {0x01007EF00011E000ULL, "The Legend of Zelda: Breath of the Wild"},
        {0x0100F2C0115B6000ULL, "The Legend of Zelda: Tears of the Kingdom"},
        {0x0100000000010000ULL, "Super Mario Odyssey"},
        {0x01006A800016E000ULL, "Super Smash Bros. Ultimate"},
        {0x0100152000022000ULL, "Mario Kart 8 Deluxe"},
        {0x01006F8002326000ULL, "Animal Crossing: New Horizons"},
        {0x0100633007D48000ULL, "Hollow Knight"},
        {0x0100307018934000ULL, "SIGNALIS"},
        {0x01004CA01B77E000ULL, "Heavenly Bodies"},          // support: tested
        {0x0100C22018D20000ULL, "We Love Katamari REROLL+"}, // support: in progress
        {0x010062B01525C000ULL, "Persona 4 Golden"},         // romfs/support.json: requested
        {0x0100CD801CE5E000ULL, "Balatro"},                  // a script hook
    };
    int n = sizeof(fake) / sizeof(fake[0]);
    for (int i = 0; i < n; i++) {
        if (progress) progress(i, n, ctx);
        GameInfo g;
        g.id = fake[i].id;
        g.name = fake[i].name;
        char p[256];
        snprintf(p, sizeof(p), "%s/icons/%016llX.jpg", g_root.c_str(), (unsigned long long)g.id);
        readFile(p, g.iconJpeg);
        out.push_back(g);
    }
    // ACH_GAMES=120: made-up games up to that many (scrolling, icon cache); 0: an empty library
    const char* want = getenv("ACH_GAMES");
    if (!want) return;
    if (atoi(want) < (int)out.size()) out.resize(std::max(0, atoi(want)));
    static const char* const NAMES[] = {"Test Quest", "\xE3\x82\xBC\xE3\x83\xAB\xE3\x83\x80", "A Very Long Game Title That Never Seems To End: The Definitive Complete Edition",
                                        "Zero", "\xC3\x89toile & C\xC5\x93ur", "Island Racer"};
    for (int i = (int)out.size(); i < atoi(want); i++) {
        GameInfo g;
        g.id = 0x0100AAAA00000000ULL + (uint64_t)i * 0x2000;
        g.name = std::string(NAMES[i % 6]) + " " + std::to_string(i);
        out.push_back(g);
    }
}

PlayStats plat::playStats(uint64_t id) {
    PlayStats p;
    p.valid = true;
    uint64_t h = 3600ULL * 1000000000ULL;
    switch (id) {
        case 0x01007EF00011E000ULL: p.playtimeNs = 142 * h; p.launches = 210; p.lastPlayed = 1763300000; break;
        case 0x0100F2C0115B6000ULL: p.playtimeNs = 61 * h; p.launches = 80; p.lastPlayed = 1763200000; break;
        case 0x0100000000010000ULL: p.playtimeNs = 12 * h; p.launches = 25; p.lastPlayed = 1760000000; break;
        case 0x01006A800016E000ULL: p.playtimeNs = 3 * h / 2; p.launches = 6; p.lastPlayed = 1750000000; break;
        case 0x0100152000022000ULL: p.playtimeNs = 25 * h; p.launches = 40; p.lastPlayed = 1755000000; break;
        case 0x0100633007D48000ULL: p.playtimeNs = 30 * h; p.launches = 50; p.lastPlayed = 1763400000; break;
        case 0x0100307018934000ULL: p.playtimeNs = 14 * h; p.launches = 20; p.lastPlayed = 1763500000; break;
        default: p.playtimeNs = 0; p.launches = 0; break;
    }
    return p;
}

// Fake play history: BotW played 40 days (a 9-day streak, then a 200-day break), Hollow Knight 8 days in a row.
void plat::playHistory(PlayHistory& out) {
    out = PlayHistory();
    out.valid = true;
    out.source = "host mock";
    int32_t base = dayNumber(2025, 1, 1);
    auto& botw = out.days[0x01007EF00011E000ULL];
    for (int i = 0; i < 9; i++) botw.insert(base + i);
    for (int i = 0; i < 31; i++) botw.insert(base + 9 + 200 + i * 2);
    auto& hk = out.days[0x0100633007D48000ULL];
    for (int i = 0; i < 8; i++) hk.insert(base + 400 + i);
    out.notes.push_back("host mock history");
}
void plat::albumCounts(AlbumCounts& out) {
    out = AlbumCounts();
    out.valid = true;
    out.screenshots[0x01007EF00011E000ULL] = 57;
    out.videos[0x01007EF00011E000ULL] = 2;
    out.screenshots[0x0100633007D48000ULL] = 4;
    out.notes.push_back("host mock album");
}

bool plat::gameIcon(uint64_t id, std::vector<uint8_t>& jpeg) {
    char p[256];
    snprintf(p, sizeof(p), "%s/icons/%016llX.jpg", g_root.c_str(), (unsigned long long)id);
    return readFile(p, jpeg);
}
// PC: the files' sizes and times
bool plat::gameRunning() { return getenv("ACH_RUNNING_GAME") != nullptr; }
std::string plat::gameDisplayVersion(uint64_t) { return "1.0.0"; }
uint64_t plat::random64() { static std::random_device r; return (uint64_t)r() << 32 | r(); }
void plat::saveMarks(const std::set<uint64_t>& wanted, std::map<uint64_t, std::string>& out) {
    out.clear();
    for (const std::string& t : listDir(g_root + "/saves")) {
        std::vector<std::pair<std::string, uint64_t>> files;
        const std::string dir = g_root + "/saves/" + t + "/";
        listFilesRecursive(dir, "", files);
        std::string m;
        for (const auto& f : files) {
            struct stat st;
            if (stat((dir + f.first).c_str(), &st) == 0) m += std::to_string(f.second) + "." + std::to_string((long long)st.st_mtime) + ",";
        }
        const uint64_t id = strtoull(t.c_str(), nullptr, 16);
        if (!m.empty() && wanted.count(id)) out[id] = m;
    }
}

bool plat::openSave(uint64_t id) {
    char p[256];
    snprintf(p, sizeof(p), "%s/saves/%016llX", g_root.c_str(), (unsigned long long)id);
    if (access(p, F_OK) != 0) return false;
    g_mounted = id;
    return true;
}
bool plat::readSaveFile(const std::string& rel, std::vector<uint8_t>& out) {
    char p[256];
    snprintf(p, sizeof(p), "%s/saves/%016llX/", g_root.c_str(), (unsigned long long)g_mounted);
    return readFile(p + rel, out);
}
bool plat::readSaveFileHead(const std::string& rel, size_t max, std::vector<uint8_t>& out) {
    char p[256];
    snprintf(p, sizeof(p), "%s/saves/%016llX/", g_root.c_str(), (unsigned long long)g_mounted);
    return readFileHead(p + rel, max, out);
}
void plat::listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) {
    out.clear();
    if (!g_mounted) return;
    char p[256];
    snprintf(p, sizeof(p), "%s/saves/%016llX/", g_root.c_str(), (unsigned long long)g_mounted);
    listFilesRecursive(p, "", out);
}
void plat::closeSave() { g_mounted = 0; }
std::string plat::lastError() { return "no save folder (host)"; }
void plat::traceEnd() {}
void plat::trace(const std::string& step) { fprintf(stderr, "[trace] %s\n", step.c_str()); }
std::string plat::liveModuleStatus(int* tone) {
    if (tone) *tone = 0;
    return i18n::tr("live.host");
}
// Updates on PC: https://api.github.com/repos/<repo>/contents/<path>?ref=<branch> is read from
// $ACH_UPDATE_DIR/<path> (a copy of the "builds" branch). A token "bad" in update.json -> 401.
int plat::httpGet(const std::string& url, const std::vector<std::string>& headers, std::vector<uint8_t>& out,
                  ProgressFn progress, void* ctx, std::string& err) {
    out.clear();
    const char* dir = getenv("ACH_UPDATE_DIR");
    if (!dir) { err = "Could not resolve host (no ACH_UPDATE_DIR on PC)"; return 0; }
    for (const std::string& h : headers) if (h == "Authorization: Bearer bad") return 401;
    // releases: $ACH_UPDATE_DIR/release/latest.json (assets[].url = .../releases/assets/<name>) + release/<name>
    size_t ra = url.find("/releases/assets/");
    if (url.size() > 16 && url.compare(url.size() - 16, 16, "/releases/latest") == 0) {
        if (!readFile(std::string(dir) + "/release/latest.json", out)) return 404;
        return 200;
    }
    if (ra != std::string::npos) {
        if (!readFile(std::string(dir) + "/release/" + url.substr(ra + 17), out)) return 404;
        if (progress) progress((int)(out.size() >> 10), (int)(out.size() >> 10), ctx);
        return 200;
    }
    size_t c = url.find("/contents/"), q = url.find('?');
    if (c == std::string::npos) return 404;
    std::string rel = url.substr(c + 10, q == std::string::npos ? std::string::npos : q - c - 10);
    if (!readFile(std::string(dir) + "/" + rel, out)) return 404;
    if (progress) progress((int)(out.size() >> 10), (int)(out.size() >> 10), ctx);
    return 200;
}
// Sharing on PC: the file is copied to $ACH_SHARE_DIR/<n>.json.gz and the "collector" answers {"ok":true,"id":"host-<n>"}.
int plat::httpPostFile(const std::string&, const std::vector<std::string>&, const std::string& path,
                       std::vector<uint8_t>& out, ProgressFn progress, void* ctx, std::string& err) {
    out.clear();
    const char* dir = getenv("ACH_SHARE_DIR");
    if (!dir) { err = "Could not resolve host (no ACH_SHARE_DIR on PC)"; return 0; }
    std::vector<uint8_t> data;
    if (!readFile(path, data)) { err = "cannot open " + path; return 0; }
    static int n = 0;
    std::string id = "host-" + std::to_string(++n);
    if (!writeFile(std::string(dir) + "/" + id + ".json.gz", std::string(data.begin(), data.end()))) return 500;
    if (progress) progress((int)(data.size() >> 10), (int)(data.size() >> 10), ctx);
    std::string body = "{\"ok\":true,\"id\":\"" + id + "\"}";
    out.assign(body.begin(), body.end());
    return 200;
}
static std::string g_self;
void plat::setSelfPath(const std::string& p) { g_self = p; }
std::string plat::selfPath() { return g_self.empty() ? g_root + "/sd/" TNX_APP_NRO : g_self; }
std::string plat::sdRoot() { return g_root + "/sd/"; }
bool openGameFile(uint64_t, const std::string&, GameFile&, std::string& why) {
    why = "not on a Switch";
    return false;
}
bool installedGameVersion(uint64_t, uint32_t& version) {   // ACH_GAME_VERSION=2: the games were updated
    const char* v = getenv("ACH_GAME_VERSION");
    version = v ? (uint32_t)atoi(v) : 1;
    return true;
}
bool plat::restartLiveModule(std::string& msg) { msg = i18n::tr("live.restart_host"); return true; }
void plat::relaunchSelf() {}

std::string plat::dataDir() { return g_root + "/sd/" TNX_DATA_DIR; }
std::string plat::romfsDir() { return "romfs"; }
bool plat::fontData(int which, const uint8_t** data, size_t* size) {
    if (which != 0) return false;
    *data = g_font.data();
    *size = g_font.size();
    return true;
}
uint64_t plat::now() { return (uint64_t)time(NULL); }

static uint64_t g_ticks = 0;   // ACH_TICKS=40: each script step lasts 40 ms (animations; a step can be WAIT)
uint64_t plat::ticksMs() { return g_ticks; }
bool plat::poll() {
    g_ticks += getenv("ACH_TICKS") ? atoi(getenv("ACH_TICKS")) : 0;
    if (g_step >= g_script.size()) return false;
    const std::string t = g_script[g_step++];   // a copy: TAP inserts into g_script
    g_down = 0;
    g_touching = false;
    if (t.compare(0, 4, "TAP ") == 0 && sscanf(t.c_str() + 4, "%d %d", &g_touchX, &g_touchY) == 2) {
        g_touching = true;
        g_script.insert(g_script.begin() + g_step, "LIFT");   // the tap ends on the next step
    }
    if (t == "A") g_down = BTN_A; else if (t == "B") g_down = BTN_B; else if (t == "X") g_down = BTN_X;
    else if (t == "Y") g_down = BTN_Y; else if (t == "UP") g_down = BTN_UP; else if (t == "DOWN") g_down = BTN_DOWN;
    else if (t == "LEFT") g_down = BTN_LEFT; else if (t == "RIGHT") g_down = BTN_RIGHT;
    else if (t == "R") g_down = BTN_R; else if (t == "ZR") g_down = BTN_ZR; else if (t == "ZL") g_down = BTN_ZL; else if (t == "L") g_down = BTN_L; else if (t == "MINUS") g_down = BTN_MINUS;
    else if (t == "LS") g_down = BTN_STICK;
    else if (t == "RS") g_down = BTN_RSTICK;
    return true;
}
uint32_t* plat::beginDraw(int& stride) { stride = 1280; return g_px.data(); }
void plat::endDraw() {
    char p[256];
    snprintf(p, sizeof(p), "%s/out/frame_%03d.png", g_root.c_str(), g_frame++);
    if (!getenv("ACH_NO_PNG")) stbi_write_png(p, 1280, 720, 4, g_px.data(), 1280 * 4);
}
uint32_t plat::buttonsDown() { return g_down; }
uint32_t plat::buttonsHeld() { return 0; }
bool plat::touch(int& x, int& y) {
    if (!g_touching) return false;
    x = g_touchX;
    y = g_touchY;
    return true;
}
bool plat::keyboard(const std::string&, const std::string&, std::string& out, std::string& why) {
    const char* t = getenv("ACH_KEYBOARD");
    if (!t) { why = "no keyboard on a PC (ACH_KEYBOARD=text)"; return false; }
    out = t;
    return true;
}
bool plat::stopHeld() { return getenv("ACH_STOP") != nullptr; }   // PC: every long work is stopped
void plat::sleepMs(int) {}
bool plat::netInit(std::string&) { return true; }
std::string plat::localIp() { return "127.0.0.1"; }
void plat::keepAwake(bool) {}
void plat::releaseSelfFile() {}
uint64_t plat::liveModulePid() { return 0; }
#endif
