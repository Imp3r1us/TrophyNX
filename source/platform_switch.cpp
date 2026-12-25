#ifdef __SWITCH__
#include "title_id.h"
#include "tnx_paths.h"
#include "platform.h"
#include "history.h"
#include "i18n.h"
#include <switch.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <memory>
#include <algorithm>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include "version.h"
#include "startcache.h"
#include "render.h"
#include <curl/curl.h>

static AccountUid g_uid;
static std::string g_userName = "Player";
static PadState g_pad;
static Framebuffer g_fb;
static bool g_fbReady = false;
static bool g_saveMounted = false;
static bool g_pl = false, g_pdm = false, g_ns = false, g_acc = false, g_romfs = false;
static Result g_pdmRc = 0;   // last pdm:qry open result, for the log

// pdm:qry (the console's play log) accepts only a few sessions at a time; another module holding one can make the
// open fail for a moment (issue #152). Try again when the play log is needed instead of giving up at startup.
static bool ensurePdm(int tries) {
    for (int i = 0; !g_pdm && i < tries; i++) {
        if (i) svcSleepThread(250000000ULL);
        g_pdmRc = pdmqryInitialize();
        g_pdm = R_SUCCEEDED(g_pdmRc);
    }
    return g_pdm;
}
static uint64_t g_down = 0, g_held = 0;
static bool g_touching = false;
static int g_touchX = 0, g_touchY = 0;
static std::string g_lastError;

static uint32_t mapButtons(uint64_t k) {
    uint32_t b = 0;
    if (k & HidNpadButton_A) b |= plat::BTN_A;
    if (k & HidNpadButton_B) b |= plat::BTN_B;
    if (k & HidNpadButton_X) b |= plat::BTN_X;
    if (k & HidNpadButton_Y) b |= plat::BTN_Y;
    if (k & (HidNpadButton_Up | HidNpadButton_StickLUp | HidNpadButton_StickRUp)) b |= plat::BTN_UP;
    if (k & (HidNpadButton_Down | HidNpadButton_StickLDown | HidNpadButton_StickRDown)) b |= plat::BTN_DOWN;
    if (k & (HidNpadButton_Left | HidNpadButton_StickLLeft)) b |= plat::BTN_LEFT;
    if (k & (HidNpadButton_Right | HidNpadButton_StickLRight)) b |= plat::BTN_RIGHT;
    if (k & HidNpadButton_Minus) b |= plat::BTN_MINUS;
    if (k & HidNpadButton_L) b |= plat::BTN_L;
    if (k & HidNpadButton_ZL) b |= plat::BTN_ZL;
    if (k & HidNpadButton_R) b |= plat::BTN_R;
    if (k & HidNpadButton_ZR) b |= plat::BTN_ZR;
    if (k & HidNpadButton_StickL) b |= plat::BTN_STICK;
    if (k & HidNpadButton_StickR) b |= plat::BTN_RSTICK;
    return b;
}

static std::string hexRc(Result rc) { char b[16]; snprintf(b, sizeof(b), "0x%X", rc); return b; }
static std::string fwVersion() {
    u32 v = hosversionGet();
    char b[48];
    snprintf(b, sizeof(b), "%u.%u.%u%s", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), hosversionIsAtmosphere() ? " (Atmosphere)" : "");
    return b;
}
static u64 g_traceStart = 0;
static FILE* g_traceFile = nullptr;
static bool g_traceOver = false;   // after the start: open and close for each line, others may read the file

void plat::traceEnd() {
    if (g_traceFile) fclose(g_traceFile);
    g_traceFile = nullptr;
    g_traceOver = true;
}

void plat::trace(const std::string& step) {
    if (!g_traceStart) {
        g_traceStart = armGetSystemTick();
        mkdir(TNX_SD "switch", 0777);
        mkdir(TNX_SD TNX_DATA_DIR, 0777);
        FILE* f = fopen(TNX_SD TNX_DATA_DIR "/startup_log.txt", "w");   // one file per launch
        if (f) {
            time_t t = time(NULL);
            char d[32];
            strftime(d, sizeof(d), "%Y-%m-%d %H:%M:%S", gmtime(&t));
            fprintf(f, "TrophyNX %s startup, %s UTC, firmware %s\n", APP_VERSION, d, fwVersion().c_str());
            fclose(f);
        }
    }
    FILE* f = g_traceFile ? g_traceFile : fopen(TNX_SD TNX_DATA_DIR "/startup_log.txt", "a");
    if (!f) return;
    fprintf(f, "%7llu ms  %s\n", (unsigned long long)armTicksToNs(armGetSystemTick() - g_traceStart) / 1000000ULL, step.c_str());
    fflush(f);
    if (g_traceOver) { fclose(f); return; }
    fsync(fileno(f));   // on the card now, not when the file is closed
    g_traceFile = f;
}

