// sys-trophynx: background module that watches games' memory while you play (like RetroAchievements),
// unlocks achievements live and shows popups. BotW: flag objects found by their layout (flagscan.cpp).
// Any game: "memory" rules, values at per-build addresses (include/memrules.h). For every game with a
// save reader it also reads the save each time the game saves, from the save image in NAND ("live save",
// livesave.cpp), and once more as soon as the game closes ("scan on close", closescan.cpp).
#include "title_id.h"
#include "tnx_paths.h"
#include <switch.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <malloc.h>
#include <map>
#include <memory>
#include <unistd.h>
#include <set>
#include <string>
#include <sys/stat.h>
#include <vector>
#include "cJSON.h"
#include "dmntcht.h"
#include "flagscan.h"
#include "popup.h"
#include "game_i18n.h"
#include "popup_draw.h"
#include "botw_json.h"
#include "saveprobe.h"
#include "closescan.h"
#include "livesave.h"
#include "capture.h"
#include "store.h"
#include "heap.h"
#include "guard.h"
#include "memrules.h"
#include "hookport.h"
#include "gamefile.h"
#include "patchcheck.h"
#include "scripthook.h"
#include "overlay_data.h"
#include "playlog.h"
#include "prefs.h"
#include "i18n.h"
#include "stackmark.h"
#include "syslimits.h"
#include "lang_json.h"

#define MODULE_VERSION "0.46.3"
static const u64 BOTW_ID = 0x01007EF00011E000ULL;

extern "C" {
// Sysmodule setup: no applet, small fixed heap.
u32 __nx_applet_type = AppletType_None;
// nv's default transfer memory is 8 MB; the popup layer needs very little (same value as Tesla).
u32 __nx_nv_transfermem_size = 0x15000;
void __libnx_init_time(void);
u32 __nx_fs_num_sessions = 1;
// Heap: __libnx_initheap and malloc are in heap.cpp (a 512 KB fixed pool; a heap region only while a task needs it).

void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_SUCCEEDED(timeInitialize())) __libnx_init_time();
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    fsdevMountSdmc();
}

void __appExit(void) {
    fsdevUnmountAll();
    fsExit();
    timeExit();
    smExit();
}
}

// ---------------------------------------------------------------- log
static void logf(const char* fmt, ...) {
    char path[128];
    snprintf(path, sizeof(path), "%s/live_log.txt", dataDir().c_str());
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size > 256 * 1024) {   // keep it small: rotate once
        char old[140];
        snprintf(old, sizeof(old), "%s.old", path);
        remove(old);
        rename(path, old);
    }
    FILE* f = fopen(path, "a");
    if (!f) return;
    time_t t = time(NULL);
    char tb[32];
    strftime(tb, sizeof(tb), "%m-%d %H:%M:%S", gmtime(&t));
    fprintf(f, "[%s] ", tb);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ---------------------------------------------------------------- definitions
static uint32_t crc32str(const char* s) {
    uint32_t crc = 0xFFFFFFFFu;
    for (; *s; s++) {
        crc ^= (uint8_t)*s;
        for (int k = 0; k < 8; k++) crc = (crc & 1) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
    }
    return crc ^ 0xFFFFFFFFu;
}
static uint32_t hashOf(const char* s) {
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return (uint32_t)strtoul(s, nullptr, 16);
    return crc32str(s);
}

enum RuleKind { R_FLAG, R_COUNT, R_SUM };
struct LiveAch {
    std::string id, name, desc;
    int points = 10, tier = 0;
    RuleKind kind = R_FLAG;
    std::vector<uint32_t> hashes;
    double target = 1;
    bool hasEquals = false;
    uint32_t equals = 0;
};

static std::vector<LiveAch> loadDefinition(std::string& gameName) {
    std::vector<LiveAch> out;
    std::string txt((const char*)botw_json, botw_json_size);
    cJSON* root = cJSON_Parse(txt.c_str());
    if (!root) { logf("ERROR: embedded definition is not valid JSON"); return out; }
    cJSON* n = cJSON_GetObjectItem(root, "name");
    if (cJSON_IsString(n)) gameName = n->valuestring;
    cJSON* a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItem(root, "achievements")) {
        cJSON* r = cJSON_GetObjectItem(a, "rule");
        cJSON* type = cJSON_GetObjectItem(r, "type");
        if (!cJSON_IsString(type)) continue;
        LiveAch x;
        std::string t = type->valuestring;
        if (t == "flag" || t == "value") x.kind = R_FLAG;
        else if (t == "count") x.kind = R_COUNT;
        else if (t == "sum") x.kind = R_SUM;
        else continue;   // play-time rules are handled by the app
        x.id = cJSON_GetObjectItem(a, "id")->valuestring;
        x.name = cJSON_GetObjectItem(a, "name")->valuestring;
        cJSON* p = cJSON_GetObjectItem(a, "points");
        if (cJSON_IsNumber(p)) x.points = p->valueint;
        cJSON* d = cJSON_GetObjectItem(a, "desc");
        if (cJSON_IsString(d)) x.desc = d->valuestring;
        cJSON* tr = cJSON_GetObjectItem(a, "tier");   // optional; default from points (<25 bronze, <50 silver, else gold)
        x.tier = popupTierFor(cJSON_IsString(tr) ? tr->valuestring : nullptr, x.points);
        cJSON* v;
        if (cJSON_IsString(v = cJSON_GetObjectItem(r, "name"))) x.hashes.push_back(hashOf(v->valuestring));
        if (cJSON_IsString(v = cJSON_GetObjectItem(r, "hash"))) x.hashes.push_back(hashOf(v->valuestring));
        cJSON* e;
        cJSON_ArrayForEach(e, cJSON_GetObjectItem(r, "names")) if (cJSON_IsString(e)) x.hashes.push_back(hashOf(e->valuestring));
        if (cJSON_IsString(v = cJSON_GetObjectItem(r, "pattern"))) {
            int from = cJSON_GetObjectItem(r, "from")->valueint, to = cJSON_GetObjectItem(r, "to")->valueint;
            for (int i = from; i <= to; i++) {
                char b[128];
                snprintf(b, sizeof(b), v->valuestring, i);
                x.hashes.push_back(crc32str(b));
            }
        }
        if (cJSON_IsNumber(v = cJSON_GetObjectItem(r, "target"))) x.target = v->valuedouble;
        if ((v = cJSON_GetObjectItem(r, "equals"))) {
            x.hasEquals = true;
            x.equals = cJSON_IsString(v) ? hashOf(v->valuestring) : (uint32_t)v->valuedouble;
        }
        out.push_back(x);
    }
    cJSON_Delete(root);
    return out;
}

// ---------------------------------------------------------------- unlock store (shared with the app): store.cpp
static std::string userKey() { return lastUser(); }

// ---------------------------------------------------------------- memory access
// Normally through Atmosphère's dmnt:cht. When dmnt refuses to attach (it does on some launches,
// see the 0.3.x logs) we debug the game ourselves, sys-botbase style: attach, read, detach. While
// attached the game is paused, so attachments are kept very short (<= 30 ms).
static bool g_own = false;        // own-debugger mode for the current game session
static u64 g_ownPid = 0;
static Handle g_dbg = INVALID_HANDLE;
static u64 g_dbgTick = 0;

