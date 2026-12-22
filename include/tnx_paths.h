/**
 * @file tnx_paths.h
 * @brief Where TrophyNX's files live, shared by the app, the live module (sysmodule/) and the Tesla overlay (overlay/).
 *
 * The three programs never talk to each other directly: they meet through these folders and files on the SD card
 * (the module reads the settings the app writes, the app reads the module's crash-guard state, the overlay reads
 * the unlocks...). Every such name is defined here once, so the three always agree.
 *
 * The names are macros, not constants, so they can be glued to other string literals at compile time:
 * `TNX_SD TNX_DATA_DIR "/startup_log.txt"` is one literal. Names without TNX_SD are relative to the SD card root;
 * that is what the in-app updater's manifest uses, and the host build puts its own root in front (platform_host.cpp).
 */
#pragma once
#include <cstdint>
#include <string>
#include <sys/stat.h>

/// Root of the SD card (the "sdmc" device of libnx).
#define TNX_SD "sdmc:/"

// ------------------------------------------------------------------------------------------------ our files

/// Data folder: settings, unlocks, logs, keys/, lists/, captures/... (`plat::dataDir()` in the app).
#define TNX_DATA_DIR "switch/TrophyNX"
/// The app, where the updater installs it and where the module looks for it.
#define TNX_APP_NRO "switch/TrophyNX.nro"
/// Data folder before the app was renamed. The app moves it to TNX_DATA_DIR when it starts; until then the module
/// and the overlay keep reading it (findDataDir()).
#define TNX_LEGACY_DATA_DIR "switch/SwitchAchievements"
/// The app before it was renamed: removed by the new app once it runs from TNX_APP_NRO.
#define TNX_LEGACY_NRO "switch/SwitchAchievements.nro"

// ------------------------------------------------------------------------------------------------ live module

/// Program id of the live module (sys-trophynx), as text: its folder in atmosphere/contents.
#define TNX_MODULE_ID "420000000000AC01"
#define TNX_MODULE_DIR "atmosphere/contents/" TNX_MODULE_ID
#define TNX_MODULE_EXEFS TNX_MODULE_DIR "/exefs.nsp"
/// Present = Atmosphère (and Ultrahand's switch) start the module at boot. Without it the app never starts it.
#define TNX_MODULE_BOOT_FLAG TNX_MODULE_DIR "/flags/boot2.flag"

/// Files in the data folder that the module writes and the app reads, or the other way round
/// (crash guard: sysmodule/include/guard.h).
/// "low_boots N" while the module runs in low-memory mode after a 2001-0132 crash.
#define TNX_MEMORY_GUARD_FILE "memory_guard.txt"
/// The module turned itself off after a second crash: the app must not start it again.
#define TNX_MODULE_PAUSED_FILE "module_paused.txt"
/// Lists the app makes for unofficial ports from the files they write (include/ports.h): <FORWARDER TITLE ID>.json.
#define TNX_PORT_LISTS "ports"
/// Written by the app right before it starts the module: a late start, not a boot start (valid for 5 minutes).
#define TNX_LATE_START_FILE "late_start.flag"

// ------------------------------------------------------------------------------------------------ other tools' folders

/// nxdumptool's output: dumped game files, searched for save passwords (CLAUDE.md, "Encrypted saves").
#define TNX_NXDUMPTOOL_DIR "nxdumptool"
/// Scout's folder (the Scout tab, and the TrophyScout app it comes from): drafts/, hooks/, lists/, log.txt.
#define TNX_SCOUT_DIR "switch/TrophyScout"
/// Atmosphère's code patches: Scout's hooks are in TrophyScout_<TITLEID>/ (patchcheck.h).
#define TNX_EXEFS_PATCHES "atmosphere/exefs_patches"
/// Ultrahand overlay: its folder exists = installed; it shows the toasts written in notifications/.
#define TNX_ULTRAHAND_DIR "config/ultrahand"
/// Atmosphère's crash reports, read by the module's crash guard.
#define TNX_ATMOSPHERE_FATAL_REPORTS "atmosphere/fatal_reports"

// ------------------------------------------------------------------------------------------------ updates

/// GitHub repository of the releases and of the "builds" branch (in-app updater, achievement lists).
#define TNX_GITHUB_REPO "Imp3r1us/TrophyNX"

namespace tnx {

/// Program id of the live module, for pm / pmdmnt / pmshell.
inline constexpr uint64_t kModuleProgramId = 0x420000000000AC01ULL;

namespace detail {
constexpr uint64_t parseHex(const char* s, uint64_t v = 0) {
    return *s == 0 ? v
                   : parseHex(s + 1, v * 16 + (*s >= 'A' ? uint64_t(*s - 'A' + 10) : uint64_t(*s - '0')));
}
}  // namespace detail
static_assert(detail::parseHex(TNX_MODULE_ID) == kModuleProgramId, "TNX_MODULE_ID and kModuleProgramId must match");

/**
 * Data folder for the live module and the overlay: TNX_DATA_DIR, or the legacy folder when only that one exists
 * (the app has not run since the rename, so nothing was moved yet). Needs the SD card mounted.
 * The app itself always uses TNX_DATA_DIR: it does the move at start.
 */
inline std::string findDataDir() {
    static const char* const current = TNX_SD TNX_DATA_DIR;
    static const char* const legacy = TNX_SD TNX_LEGACY_DATA_DIR;
    struct stat st;
    if (stat(current, &st) == 0) return current;
    if (stat(legacy, &st) == 0) return legacy;
    return current;
}

}  // namespace tnx