bool plat::init(std::string& err) {
    trace("init: input");
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    hidInitializeTouchScreen();
    trace("init: framebuffer");

    if (R_FAILED(framebufferCreate(&g_fb, nwindowGetDefault(), 1280, 720, PIXEL_FORMAT_RGBA_8888, 2))) {
        err = "Could not create the framebuffer.";
        return false;
    }
    framebufferMakeLinear(&g_fb);
    g_fbReady = true;

    trace("init: romfs");
    g_romfs = R_SUCCEEDED(romfsInit());
    trace("init: pl (system font)");
    g_pl = R_SUCCEEDED(plInitialize(PlServiceType_User));
    trace("init: ns");
    g_ns = R_SUCCEEDED(nsInitialize());
    trace("init: pdm");
    ensurePdm(1);
    trace("init: account");
    g_acc = R_SUCCEEDED(accountInitialize(AccountServiceType_Administrator));
    if (!g_acc) g_acc = R_SUCCEEDED(accountInitialize(AccountServiceType_Application));
    if (!g_acc) { err = "Account service unavailable."; return false; }
    if (!g_ns) { err = "NS service unavailable."; return false; }

    // Pick the user: preselected (title override launch) or ask with the system selector.
    trace("init: user");
    Result rc = accountGetPreselectedUser(&g_uid);
    if (R_FAILED(rc) || !accountUidIsValid(&g_uid)) {
        PselUserSelectionSettings s;
        memset(&s, 0, sizeof(s));
        rc = pselShowUserSelector(&g_uid, &s);
        if (R_FAILED(rc) || !accountUidIsValid(&g_uid)) {
            // Fall back to the most recently opened user, then the first user.
            rc = accountGetLastOpenedUser(&g_uid);
            if (R_FAILED(rc) || !accountUidIsValid(&g_uid)) {
                AccountUid users[ACC_USER_LIST_SIZE];
                s32 n = 0;
                if (R_SUCCEEDED(accountListAllUsers(users, ACC_USER_LIST_SIZE, &n)) && n > 0) g_uid = users[0];
                else { err = "No user selected."; return false; }
            }
        }
    }
    trace("init: profile");
    AccountProfile prof;
    if (R_SUCCEEDED(accountGetProfile(&prof, g_uid))) {
        AccountProfileBase base;
        memset(&base, 0, sizeof(base));
        if (R_SUCCEEDED(accountProfileGet(&prof, NULL, &base))) g_userName = std::string(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
        accountProfileClose(&prof);
    }
    return true;
}

static bool g_net = false;      // sockets + curl, started by the first httpGet
static std::string g_self;

void plat::exit() {
    traceEnd();
    closeSave();
    if (g_net) { curl_global_cleanup(); socketExit(); }
    if (g_fbReady) framebufferClose(&g_fb);
    if (g_acc) accountExit();
    if (g_pdm) pdmqryExit();
    if (g_ns) nsExit();
    if (g_pl) plExit();
    if (g_romfs) romfsExit();
}

std::string plat::userName() { return g_userName; }

std::string plat::userKey() {
    char buf[40];
    snprintf(buf, sizeof(buf), "%016lx%016lx", (unsigned long)g_uid.uid[1], (unsigned long)g_uid.uid[0]);
    return buf;
}

void plat::listGames(std::vector<GameInfo>& out, ProgressFn progress, void* ctx) {
    out.clear();
    std::vector<NsApplicationRecord> recs;
    NsApplicationRecord buf[64];
    s32 offset = 0;
    u64 prevFirst = 0;
    trace("games: listing installed applications");
    // Guarded: a firmware that ignores the offset (always the same page) must not loop forever.
    for (int page = 0; page < 64; page++) {
        s32 n = 0;
        Result rc = nsListApplicationRecord(buf, 64, offset, &n);
        trace("games: page " + std::to_string(page) + " rc=" + hexRc(rc) + " n=" + std::to_string(n));
        if (R_FAILED(rc) || n <= 0) break;
        if (page > 0 && buf[0].application_id == prevFirst) { trace("games: same page again, stopping"); break; }
        prevFirst = buf[0].application_id;
        recs.insert(recs.end(), buf, buf + n);
        offset += n;
        if (n < 64) break;
    }
    trace("games: " + std::to_string(recs.size()) + " records");
    std::unique_ptr<NsApplicationControlData> ctl(new NsApplicationControlData);
    // Reading a game's control data (name, icon) takes ~25 ms: names are kept until the game's record changes, the icon
    // is read when it is shown (gameIcon).
    u64 lang = 0;
    if (R_SUCCEEDED(setInitialize())) { setGetSystemLanguage(&lang); setExit(); }
    const std::string cachePath = dataDir() + "/cache/names.txt", cacheVersion = APP_VERSION " " + std::to_string(lang);
    NameCache cache, now;
    cache.load(cachePath, cacheVersion);
    int fromCache = 0;
    bool renew = cache.games.size() != recs.size();
    for (size_t i = 0; i < recs.size(); i++) {
        if (progress) progress((int)i, (int)recs.size(), ctx);
        GameInfo g;
        g.id = recs[i].application_id;
        const std::string stamp = std::to_string(recs[i].last_event) + "." + std::to_string(recs[i].attributes) + "." + std::to_string(recs[i].last_updated);
        auto known = cache.games.find(g.id);
        if (known != cache.games.end() && known->second.stamp == stamp && !known->second.name.empty()) {
            g.name = known->second.name;
            now.games[g.id] = known->second;
            fromCache++;
            out.push_back(std::move(g));
            continue;
        }
        renew = true;
        char tid[40];
        snprintf(tid, sizeof(tid), "games: %zu %016lX", i, (unsigned long)g.id);
        trace(tid);
        u64 sz = 0;
        if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, g.id, ctl.get(), sizeof(NsApplicationControlData), &sz))) {
            NacpLanguageEntry* le = NULL;
            int idx = -1;
            if (R_SUCCEEDED(nacpGetLanguageEntry(&ctl->nacp, &le)) && le) idx = (int)(le - ctl->nacp.lang_data.lang);
            std::vector<std::string> names;
            if (ctl->nacp.titles_data_format == 1) {
                // [21.0.0+] compressed titles: the plain lang[] array would read as garbage
                decodeCompressedTitles((const uint8_t*)&ctl->nacp.lang_data, sizeof(ctl->nacp.lang_data), names);
            } else {
                for (int li = 0; li < 16; li++)
                    names.push_back(std::string(ctl->nacp.lang_data.lang[li].name, strnlen(ctl->nacp.lang_data.lang[li].name, 0x200)));
            }
            if (idx >= 0 && idx < (int)names.size() && isCleanText(names[idx])) g.name = names[idx];
            for (size_t li = 0; li < names.size() && !isCleanText(g.name); li++) g.name = names[li];   // any valid language
            if (!isCleanText(g.name)) g.name.clear();
            if (sz > sizeof(NacpStruct)) g.iconJpeg.assign(ctl->icon, ctl->icon + (sz - sizeof(NacpStruct)));
        }
        if (!g.name.empty()) now.games[g.id] = NameCache::Entry{stamp, g.name};
        if (g.name.empty()) {
            char t[32];
            snprintf(t, sizeof(t), "%016lX", (unsigned long)g.id);
            g.name = t;
        }
        out.push_back(std::move(g));
    }
    if (progress) progress((int)recs.size(), (int)recs.size(), ctx);
    if (renew) { makeDirs(dataDir() + "/cache"); now.save(cachePath, cacheVersion); }
    trace("games: listed, " + std::to_string(fromCache) + " names already known");
}