static bool ownAttach() {
    if (g_dbg != INVALID_HANDLE) return true;
    if (R_FAILED(svcDebugActiveProcess(&g_dbg, g_ownPid))) { g_dbg = INVALID_HANDLE; return false; }
    g_dbgTick = armGetSystemTick();
    return true;
}
static void ownDetach() {
    if (g_dbg != INVALID_HANDLE) { svcCloseHandle(g_dbg); g_dbg = INVALID_HANDLE; }   // closing resumes the game
}

struct DmntReader : MemReader {
    bool read(uint64_t addr, void* buf, size_t size) override {
        if (!g_own) return R_SUCCEEDED(dmntchtReadCheatProcessMemory(addr, buf, size));
        return ownAttach() && R_SUCCEEDED(svcReadDebugProcessMemory(buf, g_dbg, addr, size));
    }
};

static void scanYield() {
    if (g_own && g_dbg != INVALID_HANDLE && armTicksToNs(armGetSystemTick() - g_dbgTick) > 30000000ULL) {
        ownDetach();                  // let the game run between bursts
        svcSleepThread(15000000ULL);
        return;
    }
    svcSleepThread(100000);           // 0.1 ms between 64 KiB chunks: stay gentle on the CPU
}

// Own mode: mappings + main module range from the game's memory map. Main = 2nd static code
// region (after rtld), up to the next code region (covers its .rodata/.data, where vtables live).
static bool ownMemoryMap(std::vector<MemoryInfo>& out, uint64_t& mainBase, uint64_t& mainSize) {
    out.clear();
    if (!ownAttach()) return false;
    u64 addr = 0;
    std::vector<u64> code;
    while (true) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryDebugProcessMemory(&mi, &pi, g_dbg, addr))) break;
        if (mi.type != MemType_Unmapped) out.push_back(mi);
        if (mi.type == MemType_CodeStatic && mi.perm == Perm_Rx) code.push_back(mi.addr);
        u64 next = mi.addr + mi.size;
        if (next <= addr) break;
        addr = next;
    }
    ownDetach();
    mainBase = mainSize = 0;
    if (code.size() >= 2) { mainBase = code[1]; mainSize = (code.size() >= 3 ? code[2] : code[1] + 0x4000000) - code[1]; }
    else if (code.size() == 1) { mainBase = code[0]; mainSize = 0x4000000; }
    return !out.empty();
}

static bool collectHeap(std::vector<MemRegion>& regions, uint64_t& total) {
    regions.clear();
    total = 0;
    std::vector<MemoryInfo> maps;
    u64 got = 0;
    if (g_own) {
        uint64_t b, sz;
        if (!ownMemoryMap(maps, b, sz)) return false;
        got = maps.size();
    } else {
        u64 count = 0;
        if (R_FAILED(dmntchtGetCheatProcessMappingCount(&count)) || count == 0) return false;
        maps.resize(count);
        if (R_FAILED(dmntchtGetCheatProcessMappings(maps.data(), count, 0, &got))) return false;
    }
    for (u64 i = 0; i < got; i++) {
        const MemoryInfo& m = maps[i];
        if (m.type == MemType_Heap && (m.perm & Perm_Rw) == Perm_Rw) {
            regions.push_back({m.addr, m.size});
            total += m.size;
        }
    }
    return !regions.empty();
}

// ---------------------------------------------------------------- pending app update
// The app can't replace its own .nro while it runs (it keeps the file open). Since 0.10.1 it releases it
// first; older versions left the new file next to it as "TrophyNX.nro.new". At boot the app isn't
// running yet, so finish that swap here (the .new file was written only after its SHA-256 matched).
static void finishPendingAppUpdate() {
    static const char* const APPS[] = {TNX_SD TNX_APP_NRO, TNX_SD TNX_DATA_DIR "/TrophyNX.nro"};
    for (const char* app : APPS) {
        std::string nro = app, tmp = nro + ".new", old = nro + ".old";
        struct stat st;
        if (stat(tmp.c_str(), &st) != 0 || st.st_size < 4096) continue;
        remove(old.c_str());
        bool had = stat(nro.c_str(), &st) == 0;
        if (had && rename(nro.c_str(), old.c_str()) != 0) { logf("pending update: %s is in use, left %s", app, tmp.c_str()); continue; }
        if (rename(tmp.c_str(), nro.c_str()) != 0) {
            if (had) rename(old.c_str(), nro.c_str());
            logf("pending update: could not install %s", tmp.c_str());
            continue;
        }
        remove(old.c_str());
        logf("pending update: installed %s", app);
    }
}

// ---------------------------------------------------------------- safety
// The module only touches real, installed games. Homebrew started "as a game" (hbmenu as an
// application, forwarders, launchers like homeNX, title takeover with R) is ignored completely:
// no live mode, no save probe, no capture, no scan on close.
static bool isRealGameId(u64 tid) {
    // base application ids: 0x01xxxxxxxxxxx000 with the low 13 bits clear (patches are +0x800,
    // add-ons +0x1000...). Forwarders use other prefixes (0x05...), hbmenu ends in ...3000.
    return (tid >> 56) == 0x01 && (tid & 0x1FFF) == 0;
}

// Unofficial ports run through an NSP forwarder (0x05... id, the program is hbloader) or keep their save on the SD card.
// They are accepted only when a definition names their "sd_save_dir": that is the allowlist.
static bool isSdPort(u64 tid) {
    if ((tid >> 56) != 0x05) return false;
    GameDef d;
    std::string src;
    return findDef(tid, d, src, logf) && !d.sdSaveDir.empty();
}

// Atmosphère extension pm:dmnt 65000 (AtmosphereGetProcessInfo): its override status says whether the
// application process is really hbloader (homebrew launched in place of / through a game).
static bool isHomebrewProcess(u64 pid) {
    struct { u64 program_id; u8 storage_id; u8 pad[7]; u64 keys_held; u64 flags; } out = {};
    Handle h = INVALID_HANDLE;
    Result rc = serviceDispatchInOut(pmdmntGetServiceSession(), 65000, pid, out,
        .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
        .out_handles = &h,
    );
    if (R_SUCCEEDED(rc) && h != INVALID_HANDLE) svcCloseHandle(h);   // never keep the process handle
    return R_SUCCEEDED(rc) && (out.flags & 1);                         // OverrideStatusFlag_Hbl
}

// Health check: usage of the "system" resource group (shared by every background module) read
// from our own resource limit, plus our own heap and open popup layers. Logged regularly; when a
// shared resource gets close to its limit the module goes into safe mode (no display layers, no
// save mounts, no probes) until it drops again, so it can never be the one that tips it over.
static const char* const RES_NAMES[5] = {"memory", "threads", "events", "transfer", "sessions"};
static Handle g_resLimit = INVALID_HANDLE;
static StackMark g_mainStack;                 // painted at start (stackmark.h)
static const size_t MAIN_STACK = 0x20000;     // main_thread_stack_size in sys-trophynx.json