bool plat::gameIcon(uint64_t id, std::vector<uint8_t>& jpeg) {
    static std::unique_ptr<NsApplicationControlData> ctl(new NsApplicationControlData);
    u64 sz = 0;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, id, ctl.get(), sizeof(NsApplicationControlData), &sz)) ||
        sz <= sizeof(NacpStruct)) return false;
    jpeg.assign(ctl->icon, ctl->icon + (sz - sizeof(NacpStruct)));
    return true;
}

bool plat::gameRunning() {
    static int running = -1;   // the app is closed before the game can change
    if (running < 0) {
        running = 0;
        const AppletType type = appletGetAppletType();
        if (type != AppletType_Application && type != AppletType_SystemApplication && R_SUCCEEDED(pmdmntInitialize())) {
            u64 pid = 0;
            running = R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid)) && pid != 0;
            pmdmntExit();
        }
    }
    return running == 1;
}

std::string plat::gameDisplayVersion(uint64_t id) {
    std::unique_ptr<NsApplicationControlData> ctl(new NsApplicationControlData);
    u64 sz = 0;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, id, ctl.get(), sizeof(NsApplicationControlData), &sz)) ||
        sz < sizeof(NacpStruct)) return "";
    return std::string(ctl->nacp.display_version, strnlen(ctl->nacp.display_version, sizeof(ctl->nacp.display_version)));
}
uint64_t plat::random64() { return randomGet64(); }

// The console gives every save a new commit id and time when it is written, by the game or by a save manager.
void plat::saveMarks(const std::set<uint64_t>& wanted, std::map<uint64_t, std::string>& out) {
    out.clear();
    FsSaveDataInfoReader r;
    if (R_FAILED(fsOpenSaveDataInfoReader(&r, FsSaveDataSpaceId_User))) return;
    std::vector<FsSaveDataInfo> infos(64);
    int all = 0;
    for (int guard = 0; guard < 1024; guard++) {
        s64 n = 0;
        if (R_FAILED(fsSaveDataInfoReaderRead(&r, infos.data(), infos.size(), &n)) || n <= 0) break;
        for (s64 i = 0; i < n; i++) {
            const FsSaveDataInfo& s = infos[i];
            all++;
            if (!wanted.count(s.application_id) || s.save_data_type != FsSaveDataType_Account || s.save_data_index || s.save_data_rank != FsSaveDataRank_Primary ||
                memcmp(&s.uid, &g_uid, sizeof(AccountUid)) != 0) continue;
            FsSaveDataExtraData x;
            memset(&x, 0, sizeof(x));
            if (R_FAILED(fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&x, sizeof(x), FsSaveDataSpaceId_User, s.save_data_id))) continue;
            if (!x.commit_id || !x.timestamp) continue;
            char b[80];
            snprintf(b, sizeof(b), "%llx.%llx.%llx", (unsigned long long)s.save_data_id, (unsigned long long)x.commit_id, (unsigned long long)x.timestamp);
            out[s.application_id] = b;
        }
    }
    fsSaveDataInfoReaderClose(&r);
    trace("saves: " + std::to_string(all) + " on the console, " + std::to_string(out.size()) + " checked");
}

PlayStats plat::playStats(uint64_t id) {
    PlayStats p;
    if (!ensurePdm(1)) return p;
    PdmPlayStatistics s;
    memset(&s, 0, sizeof(s));
    if (R_SUCCEEDED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(id, g_uid, false, &s))) {
        p.valid = true;
        p.playtimeNs = s.playtime;
        p.launches = s.total_launches;
        p.lastPlayed = s.last_timestamp_user;
    }
    return p;
}

// Local UTC offset (seconds) from the console's time zone, so play days start at local midnight.
static int64_t localUtcOffset() {
    u64 now = 0;
    if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now))) return 0;
    TimeCalendarTime cal;
    TimeCalendarAdditionalInfo info;
    if (R_FAILED(timeToCalendarTimeWithMyRule(now, &cal, &info))) return 0;
    return info.offset;
}

// Per-user play days from the account events of the play log: on 10.0.0+ each "open" / "close" of the
// user account by an application carries its program id. Older firmware: application events, all users.
void plat::playHistory(PlayHistory& out) {
    out = PlayHistory();
    if (!ensurePdm(8)) {
        char e[96];
        snprintf(e, sizeof(e), "pdm:qry unavailable (rc=0x%X, module %u, desc %u)", g_pdmRc, R_MODULE(g_pdmRc), R_DESCRIPTION(g_pdmRc));
        out.notes.push_back(e);
        return;
    }
    int64_t off = localUtcOffset();
    s32 total = 0, start = 0, end = 0;
    Result rc = pdmqryGetAvailablePlayEventRange(&total, &start, &end);
    char b[200];
    snprintf(b, sizeof(b), "play log range: rc=0x%X, %d entries, index %d..%d, UTC offset %+ld min", rc, total, start, end, (long)(off / 60));
    out.notes.push_back(b);
    if (R_FAILED(rc) || total <= 0) return;

    const s32 batch = 128;
    std::vector<PdmAccountEvent> ev(batch);
    const std::string cachePath = dataDir() + "/cache/playlog_" + userKey() + ".txt";
    PlayEventCache log;
    if (log.load(cachePath, APP_VERSION)) {   // same log as last time: only its new entries are read
        s32 n = 0;
        if (log.start != start || log.last < start || log.last > end || R_FAILED(pdmqryQueryAccountEvent(log.last, ev.data(), 1, &n)) || n != 1 ||
            (s32)ev[0].entry_index != log.last || ev[0].timestamp_user != log.lastTime) log = PlayEventCache();
    }
    const int known = log.read;
    std::map<uint64_t, uint64_t> openAt;   // program id -> open time of the current session
    int opens = 0, closes = 0, otherTypes = 0;
    s32 idx = log.last >= start ? log.last + 1 : start;
    for (int guard = 0; guard < 4096 && idx <= end; guard++) {
        s32 n = 0;
        rc = pdmqryQueryAccountEvent(idx, ev.data(), batch, &n);
        if (R_FAILED(rc) || n <= 0) break;
        for (s32 i = 0; i < n; i++) {
            const PdmAccountEvent& e = ev[i];
            log.read++;
            log.last = (s32)e.entry_index;
            log.lastTime = e.timestamp_user;
            if (memcmp(&e.uid, &g_uid, sizeof(AccountUid)) != 0) continue;
            if (uint64_t pid = titleid::applicationId(e.program_id))   // games inside a collection count for it
                log.events.push_back({pid, e.timestamp_user, (int)e.type});
        }
        s32 next = (s32)ev[n - 1].entry_index + 1;
        if (next <= idx) break;
        idx = next;
    }
    for (const PlayEventCache::Event& e : log.events) {
        auto it = openAt.find(e.program);
        if (e.type == 0) {
            opens++;
            if (it != openAt.end()) addSessionDays(out.days[e.program], it->second, it->second, off);   // never closed
            openAt[e.program] = e.time;
        } else if (e.type == 1) {
            closes++;
            if (it != openAt.end()) { addSessionDays(out.days[e.program], it->second, e.time, off); openAt.erase(it); }
            else addSessionDays(out.days[e.program], e.time, e.time, off);
        } else otherTypes++;
    }
    for (auto& kv : openAt) addSessionDays(out.days[kv.first], kv.second, kv.second, off);   // still running / not closed
    if (log.read != known && !log.events.empty()) {
        log.start = start;
        makeDirs(dataDir() + "/cache");
        log.save(cachePath, APP_VERSION);
    }
    snprintf(b, sizeof(b), "account events: %d (%d new), %d for this user with a program id (%d open, %d close, %d other)",
             log.read, log.read - known, (int)log.events.size(), opens, closes, otherTypes);
    out.notes.push_back(b);
    if (!out.days.empty()) { out.valid = true; out.source = "account events (this user)"; return; }

    // Fallback: application launch / focus events (every user).
    std::vector<PdmAppletEvent> ae(batch);
    int appEvents = 0;
    idx = start;
    for (int guard = 0; guard < 4096 && idx <= end; guard++) {
        s32 n = 0;
        rc = pdmqryQueryAppletEvent(idx, false, ae.data(), batch, &n);
        if (R_FAILED(rc) || n <= 0) break;
        for (s32 i = 0; i < n; i++) {
            const PdmAppletEvent& e = ae[i];
            if (e.event_type != PdmAppletEventType_Launch && e.event_type != PdmAppletEventType_InFocus) continue;
            if (!e.program_id || !e.timestamp_user) continue;
            appEvents++;
            addSessionDays(out.days[titleid::applicationId(e.program_id)], e.timestamp_user, e.timestamp_user, off);
        }
        s32 next = (s32)ae[n - 1].entry_index + 1;
        if (next <= idx) break;
        idx = next;
    }
    snprintf(b, sizeof(b), "application events (all users): %d launch/focus events, %d games", appEvents, (int)out.days.size());
    out.notes.push_back(b);
    if (!out.days.empty()) { out.valid = true; out.source = "application events (all users)"; }
}