static bool readUsage(s64 cur[5], s64 lim[5]) {
    if (g_resLimit == INVALID_HANDLE) {
        u64 h = 0;
        // InfoType_ResourceLimit takes INVALID_HANDLE (the kernel rejects any process handle, even the
        // pseudo-handle CUR_PROCESS_HANDLE, with InvalidHandle): it always means the current process.
        if (R_FAILED(svcGetInfo(&h, InfoType_ResourceLimit, INVALID_HANDLE, 0)) || h == 0) return false;
        g_resLimit = (Handle)h;   // kept for the whole run: one handle, opened once
    }
    for (int i = 0; i < 5; i++) {
        if (R_FAILED(svcGetResourceLimitCurrentValue(&cur[i], g_resLimit, (LimitableResource)i)) ||
            R_FAILED(svcGetResourceLimitLimitValue(&lim[i], g_resLimit, (LimitableResource)i))) return false;
    }
    return true;
}


// Returns true when the system is close to a limit (syslimits.h) on something the module's tasks use:
// sessions, events, transfer memory (popup layer: vi/nv; save reads: fs). Threads are logged but don't
// count: after start the module creates none (the popup thread exists from boot). Memory is checked by
// heapAcquire() right before each task that needs more of it.
// Shared memory: below SAFE_FREE_ON free the heavy work waits (live save reads, scans on close, new memory watches:
// save mounts, NAND reads and dmnt make other system modules allocate), back from SAFE_FREE_OFF. Low-memory mode
// (crash guard) asks for more room. Popups are not part of it: a card takes at most a 2 MB heap region (what the module held all the time before) and costs the
// system modules very little, so it only gives way in a real emergency (popup.cpp, POPUP_MIN_SYSTEM_FREE).
static const s64 SAFE_FREE_ON = 2 * 1024 * 1024, SAFE_FREE_OFF = 3 * 1024 * 1024;
static const s64 LOWMEM_FREE_ON = 6 * 1024 * 1024, LOWMEM_FREE_OFF = 7 * 1024 * 1024;
static bool g_lowMemMode = false;   // crash guard (guard.h)
static bool g_memTight = false;
static bool g_resTight = false;     // sessions / events / transfer memory near their limit: popups as toasts too
static bool g_sessionsTight = false;   // the sessions alone (syslimits.h: they come back later than they step back)
static bool g_forced = false;       // "Keep popups on" in the overlay (<data>/popups_force.flag): low memory alone limits nothing
// The notice when safe mode starts: which of the two it is (the overlay's switch only helps with low memory).
static const char* safeNotice() { return g_resTight ? "mod.uh.low_resources" : "mod.uh.safe_mode"; }
static long long g_freeKb = -1;     // shared system memory free at the last check

// <data>/overlay/module_status.json for the overlay (overlay_data.h): written when something in it changes.
static void writeStatus(bool limited) {
    static int last = -1;
    const int key = (limited ? 1 : 0) | (g_forced ? 2 : 0) | (g_resTight ? 4 : 0);
    if (key == last) return;
    ov::ModuleStatus st;
    st.limited = limited;
    st.forced = g_forced;
    st.lowResources = g_resTight;
    st.freeKb = g_freeKb;
    st.time = (uint64_t)time(NULL);
    st.version = MODULE_VERSION;
    const std::string dir = dataDir() + "/overlay", path = ov::moduleStatusPath(dataDir()), tmp = path + ".tmp";
    mkdir(dir.c_str(), 0777);
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    const std::string text = ov::moduleStatusJson(st);
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    remove(path.c_str());
    if (ok && rename(tmp.c_str(), path.c_str()) == 0) last = key;
}

static bool healthCheck(const char* why, bool log) {
    s64 cur[5] = {}, lim[5] = {};
    bool ok = readUsage(cur, lim);
    bool tight = false;
    std::string worst;
    if (ok && lim[0] > 0) {
        // The module's own heap region (a popup on screen, a save being read) is counted as free: it is only held for a
        // few seconds and given back right after. Counted as used, the popups shown when a game starts (up to 4 MB)
        // pushed the module into safe mode by themselves.
        HeapStats own;
        heapStats(own);
        const s64 freeMem = lim[0] - cur[0] + (s64)own.extraSize;
        g_freeKb = (long long)(freeMem >> 10);
        const s64 on = g_lowMemMode ? LOWMEM_FREE_ON : SAFE_FREE_ON, off = g_lowMemMode ? LOWMEM_FREE_OFF : SAFE_FREE_OFF;
        g_memTight = freeMem < (g_memTight ? off : on);
        if (g_memTight) {
            tight = true;
            char b[64];
            snprintf(b, sizeof(b), " memory (%lld KB free)", (long long)(freeMem >> 10));
            worst += b;
        }
    }
    if (ok) {
        const bool was = g_sessionsTight;
        g_sessionsTight = sessionsTight(cur[4], lim[4], was);
        g_resTight = false;
        for (int i = 1; i < 5; i++) {
            if (i == 4 ? g_sessionsTight : nearLimit(cur[i], lim[i])) {
                worst += std::string(" ") + RES_NAMES[i];
                if (i != 1) tight = g_resTight = true;   // 1 = threads: high, but the module never adds any
            }
        }
    }
    if (log) {
        HeapStats hs;
        heapStats(hs);
        char heapNote[256];
        snprintf(heapNote, sizeof(heapNote), "; fixed pool %u/%u KB (peak %u KB), heap region %u KB (%u KB used), grown by malloc %u, refused %u"
                 "; stacks used at most: main %u/%u KB, popup %u/%u KB",
                 (unsigned)(hs.fixedUsed >> 10), (unsigned)(hs.fixedSize >> 10), (unsigned)(hs.fixedPeak >> 10),
                 (unsigned)(hs.extraSize >> 10), (unsigned)(hs.extraUsed >> 10), hs.autoGrows, hs.growFails,
                 (unsigned)(stackUsed(g_mainStack) >> 10), (unsigned)(stackSize(g_mainStack) >> 10),
                 (unsigned)(stackUsed(popupStack()) >> 10), (unsigned)(stackSize(popupStack()) >> 10));
        if (!ok) logf("health (%s): resource limit unreadable; heap free %u KB, popup layers open %d%s", why,
                      (unsigned)(heapFree() >> 10), popupLayersOpen(), heapNote);
        else logf("health (%s): sessions %lld/%lld, events %lld/%lld, threads %lld/%lld, transfer %lld/%lld, memory %lld/%lld MB "
                  "(system group); heap %u KB, free %u KB, popup layers open %d%s%s%s", why,
                  (long long)cur[4], (long long)lim[4], (long long)cur[2], (long long)lim[2], (long long)cur[1], (long long)lim[1],
                  (long long)cur[3], (long long)lim[3], (long long)(cur[0] >> 20), (long long)(lim[0] >> 20),
                  (unsigned)(heapSize() >> 10), (unsigned)(heapFree() >> 10), popupLayersOpen(), heapNote, worst.empty() ? "" : " - high:", worst.c_str());
    }
    return tight;
}