// Screenshots and videos per game, from both album storages (console + SD card).
void plat::albumCounts(AlbumCounts& out) {
    out = AlbumCounts();
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) {
        char b[64]; snprintf(b, sizeof(b), "caps:a unavailable (rc=0x%X)", rc);
        out.notes.push_back(b);
        return;
    }
    const CapsAlbumStorage stores[2] = {CapsAlbumStorage_Nand, CapsAlbumStorage_Sd};
    for (CapsAlbumStorage st : stores) {
        // Counting them first would go through the whole album twice: only when there are more than this
        u64 count = 4000, got = 0;
        std::vector<CapsAlbumEntry> list(count);
        rc = capsaGetAlbumFileList(st, &got, list.data(), count);
        const bool listed = R_SUCCEEDED(rc) && got < count;
        if (!listed) rc = capsaGetAlbumFileCount(st, &count);
        char b[160];
        if (R_FAILED(rc)) {
            snprintf(b, sizeof(b), "album %s: count failed rc=0x%X", st == CapsAlbumStorage_Sd ? "SD" : "NAND", rc);
            out.notes.push_back(b);
            continue;
        }
        if (!listed) {
            if (count > 100000) count = 100000;
            list.resize(count ? count : 1);
            got = 0;
            if (count) rc = capsaGetAlbumFileList(st, &got, list.data(), count);
            if (R_FAILED(rc)) got = 0;
        }
        int shots = 0, movies = 0;
        for (u64 i = 0; i < got && i < count; i++) {
            const CapsAlbumFileId& f = list[i].file_id;
            if (f.content == CapsAlbumFileContents_ScreenShot || f.content == CapsAlbumFileContents_ExtraScreenShot) { out.screenshots[f.application_id]++; shots++; }
            else if (f.content == CapsAlbumFileContents_Movie || f.content == CapsAlbumFileContents_ExtraMovie) { out.videos[f.application_id]++; movies++; }
        }
        snprintf(b, sizeof(b), "album %s: %llu files listed (rc=0x%X), %d screenshots, %d videos", st == CapsAlbumStorage_Sd ? "SD" : "NAND",
                 (unsigned long long)got, rc, shots, movies);
        out.notes.push_back(b);
        out.valid = true;
    }
    capsaExit();
}

bool plat::openSave(uint64_t id) {
    closeSave();
    Result rc = fsdevMountSaveDataReadOnly("achsave", id, g_uid);
    g_saveMounted = R_SUCCEEDED(rc);
    if (!g_saveMounted) {
        char b[160];
        // 0x7D402 (module 2 / desc 1002) = no save for this user; other codes often mean the game is running
        snprintf(b, sizeof(b), "mount failed: rc=0x%X (module %u, desc %u)%s", rc, R_MODULE(rc), R_DESCRIPTION(rc),
                 rc == 0x7D402 ? " = no save data for this user" : " (is the game still running/suspended?)");
        g_lastError = b;
    } else g_lastError.clear();
    return g_saveMounted;
}

std::string plat::lastError() { return g_lastError; }

// The live module is "on" when TNX_MODULE_BOOT_FLAG (atmosphere/contents/<id>/flags/boot2.flag) exists (what Atmosphère
// and Ultrahand use to start it at boot). Without it the app never starts the module itself.
static bool liveModuleEnabled() {
    FILE* flag = fopen(TNX_SD TNX_MODULE_BOOT_FLAG, "rb");
    if (!flag) return false;
    fclose(flag);
    return true;
}

// Crash guard of the live module (sysmodule/include/guard.h): "low_boots N" in memory_guard.txt while it runs in
// low-memory mode after a 2001-0132; module_paused.txt when it turned itself off after a second one.
static int liveLowMemoryBoots() {
    FILE* f = fopen((plat::dataDir() + "/" TNX_MEMORY_GUARD_FILE).c_str(), "rb");
    if (!f) return 0;
    char t[256] = {0};
    fread(t, 1, sizeof(t) - 1, f);
    fclose(f);
    const char* l = strstr(t, "low_boots ");
    return l ? atoi(l + 10) : 0;
}

// The crash guard (sysmodule/include/guard.h) keeps the module out of the boot after a 2001-0132; a start from here
// is not a boot start, and the flag says so (the module ignores it after 5 minutes).
static void markLateStart() {
    if (FILE* f = fopen((plat::dataDir() + "/" TNX_LATE_START_FILE).c_str(), "wb")) { fputs("1\n", f); fclose(f); }
}
static void clearLateStart() { remove((plat::dataDir() + "/" TNX_LATE_START_FILE).c_str()); }

std::string plat::liveModuleStatus(int* toneOut) {
    const u64 LIVE_ID = tnx::kModuleProgramId;
    int dummy = 0, &tone = toneOut ? *toneOut : dummy;
    tone = -1;
    char hex[16];
    u64 pid = 0;
    bool pmd = R_SUCCEEDED(pmdmntInitialize());
    if (pmd && R_SUCCEEDED(pmdmntGetProcessId(&pid, LIVE_ID)) && pid) {
        pmdmntExit();
        int low = liveLowMemoryBoots();
        tone = 1;
        std::string pidText = std::to_string((unsigned long long)pid);
        if (low > 0) return i18n::fmt("live.low_memory", {{"pid", pidText}, {"n", std::to_string(low)}});
        return i18n::fmt("live.running", {{"pid", pidText}});
    }
    if (pmd) pmdmntExit();
    FILE* f = fopen(TNX_SD TNX_MODULE_EXEFS, "rb");
    if (!f) { tone = 0; return i18n::tr("live.not_installed"); }
    fclose(f);
    // No boot2.flag = the player turned the module off (Ultrahand or by renaming it): never start it from here.
    if (!liveModuleEnabled()) return i18n::tr("live.off");
    // Never restart a module that paused itself for the console's safety.
    if (FILE* p = fopen((plat::dataDir() + "/" TNX_MODULE_PAUSED_FILE).c_str(), "rb")) {
        fclose(p);
        return i18n::tr("live.paused");
    }
    Result rc = pmshellInitialize();
    if (R_FAILED(rc)) {
        snprintf(hex, sizeof(hex), "%X", rc);
        return i18n::fmt("live.no_pm", {{"rc", hex}});
    }
    NcmProgramLocation loc;
    memset(&loc, 0, sizeof(loc));
    loc.program_id = LIVE_ID;
    loc.storageID = NcmStorageId_None;
    markLateStart();   // tells the crash guard this is not a boot start
    rc = pmshellLaunchProgram(0, &loc, &pid);
    pmshellExit();
    if (R_FAILED(rc)) clearLateStart();
    if (R_SUCCEEDED(rc)) { tone = 1; return i18n::fmt("live.started", {{"pid", std::to_string((unsigned long long)pid)}}); }
    snprintf(hex, sizeof(hex), "%X", rc);
    return i18n::fmt("live.start_fail", {{"rc", hex}, {"module", std::to_string(R_MODULE(rc))}, {"desc", std::to_string(R_DESCRIPTION(rc))}});
}

// ---------------------------------------------------------------- updates
struct HttpCtx {
    std::vector<uint8_t>* out;
    plat::ProgressFn progress;
    void* ctx;
};