// ---------------------------------------------------------------- main loop
// ---------------------------------------------------------------- start-up and main loop
// Start-up, before the module keeps any state: language, keys, services. false: the crash guard keeps the module off
// for this boot (it exits, and all of its memory goes back to the system).
static bool startModule(bool& dmnt) {
    mkdir(dataDir().c_str(), 0777);
    logf("sys-trophynx " MODULE_VERSION " started");
    // Crash guard, before anything else is opened: after a 2001-0132 (shared memory exhausted) the module does not run
    // at boot (it exits at once; the app starts it later) or stays off (guard.h).
    const guard::Mode guardMode = guard::atBoot(dataDir(), logf);
    if (guardMode == guard::Mode::Paused || guardMode == guard::Mode::Deferred) return false;   // all of its memory goes back to the system
    i18n::setBuiltinBundle((const char*)lang_json, lang_json_size);   // popup texts: the same language files as the app
    i18n::setUserDir(dataDir() + "/lang");
    langSync();
    logf("language: %s", i18n::current().c_str());
    g_lowMemMode = guardMode == guard::Mode::LowMemory;
    heapSetLowMemory(g_lowMemMode);
    if (g_lowMemMode) logf("LOW-MEMORY MODE: the heap region grows to 2 MB at most (popups and saves), no memory watches; "
                           "live save and scans on close only with %lld MB free", (long long)(LOWMEM_FREE_ON >> 20));
    // passwords of encrypted saves (keys/<key_file>, written by the app the first time it finds one): without this,
    // encrypted saves (Easy Save 3, THEATRHYTHM) were only read by the app, never live
    setSaveKeyDir(dataDir() + "/keys");
    // no key file yet: the module (full file system access) reads the password from the installed game
    // itself when the game closes, even where the app is refused, or from a dump in keys/ or sdmc:/nxdumptool
    setSaveKeySearchDirs({dataDir() + "/keys", TNX_SD TNX_NXDUMPTOOL_DIR});
    setSaveKeyGameReader(openGameFile);
    heapSetLog(logf);
    finishPendingAppUpdate();
    popupStart(logf);
    hookport::start(logf);   // TrophyScout hooks report their unlocks here (the memory rules stay the fallback)
    Result rc;
    if (R_FAILED(rc = pmdmntInitialize())) logf("ERROR pmdmnt init 0x%X", rc);
    if (R_FAILED(rc = pminfoInitialize())) logf("ERROR pminfo init 0x%X", rc);
    if (R_FAILED(rc = accountInitialize(AccountServiceType_Administrator))) logf("ERROR account init 0x%X", rc);
    dmnt = R_SUCCEEDED(rc = dmntchtInitialize());
    playlogInit(logf);
    if (!dmnt) logf("ERROR dmnt:cht init 0x%X (is Atmosphere's dmnt enabled?)", rc);
    return true;
}

// Breath of the Wild's flag list (about a thousand hashes, their lookup tables and the achievement texts) is only
// in memory while BotW runs: it used to be loaded at boot and kept for good, whatever game was played.
struct BotwLive {
    std::string gameName = "Breath of the Wild";
    std::vector<LiveAch> achs;
    FlagScanner scanner;
};

// Everything the main loop keeps from one tick to the next (a tick a second), and what it does at each tick.
struct LiveModule {
    explicit LiveModule(bool dmntOk) : dmnt(dmntOk) {
        // at start only sessions / events / transfer memory count at once; low memory has to last (main loop)
        struct stat forceSt;
        g_forced = stat(ov::popupsForcePath(dataDir()).c_str(), &forceSt) == 0;
        if (g_forced) logf("popups kept on (overlay): low memory alone does not limit them");
        safe = healthCheck("start", true) && g_resTight;
        if (safe) { popupNotice(safeNotice()); safeNoticed = true; }
        popupSetSafeMode(g_resTight);
        writeStatus(safe);
        lastHealth = (u64)time(NULL);
        // Quiet window: nothing that makes the system modules allocate (popup layer, save mount, NAND read) during the
        // first 30 s after boot, nor in the first seconds of a game launch: that's when they need their memory.
        quietUntil = lastHealth + 30;
        snprintf(prefix, sizeof(prefix), "%016llX/", (unsigned long long)BOTW_ID);
    }

    // One tick a second until the console turns off.
    void run() {
        while (true) {
            svcSleepThread(1000000000ULL);
            heapTrim();   // heap region memory a finished task (or a full fixed pool) left behind goes back
            u64 now = (u64)time(NULL);
            popupWatchdog();
            u64 pid = 0;
            bool running = R_SUCCEEDED(pmdmntGetApplicationProcessId(&pid)) && pid != 0;
            healthTick(now);
            forceFlagTick(now);
            writeStatus(safe);
            if (quietUntil > now + 120) quietUntil = now;   // clock set back: don't wait for hours
            const bool quiet = now < quietUntil;
            popupSetHold(quiet);
            if (!quiet) scriptTick(now);
            if (closeScanTick(now, quiet)) continue;
            if (!running) { hookTick(now); gameGone(now); continue; }
            if (pid != curPid) gameStarted(pid, now);
            hookTick(now);
            // Live save (every game with a save reader): reads the save image each time the game saves.
            // Paused in safe mode: each look opens the raw NAND storage (an fs session) and reads the save in our heap.
            // Safe mode from low memory only: the live save still looks at SD folder ports (light). Other resources tight: nothing.
            if (!safe || !g_resTight) liveSaveTick(now, popupIdle() && !closedTid && !quiet, logf, safe);
            playlogTick(now);   // play time / launches: popups while playing (every minute)
            if (memMode) { memoryTick(pid, now); continue; }
            if (!watching) continue;

            // 1) find the flag objects (after the game has had time to boot), retry until found
            if (!ready && !botwFindFlags(pid, now)) continue;

            // 2) every 3 s: read values, unlock what is met
            botwEvaluate(now);
        }
    }

    // health: every 30 min in the log, checked every 10 s (safe mode on/off)
    void healthTick(u64 now) {
        if (now - lastHealth >= 10 || now < lastHealth) {
            static int checks = 0;
            bool log = (++checks % 180) == 0;
            lastHealth = now;
            langSync();   // the player may have changed it in the app
            bool s = healthCheck("periodic", log);
            popupSetSafeMode(g_resTight);
            // Low memory only counts once it lasts (3 checks in a row, ~30 s): a game that is starting takes a lot for a
            // few seconds, then gives some back. Sessions / events / transfer memory near their limit count at once.
            static int memTightChecks = 0;
            memTightChecks = g_memTight ? memTightChecks + 1 : 0;
            if (s && !safe && !g_resTight && memTightChecks < 3) s = false;
            if (s && g_forced && !g_resTight) s = false;   // kept on from the overlay: only low resources still count
            if (s != safe) {
                safe = s;
                healthCheck(safe ? "safe mode on" : "safe mode off", true);
                logf(safe ? "SAFE MODE: system resources low - no popup layers, scans, live save or new memory watches until it recovers"
                          : "safe mode off: system resources back to normal");
                if (safe && !safeNoticed) { popupNotice(safeNotice()); safeNoticed = true; }
            }
        }
    }

    // "Keep popups on" in the overlay: the flag file is looked at every 2 s
    void forceFlagTick(u64 now) {
        if (now - lastForceCheck >= 2 || now < lastForceCheck) {
            lastForceCheck = now;
            struct stat fst;
            const bool f = stat(ov::popupsForcePath(dataDir()).c_str(), &fst) == 0;
            if (f != g_forced) {
                g_forced = f;
                logf(f ? "popups kept on (overlay): low memory no longer limits popups, live save, scans or memory watches; "
                         "sessions / events / transfer memory near their limit still do"
                       : "popups: back to automatic (overlay)");
                if (f && safe && !g_resTight) {
                    safe = false;
                    logf("safe mode off: overridden from the overlay");
                }
            }
        }
    }