static size_t httpWrite(char* p, size_t sz, size_t n, void* user) {
    HttpCtx* h = (HttpCtx*)user;
    h->out->insert(h->out->end(), (uint8_t*)p, (uint8_t*)p + sz * n);
    return sz * n;
}

static int httpProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    HttpCtx* h = (HttpCtx*)user;
    if (h->progress && total > 0) h->progress((int)(now >> 10), (int)(total >> 10), h->ctx);   // KB
    return 0;
}

bool plat::netInit(std::string& err) {
    if (g_net) return true;
    Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) { char b[64]; snprintf(b, sizeof(b), "network unavailable (rc=0x%X)", rc); err = b; return false; }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) { socketExit(); err = "curl init failed"; return false; }
    g_net = true;
    return true;
}

void plat::keepAwake(bool on) { appletSetMediaPlaybackState(on); }

std::string plat::localIp() {
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) return "";
    u32 ip = 0;
    Result rc = nifmGetCurrentIpAddress(&ip);
    nifmExit();
    if (R_FAILED(rc) || ip == 0) return "";
    char b[20];
    snprintf(b, sizeof(b), "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, ip >> 24);
    return b;
}

int plat::httpGet(const std::string& url, const std::vector<std::string>& headers, std::vector<uint8_t>& out,
                  ProgressFn progress, void* ctx, std::string& err) {
    out.clear();
    if (!netInit(err)) return 0;
    CURL* c = curl_easy_init();
    if (!c) { err = "curl init failed"; return 0; }
    struct curl_slist* hl = nullptr;
    for (const std::string& h : headers) hl = curl_slist_append(hl, h.c_str());
    HttpCtx hc = {&out, progress, ctx};
    char ebuf[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hl);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, httpWrite);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &hc);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, httpProgress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &hc);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, ebuf);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 100L);   // give up after 30 s below 100 B/s
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    CURLcode r = curl_easy_perform(c);
    long code = 0;
    if (r == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    else err = std::string(curl_easy_strerror(r)) + (ebuf[0] ? std::string(": ") + ebuf : "");
    curl_slist_free_all(hl);
    curl_easy_cleanup(c);
    return (int)code;
}

static size_t httpRead(char* p, size_t sz, size_t n, void* user) { return fread(p, 1, sz * n, (FILE*)user); }

static int httpUpProgress(void* user, curl_off_t, curl_off_t, curl_off_t total, curl_off_t now) {
    HttpCtx* h = (HttpCtx*)user;
    if (h->progress && total > 0) h->progress((int)(now >> 10), (int)(total >> 10), h->ctx);   // KB sent
    return 0;
}

int plat::httpPostFile(const std::string& url, const std::vector<std::string>& headers, const std::string& path,
                       std::vector<uint8_t>& out, ProgressFn progress, void* ctx, std::string& err) {
    out.clear();
    if (!netInit(err)) return 0;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { err = "cannot open " + path; return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    CURL* c = curl_easy_init();
    if (!c) { fclose(f); err = "curl init failed"; return 0; }
    struct curl_slist* hl = nullptr;
    for (const std::string& h : headers) hl = curl_slist_append(hl, h.c_str());
    HttpCtx hc = {&out, progress, ctx};
    char ebuf[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hl);
    curl_easy_setopt(c, CURLOPT_POST, 1L);
    curl_easy_setopt(c, CURLOPT_READFUNCTION, httpRead);
    curl_easy_setopt(c, CURLOPT_READDATA, f);
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)size);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, httpWrite);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &hc);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, httpUpProgress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &hc);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, ebuf);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 100L);   // give up after 30 s below 100 B/s
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    CURLcode r = curl_easy_perform(c);
    long code = 0;
    if (r == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    else err = std::string(curl_easy_strerror(r)) + (ebuf[0] ? std::string(": ") + ebuf : "");
    curl_slist_free_all(hl);
    curl_easy_cleanup(c);
    fclose(f);
    return (int)code;
}

void plat::setSelfPath(const std::string& p) { g_self = p; }
std::string plat::selfPath() { return g_self; }
std::string plat::sdRoot() { return TNX_SD; }