    // Scan on close of the game that just closed. true: skipped for low resources (the tick ends there).
    bool closeScanTick(u64 now, bool quiet) {
        if (closedTid && now >= closedAt && popupIdle() && !quiet) {   // after any popup: its buffers share the heap
            // fresh reading: the game that just closed freed a lot. Kept on from the overlay: only low resources count
            if (healthCheck("before close scan", true) && (g_resTight || !g_forced)) {
                logf("close scan: %016llX skipped (system resources low)", (unsigned long long)closedTid);
                closedTid = 0;
                return true;
            }
            // 1) save capture (games the player records, see captures.h), 2) scan on close
            bool locked = false;
            heapTaskBegin("scan on close");   // (a popup waits for it: their memory never adds up)
            bool big = heapAcquire("scan on close");   // without it: files that don't fit are skipped (logged)
            if (!closedCaptured) {
                if (captureOnClose(closedTid, closedUid, closedMinutes, logf) == CAPSTEP_LOCKED) locked = true;
                else closedCaptured = true;
            }
            if (!locked) locked = closeScan(closedTid, closedUid, logf) == CS_LOCKED;
            if (big) heapRelease();
            heapTaskEnd();
            if (locked && ++closedTries < 4) closedAt = now + 5;   // save still in use: try again
            else { closedTid = 0; healthCheck("after close scan", true); }
        }
        return false;
    }

    // A script hook made for another version of its game can crash it: taken out as soon as the update is seen
    // (scripthook.h), at best before the game starts. Nothing is looked up without such a hook.
    void scriptTick(u64 now) {
        if (now < scriptAt && scriptAt - now <= 60) return;
        scriptAt = now + 20;
        for (const scripthook::Installed& s : scripthook::removeOutdated(TNX_SD, installedGameVersion)) {
            logf("script hook of %016llX taken out: the game was updated", (unsigned long long)s.tid);
            PopupRequest pr;
            pr.titleId = s.tid;
            pr.kind = POPUP_NOTICE;
            pr.achId = "stale-patch";
            pr.game = s.name;
            pr.title = TR("pop.stale_patch.title");
            pr.line = i18n::fmt("pop.stale_patch.line", {{"game", s.name}});
            popupEnqueue(pr);
        }
    }

    // No game running: the session that was running (if any) ends.
    void gameGone(u64 now) {
        if (curPid) {
            logf("game closed (pid %llu)", (unsigned long long)curPid);
            healthCheck("game closed", true);
            if (curReal) gameEnded(curTid, now);
            scriptAt = 0;
        }
        liveSaveStop();
        playlogStop();
        if (memMode) memTestClear(curTid);
        memMode = memReading = false;
        if (attached) dmntchtForceCloseCheatProcess();   // never leave dmnt pointing at a dead process
        ownDetach(); g_own = false;
        curPid = 0; curTid = 0; watching = ready = attached = false;
        botwFree();
        hookDef = GameDef(); hookDefTid = 0; hookDefOk = false;   // the list goes with the game
    }

    // A game started, or the running program changed.
    void gameStarted(u64 pid, u64 now) {
        u64 prog = 0;
        pminfoGetProgramId(&prog, pid);
        // collections (KINGDOM HEARTS HD 1.5+2.5): each game is its own program (…001, …002) of the
        // same application; its save, list and play time belong to the application id
        u64 tid = titleid::applicationId(prog);
        // launcher -> game inside the same collection: the session goes on, no scan on close
        // (the new program holds the save anyway)
        bool sameApp = curPid && curReal && tid == curTid;
        if (curPid) {
            logf("game changed (pid %llu -> %llu)%s", (unsigned long long)curPid, (unsigned long long)pid,
                 sameApp ? ", same application" : "");
            if (memMode) memTestClear(curTid);
            if (curReal && !sameApp) gameEnded(curTid, now);
        }
        curPid = pid;
        curTid = tid;
        diagnosed = false;
        if (!sameApp) startedAt = now;
        if (!sameApp && quietUntil < now + 15) quietUntil = now + 15;
        if (attached) { dmntchtForceCloseCheatProcess(); attached = false; }
        ownDetach(); g_own = false;
        bool hbl = isHomebrewProcess(pid);
        const bool port = isSdPort(tid);
        curReal = port || (isRealGameId(tid) && !hbl);
        if (curReal && gameOff(loadPrefs(dataDir()), tid)) { curReal = false; logf("game started: %016llX (off in Settings: ignored)", (unsigned long long)tid); }
        watching = curReal && (tid == BOTW_ID) && dmnt && botwLoad();
        if (!watching) botwFree();
        ready = false; attempts = 0; seenAt = now; lastScan = 0;
        if (prog != tid) logf("program %016llX = program %u of application %016llX", (unsigned long long)prog,
                              titleid::programIndex(prog), (unsigned long long)tid);
        logf("game started: %016llX%s", (unsigned long long)tid,
             watching ? " -> watching (live achievements)"
             : curReal ? (port ? " (port with an SD save folder)" : "") : hbl ? " (homebrew through this game: ignored)" : " (homebrew/forwarder: ignored)");
        healthCheck("game started", true);   // system group usage at each launch: where crashes happen
        memReading = false;
        // homebrew / forwarders: no memory rules, no live save (same as the scan on close); not in safe mode
        memMode = curReal && !watching && dmnt && !safe && !g_lowMemMode && memStart(tid, now);
        if (curReal) liveSaveStart(tid, now, logf);
        if (curReal) playlogStart(tid, now);
        else playlogStop();
    }