bool plat::restartLiveModule(std::string& msg) {
    const u64 LIVE_ID = tnx::kModuleProgramId;
    Result rc = pmshellInitialize();
    if (R_FAILED(rc)) { char b[16]; snprintf(b, sizeof(b), "%X", rc); msg = i18n::fmt("live.restart_no_pm", {{"rc", b}}); return false; }
    u64 oldPid = liveModulePid();
    pmshellTerminateProgram(LIVE_ID);   // fails harmlessly if it wasn't running
    // termination is asynchronous: launching again while the old process still exists fails
    for (int i = 0; i < 50 && liveModulePid() != 0; i++) svcSleepThread(100000000ULL);
    if (liveModulePid() != 0) {
        pmshellExit();
        msg = i18n::fmt("live.restart_stuck", {{"pid", std::to_string((unsigned long long)oldPid)}});
        return false;
    }
    if (!liveModuleEnabled()) {   // turned off: the new file is installed, but it is not started
        pmshellExit();
        msg = i18n::tr("live.restart_off");
        return true;
    }
    NcmProgramLocation loc;
    memset(&loc, 0, sizeof(loc));
    loc.program_id = LIVE_ID;
    loc.storageID = NcmStorageId_None;
    u64 pid = 0;
    markLateStart();
    rc = pmshellLaunchProgram(0, &loc, &pid);
    pmshellExit();
    if (R_FAILED(rc)) clearLateStart();
    if (R_SUCCEEDED(rc)) { msg = i18n::fmt("live.restarted", {{"pid", std::to_string((unsigned long long)pid)}}); return true; }
    char b[16];
    snprintf(b, sizeof(b), "%X", rc);
    msg = i18n::fmt("live.restart_fail", {{"rc", b}});
    return false;
}

void plat::releaseSelfFile() {
    if (g_romfs) romfsExit();
    g_romfs = false;
}

uint64_t plat::liveModulePid() {
    u64 pid = 0;
    if (R_FAILED(pmdmntInitialize())) return 0;
    if (R_FAILED(pmdmntGetProcessId(&pid, tnx::kModuleProgramId))) pid = 0;
    pmdmntExit();
    return pid;
}

void plat::relaunchSelf() {
    if (!g_self.empty()) envSetNextLoad(g_self.c_str(), g_self.c_str());
}

bool plat::readSaveFile(const std::string& rel, std::vector<uint8_t>& out) {
    if (!g_saveMounted) return false;
    return readFile("achsave:/" + rel, out);
}

bool plat::readSaveFileHead(const std::string& rel, size_t max, std::vector<uint8_t>& out) {
    if (!g_saveMounted) return false;
    return readFileHead("achsave:/" + rel, max, out);
}

void plat::listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) {
    out.clear();
    if (g_saveMounted) listFilesRecursive("achsave:/", "", out);
}

void plat::closeSave() {
    if (g_saveMounted) fsdevUnmountDevice("achsave");
    g_saveMounted = false;
}

std::string plat::dataDir() { return TNX_SD TNX_DATA_DIR; }
std::string plat::romfsDir() { return "romfs:"; }

bool plat::fontData(int which, const uint8_t** data, size_t* size) {
    if (!g_pl) return false;
    PlFontData f;
    if (R_FAILED(plGetSharedFontByType(&f, which == 0 ? PlSharedFontType_Standard : PlSharedFontType_NintendoExt))) return false;
    *data = (const uint8_t*)f.address;
    *size = f.size;
    return true;
}

uint64_t plat::now() { return (uint64_t)time(NULL); }

bool plat::poll() {
    if (!appletMainLoop()) return false;
    padUpdate(&g_pad);
    g_down = padGetButtonsDown(&g_pad);
    g_held = padGetButtons(&g_pad);
    HidTouchScreenState ts = {};
    g_touching = hidGetTouchScreenStates(&ts, 1) && ts.count > 0;
    if (g_touching) { g_touchX = (int)ts.touches[0].x; g_touchY = (int)ts.touches[0].y; }
    return true;
}

uint32_t* plat::beginDraw(int& stride) {
    u32 s = 0;
    uint32_t* p = (uint32_t*)framebufferBegin(&g_fb, &s);
    stride = (int)(s / 4);
    return p;
}

void plat::endDraw() { framebufferEnd(&g_fb); }
uint32_t plat::buttonsDown() { return mapButtons(g_down); }
uint32_t plat::buttonsHeld() { return mapButtons(g_held); }
bool plat::touch(int& x, int& y) {
    if (!g_touching) return false;
    x = g_touchX;
    y = g_touchY;
    return true;
}
bool plat::keyboard(const std::string& title, const std::string& initial, std::string& out, std::string& why) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { why = "the keyboard can't open while a game is running behind TrophyNX"; return false; }
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetHeaderText(&kbd, title.c_str());
    swkbdConfigSetInitialText(&kbd, initial.c_str());
    swkbdConfigSetStringLenMax(&kbd, 120);
    char buf[512] = {0};
    Result rc = swkbdShow(&kbd, buf, sizeof(buf));
    swkbdClose(&kbd);
    if (R_FAILED(rc)) { why = "the keyboard was closed, or can't open while a game is running behind TrophyNX"; return false; }
    out = buf;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) why = "nothing typed";
    return !out.empty();
}
bool plat::stopHeld() {
    padUpdate(&g_pad);
    return (padGetButtons(&g_pad) & HidNpadButton_B) != 0;
}
uint64_t plat::ticksMs() { return armTicksToNs(armGetSystemTick()) / 1000000ULL + 1; }
void plat::sleepMs(int ms) { svcSleepThread((s64)ms * 1000000LL); }
#endif