    // Direct reports from TrophyScout's hooks (hookport.h): the running game's achievement whose rule is that bit test
    // unlocks now, without waiting for (or needing) the memory rules' dmnt reads.
    GameDef hookDef;
    u64 hookDefTid = 0;
    bool hookDefOk = false;
    hookport::Stats hookSeen;   // what the port had seen at the last tick (the log says what changed)
    void hookTick(u64 now) {
        hookport::Report reps[16];
        const size_t n = hookport::drain(reps, 16);
        const hookport::Stats st = hookport::stats();
        if (st.sessions != hookSeen.sessions || st.messages != hookSeen.messages || st.errors != hookSeen.errors) {
            logf("hook port: %u connection(s), %u message(s), %u not a report, %u error(s) so far", st.sessions,
                 st.messages, st.ignored, st.errors);
            if (st.ignored != hookSeen.ignored) {
                const u32* w = st.lastIgnored;
                logf("hook port: last ignored message: %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",
                     w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
            }
            if (st.errors != hookSeen.errors) logf("hook port: last receive error 0x%X", st.lastError);
            hookSeen = st;
        }
        if (n) logf("hook port: %u report(s) (running pid %llu%s)", (unsigned)n, (unsigned long long)curPid,
                    curReal ? "" : ", not a game");
        if (!n || !curPid || !curReal) return;
        if (hookDefTid != curTid) {
            hookDefTid = curTid;
            hookDef = GameDef();
            std::string src;
            hookDefOk = findDef(curTid, hookDef, src, logf);
            if (!hookDefOk) logf("hook port: a report for %016llX, which has no list", (unsigned long long)curTid);
        }
        if (!hookDefOk) return;
        std::vector<const mem::MemRule*> rules;
        std::vector<const Achievement*> achs;
        std::vector<const mem::MemRule*> live;
        for (const Achievement& a : hookDef.achs) {
            liveMemRules(a, live);   // "any" rules: each memory rule is a match for the achievement
            for (const mem::MemRule* m : live) { rules.push_back(m); achs.push_back(&a); }
        }
        if (user.empty()) user = userKey();
        if (user.empty()) { logf("hook port: no user to save the unlock for"); return; }
        char pre[24];
        snprintf(pre, sizeof(pre), "%016llX/", (unsigned long long)curTid);
        std::map<std::string, uint64_t> store = loadStore(user, pre);
        bool changed = false;
        for (size_t i = 0; i < n; i++) {
            const hookport::Report& r = reps[i];
            logf("hook port: report main+%X mask 0x%X build %s from process %llu", r.offset, r.mask,
                 mem::buildHex(r.build).c_str(), (unsigned long long)r.pid);
            if (r.pid != curPid) {
                logf("hook port: report from process %llu, not the running game: ignored", (unsigned long long)r.pid);
                continue;
            }
            const std::string build = mem::buildHex(r.build);
            const int k = mem::hookMatch(rules, build, r.offset, r.mask);
            if (k < 0) {
                logf("hook port: no achievement for main+%X mask 0x%X in build %s", r.offset, r.mask, build.c_str());
                continue;
            }
            const Achievement* a = achs[(size_t)k];
            if (memMode) memWatch.setDone(a->id);
            if (store.count(pre + a->id)) continue;
            store[pre + a->id] = now;
            changed = true;
            logf("UNLOCKED %s (%s) [hook, reported by the game]", a->id.c_str(), a->name.c_str());
            PopupRequest pr;
            pr.titleId = curTid; pr.achId = a->id; pr.title = a->name; pr.desc = a->desc; pr.game = hookDef.name;
            localizeText(curTid, a->id, pr.title, pr.desc);
            pr.points = a->points; pr.tier = popupTierFor(a->tier.empty() ? nullptr : a->tier.c_str(), a->points);
            pr.hidden = a->hidden;
            popupEnqueue(pr);
        }
        if (changed) addToStore(user, store);
    }

    // TrophyScout's patch (exefs_patches/TrophyScout_<TID>/<build>.ips) made for another version of the running game
    // does nothing since the game was updated: say so once per game version (<data>/stale_patches.txt).
    void stalePatchCheck() {
        std::vector<std::string> files;
        for (const std::string& d : patchcheck::patchDirs(curTid))
            if (DIR* dir = opendir((TNX_SD + d).c_str())) {
                while (dirent* e = readdir(dir)) files.push_back(e->d_name);
                closedir(dir);
            }
        const patchcheck::State st = patchcheck::check(files, memBuild);
        if (st == patchcheck::State::None) return;
        const std::string path = dataDir() + "/stale_patches.txt";
        std::vector<uint8_t> raw;
        readFile(path, raw);
        const std::string list(raw.begin(), raw.end());
        if (st == patchcheck::State::Current) {
            const std::string out = patchcheck::update(list, curTid, memBuild, false);
            if (out != list) writeFile(path, out);
            return;
        }
        logf("patch: TrophyScout's patch for %016llX is for another version (running build %s): it does nothing now, "
             "make it again in TrophyScout", (unsigned long long)curTid, memBuild.c_str());
        if (patchcheck::warned(list, curTid, memBuild)) return;
        writeFile(path, patchcheck::update(list, curTid, memBuild, true));
        PopupRequest pr;
        pr.titleId = curTid;
        pr.kind = POPUP_NOTICE;
        pr.achId = "stale-patch";
        pr.game = memDef.name;
        pr.title = TR("pop.stale_patch.title");
        pr.line = i18n::fmt("pop.stale_patch.line", {{"game", memDef.name}});
        popupEnqueue(pr);
    }

    // Memory rules of the running game: attach, then read every second.
    void memoryTick(u64 pid, u64 now) {
        Result rc;
        // 1) attach (dmnt:cht, read-only) and learn the build ID and region bases
        if (!memReading) {
            if (now < memRetryAt) return;
            memRetryAt = now + 15;
            if (++memTries > 20) { memStop("dmnt never attached"); return; }
            bool had = false;
            dmntchtHasCheatProcess(&had);   // the player's cheats already opened it: share it, never close it
            if (!had) {
                if (R_FAILED(rc = dmntchtForceOpenCheatProcess())) {
                    dmntchtForceCloseCheatProcess();
                    svcSleepThread(2000000000ULL);
                    rc = dmntchtForceOpenCheatProcess();
                }
                if (R_FAILED(rc)) { logf("memory: attach failed 0x%X (try %d), again in 15 s", rc, memTries); return; }
                attached = true;
            }
            DmntCheatProcessMetadata md = {};
            if (R_FAILED(rc = dmntchtGetCheatProcessMetadata(&md)) || md.process_id != pid) {
                logf("memory: metadata 0x%X / not the running game, again in 15 s", rc);
                if (attached) { dmntchtForceCloseCheatProcess(); attached = false; }
                return;
            }
            memBuild = mem::buildHex(md.main_nso_build_id);
            memBases.main = md.main_nso_extents.base;
            memBases.heap = md.heap_extents.base;
            memBases.alias = md.alias_extents.base;
            if (!patchChecked) { patchChecked = true; stalePatchCheck(); }
            size_t cov = memWatch.coverage(memBuild);
            logf("memory: %s build %s%s: %u achievements have addresses for this version", memDef.name.c_str(),
                 memBuild.c_str(), had ? " (sharing the player's cheats)" : "", (unsigned)cov);
            if (!cov) {
                logf("memory: add this version under \"builds\" as \"%s\" to watch it", memBuild.c_str());
                memStop("no addresses for this version");
                memTestWrite(false, "no addresses for this version");   // the overlay shows which build to add
                return;
            }
            memReading = true;
            memTestWrite(true, nullptr);
            memFailRounds = 0;
        }
        // 2) every second: read, unlock what held 3 checks in a row
        const u64 gateTid = curTid;
        std::vector<std::string> got = memWatch.step(memBuild, memBases, memRead,
                                                     [gateTid](const std::string& id) { return saveGateOpen(gateTid, id); });
        if (!memLogged) {   // first values, for definition authors
            memLogged = true;
            for (const auto& kv : memWatch.lastValues()) logf("  %s = %g", kv.first.c_str(), kv.second);
        }
        // Progress for the Tesla overlay: when values changed, at most every 5 s (SD writes)
        if (memWatch.lastValues() != memWritten && (now - memWrittenAt >= 5 || now < memWrittenAt)) {
            std::string path = ov::livePath(dataDir(), curTid);
            std::vector<uint8_t> old;
            readFile(path, old);
            mkdir((dataDir() + "/overlay").c_str(), 0777);
            writeFile(path, ov::mergeLive(std::string(old.begin(), old.end()), memWatch.lastValues()));
            memWritten = memWatch.lastValues();
            memWrittenAt = now;
            memTestWrite(true, nullptr);
        }
        if (memWatch.lastReadFailed()) {
            if (++memFailRounds == 30) logf("memory: some reads keep failing (loading screen, or an address that is wrong for this version)");
            bool has = false;
            if (memFailRounds % 10 == 0 && (R_FAILED(dmntchtHasCheatProcess(&has)) || !has)) {
                logf("memory: dmnt lost the game, attaching again");
                attached = memReading = false;
                memRetryAt = now + 5;
            }
        } else memFailRounds = 0;
        if (!got.empty()) {
            if (user.empty()) user = userKey();
            if (!user.empty()) {
                char pre[24];
                snprintf(pre, sizeof(pre), "%016llX/", (unsigned long long)curTid);
                std::map<std::string, uint64_t> store = loadStore(user, pre);   // re-read: the app may have re-locked things
                bool changed = false;
                for (const std::string& id : got) {
                    const Achievement* a = nullptr;
                    for (const Achievement& x : memDef.achs) if (x.id == id) { a = &x; break; }
                    if (!a || store.count(pre + id)) continue;
                    store[pre + id] = now;
                    changed = true;
                    auto it = memWatch.lastValues().find(id);
                    const mem::MemRule* m = liveMemRule(*a);   // watched, so never null; its own rule or the hook's
                    const mem::Condition c0 = m && !m->all.empty() ? m->all[0] : mem::Condition();
                    logf("UNLOCKED %s (%s) value %g %s %g%s%s [memory%s%s]", id.c_str(), a->name.c_str(),
                         it == memWatch.lastValues().end() ? 0.0 : it->second, mem::cmpName(c0.cmp), c0.target,
                         c0.change != mem::Change::None ? " " : "", mem::changeName(c0.change),
                         m && m->all.size() > 1 ? ", all conditions" : "", m == &a->hookMem ? ", TrophyScout hook" :
                         a->rule.type == RuleType::Any ? ", any" : liveNeedsSave(*a, m) ? ", with its save rules" : "");
                    PopupRequest pr;
                    pr.titleId = curTid; pr.achId = id; pr.title = a->name; pr.desc = a->desc; pr.game = memDef.name;
                    localizeText(curTid, id, pr.title, pr.desc);
                    pr.points = a->points; pr.tier = popupTierFor(a->tier.empty() ? nullptr : a->tier.c_str(), a->points);
                    pr.hidden = a->hidden;
                    popupEnqueue(pr);
                }
                if (changed) addToStore(user, store);
            }
        }
        if (!memWatch.pending()) memStop("every live achievement is unlocked");
    }

    // Breath of the Wild, step 1: find the flag objects. false: not yet (the tick ends there).
    bool botwFindFlags(u64 pid, u64 now) {
        Result rc;
        // every 30 s for the first 20 tries, then every 2 min (never give up while the game runs)
        if (now - seenAt < 25 || (lastScan && now - lastScan < (attempts >= 20 ? 120u : 30u))) return false;
        lastScan = now;
        attempts++;
        if (g_own) rc = 0;   // already using our own debugger this session
        else if (R_FAILED(rc = dmntchtForceOpenCheatProcess())) {
            // 0x32C80D = dmnt "CheatNotAttached": reset dmnt's state and try once more right away
            dmntchtForceCloseCheatProcess();
            svcSleepThread(2000000000ULL);
            rc = dmntchtForceOpenCheatProcess();
        }
        if (R_FAILED(rc)) {
            logf("attach failed 0x%X (try %d)", rc, attempts);
            if (!diagnosed) { diagnosed = true; diagnoseAttach(pid, logf); }
            g_ownPid = pid;
            g_own = true;
            if (!ownAttach()) { g_own = false; return false; }
            ownDetach();
            logf("dmnt refused: reading the game with our own debugger (short pauses while reading)");
        }
        if (!g_own && !attached) logf("attached to the game (try %d)", attempts);
        if (!g_own) attached = true;
        DmntCheatProcessMetadata md = {};
        char bid[17] = "own-debugger";
        if (g_own) {
            std::vector<MemoryInfo> maps;
            if (!ownMemoryMap(maps, md.main_nso_extents.base, md.main_nso_extents.size)) { logf("own: memory map failed"); return false; }
        } else {
            if (R_FAILED(rc = dmntchtGetCheatProcessMetadata(&md))) { logf("metadata failed 0x%X", rc); return false; }
            if (md.title_id != BOTW_ID) { logf("attached to %016llX, not BotW", (unsigned long long)md.title_id); return false; }
            for (int i = 0; i < 8; i++) snprintf(bid + i * 2, 3, "%02X", md.main_nso_build_id[i]);
        }
        std::vector<MemRegion> regions;
        uint64_t total = 0;
        if (!collectHeap(regions, total)) { logf("no heap mappings found"); return false; }
        logf("scan #%d: build %s, %u heap regions, %llu MB", attempts, bid, (unsigned)regions.size(),
             (unsigned long long)(total >> 20));
        logf("main 0x%llX size 0x%llX", (unsigned long long)md.main_nso_extents.base, (unsigned long long)md.main_nso_extents.size);
        botw->scanner.setMainRange(md.main_nso_extents.base, md.main_nso_extents.size);
        u64 t0 = armGetSystemTick();
        ScanStats st = botw->scanner.scan(mem, regions, scanYield);
        ownDetach();
        u64 ms = armTicksToNs(armGetSystemTick() - t0) / 1000000;
        logf("scan #%d done: %llu ms, %llu MB read, %llu read errors", attempts, (unsigned long long)ms,
             (unsigned long long)(st.bytesScanned >> 20), (unsigned long long)st.readErrors);
        logf("found %u/%u flags (%u objects), %llu candidates, %llu rejected", st.hashesFound, st.hashesWanted,
             (unsigned)botw->scanner.hits().size(), (unsigned long long)st.candidates, (unsigned long long)st.rejected);
        // Anchors: flags that exist from the very start of every BotW game.
        bool anchors = botw->scanner.has(crc32str("IsGet_Obj_DRStone_Get")) && botw->scanner.has(crc32str("HiddenKorok_Number"));
        if (!anchors) { logf("anchor flags not found yet (game still loading?) - will retry"); return false; }
        ready = true;
        user = userKey();
        logf("ready. user %s", user.empty() ? "(unknown!)" : user.c_str());
        for (auto& a : botw->achs) {   // first values, for the log
            double v = 0; bool stale;
            if (a.kind == R_FLAG && botw->scanner.value(mem, a.hashes[0], v, stale)) logf("  %s = %g (target %g)", a.id.c_str(), v, a.target);
        }
        ownDetach();
        return true;
    }

    // Breath of the Wild, step 2: every 3 s, read the values and unlock what is met.
    void botwEvaluate(u64 now) {
        if (now - lastEval < 3) return;
        lastEval = now;
        if (user.empty()) { user = userKey(); if (user.empty()) return; }
        std::map<std::string, uint64_t> store = loadStore(user, prefix);   // re-read: the app may have re-locked things
        bool changed = false, anyStale = false;
        for (auto& a : botw->achs) {
            std::string key = prefix + a.id;
            if (store.count(key)) continue;
            double total = 0;
            bool foundAny = false;
            for (uint32_t h : a.hashes) {
                double v; bool stale;
                if (!botw->scanner.value(mem, h, v, stale)) { if (stale) anyStale = true; continue; }
                foundAny = true;
                bool hit = a.hasEquals ? ((uint32_t)v == a.equals) : (v != 0);
                if (a.kind == R_COUNT) total += hit ? 1 : 0;
                else if (a.kind == R_SUM) total += v;
                else { total = a.hasEquals ? (hit ? 1 : 0) : v; break; }
            }
            if (foundAny && total + 1e-9 >= a.target) {
                store[key] = now;
                changed = true;
                logf("UNLOCKED %s (%s) value %g >= %g", a.id.c_str(), a.name.c_str(), total, a.target);
                PopupRequest pr;
                pr.titleId = BOTW_ID; pr.achId = a.id; pr.title = a.name; pr.desc = a.desc;
                localizeText(BOTW_ID, a.id, pr.title, pr.desc);
                pr.game = botw->gameName; pr.points = a.points; pr.tier = a.tier;
                popupEnqueue(pr);
            }
        }
        ownDetach();   // own mode: all values of this round were read in one short pause
        if (changed) addToStore(user, store);
        if (anyStale) {
            logf("some flag objects moved/freed (save reload?) - rescanning");
            ready = false; attempts = 0; lastScan = 0; seenAt = now - 25;
        }
    }

    bool dmnt;
    std::unique_ptr<BotwLive> botw;
    bool botwLoad() {
            if (!botw) {
                botw.reset(new BotwLive);
                botw->achs = loadDefinition(botw->gameName);
                std::vector<uint32_t> wanted;
                for (auto& a : botw->achs) wanted.insert(wanted.end(), a.hashes.begin(), a.hashes.end());
                botw->scanner.setWanted(wanted);
                logf("loaded %u live achievements (%u flags) for %s", (unsigned)botw->achs.size(), (unsigned)wanted.size(),
                     botw->gameName.c_str());
            }
            return !botw->achs.empty();
    }
    void botwFree() { botw.reset(); }
    DmntReader mem;

    bool safe = false;
    bool safeNoticed = false;   // the Ultrahand notice "popups are limited" is shown once per run of the module
    u64 lastHealth = 0;
    u64 lastForceCheck = 0;
    u64 quietUntil = 0;
    bool curReal = false;

    u64 curPid = 0, curTid = 0;
    bool watching = false, ready = false;
    u64 seenAt = 0, lastScan = 0, lastEval = 0;
    int attempts = 0;
    bool attached = false, diagnosed = false;
    std::string user;
    // scan on close: the save of the game that just closed is read a few seconds later
    u64 closedTid = 0, closedAt = 0;
    int closedTries = 0, closedMinutes = 0;
    bool closedCaptured = false;
    AccountUid closedUid = {};
    u64 startedAt = 0;
    void gameEnded(u64 tid, u64 when) {
            if (!tid) return;
            AccountUid uid = {};
            if (lastUser(&uid).empty()) { logf("close scan: no user"); return; }
            closedTid = tid; closedUid = uid; closedAt = when + 3; closedTries = 0;
            closedMinutes = startedAt && when > startedAt ? (int)((when - startedAt + 30) / 60) : 0;
            closedCaptured = false;
    }
    char prefix[24];

    // ---- memory rules (any game with "type": "memory" achievements)
    GameDef memDef;                 // definition of the running game (memWatch points into its rules)
    u64 scriptAt = 0;               // next scriptTick
    bool patchChecked = false;      // stalePatchCheck ran for this game session
    mem::Watcher memWatch;
    mem::Bases memBases;
    std::string memBuild;
    bool memMode = false, memReading = false, memLogged = false;
    u64 memRetryAt = 0;
    int memTries = 0, memFailRounds = 0;
    std::map<std::string, double> memWritten;   // memory values last written for the overlay
    u64 memWrittenAt = 0;
    const mem::Reader memRead = [](uint64_t addr, void* out, size_t size) {
        return R_SUCCEEDED(dmntchtReadCheatProcessMemory(addr, out, size));
    };
    bool memStart(u64 tid, u64 now) {
            std::string src;
            memDef = GameDef();
            if (!findDef(tid, memDef, src, logf)) return false;
            std::vector<mem::Watcher::Item> items;
            std::vector<const mem::MemRule*> live;
            size_t liveAchs = 0;
            for (const Achievement& a : memDef.achs) {
                liveMemRules(a, live);   // own rule(s) ("any": each memory rule) and TrophyScout's hook
                for (const mem::MemRule* m : live) items.push_back({a.id, m, liveNeedsSave(a, m)});
                liveAchs += live.empty() ? 0 : 1;
            }
            if (items.empty()) return false;
            user = userKey();
            char pre[24];
            snprintf(pre, sizeof(pre), "%016llX/", (unsigned long long)tid);
            std::set<std::string> done;
            if (!user.empty())
                for (const auto& kv : loadStore(user, pre))
                    if (kv.first.compare(0, 17, pre) == 0) done.insert(kv.first.substr(17));
            memWatch.reset(items, done);
            memWritten.clear();
            memWrittenAt = 0;
            if (!memWatch.pending()) {
                logf("memory: %s - all %u live achievements already unlocked", memDef.name.c_str(), (unsigned)liveAchs);
                return false;
            }
            // Not during the game's first 20 s: attaching while Atmosphere sets the game up is what made
            // dmnt crash for HomeNX (their issue #43).
            memRetryAt = now + 20;
            memTries = memFailRounds = 0;
            memReading = memLogged = patchChecked = false;
            logf("memory: %s (%s) - %u live achievements, %u to go; attaching in 20 s", memDef.name.c_str(), src.c_str(),
                 (unsigned)liveAchs, (unsigned)memWatch.pending());
            return true;
    }
    // Live memory test for the Tesla overlay (<data>/overlay/<TID>.memtest.json): version, coverage and each value.
    void memTestWrite(bool reading, const char* note) {
            ov::MemTest t;
            t.titleId = curTid;
            t.build = memBuild;
            t.reading = reading;
            t.note = note ? note : "";
            for (const Achievement& a : memDef.achs) {
                const mem::MemRule* m = liveMemRule(a);
                if (!m || m->all.empty()) continue;
                t.total++;
                ov::MemTestItem i;
                i.id = a.id;
                const mem::Condition& c0 = m->all[0];
                i.cmp = c0.change != mem::Change::None ? mem::changeName(c0.change) : mem::cmpName(c0.cmp);
                i.target = c0.target;
                bool covered = m->covers(memBuild);
                if (covered) t.watched++;
                auto v = memWatch.lastValues().find(a.id);
                i.read = covered && v != memWatch.lastValues().end();
                i.value = i.read ? v->second : 0;
                i.holds = memWatch.lastHeld(a.id);
                i.done = memWatch.isDone(a.id);
                t.items.push_back(i);
            }
            mkdir((dataDir() + "/overlay").c_str(), 0777);
            writeFile(ov::memTestPath(dataDir(), curTid), ov::memTestJson(t));
    }
    void memTestClear(u64 tid) { if (tid) remove(ov::memTestPath(dataDir(), tid).c_str()); }
    void memStop(const char* why) {
            if (attached) dmntchtForceCloseCheatProcess();   // only when we opened it: never stop the player's cheats
            attached = memReading = memMode = false;
            logf("memory: stopped watching (%s)", why);
            memTestClear(curTid);
    }
};

int main(int, char**) {
    stackPaintHere(g_mainStack, MAIN_STACK);   // before anything deep runs: how much of the 128 KB is really used
    bool dmnt = false;
    if (!startModule(dmnt)) return 0;
    LiveModule live(dmnt);
    live.run();
    return 0;
}
