/// @file guard.h
/// Crash guard: what the module does after the console stopped with error 2001-0132.
///
/// 2001-0132 (result 0x10801, LimitReached) means the memory or resources that every background module shares ran
/// out, and a system module died. TrophyNX can't tell whose fault it was, but it is one of the modules sharing that
/// memory, so it steps back: Atmosphère writes each fatal error to sdmc:/atmosphere/fatal_reports/, and at boot the
/// module looks for new 2001-0132 reports.
///   - first one: for the next GUARD_LOW_BOOTS boots the module does NOT RUN AT BOOT: it exits at once (DEFERRED), before
///     it opens any service or thread, so the memory it holds goes back to the system while the home menu starts. The
///     TrophyNX app starts it later (it writes <data>/late_start.flag first): that late start runs in LOW-MEMORY mode
///     (the heap never grows: popups and saves in the 2 MB heap; no memory watches; live save and scans on close only
///     with plenty of free memory). Older versions ran in low-memory mode at boot and the console still stopped;
///   - another one after the module had run (a late start) in that period: the module PAUSES itself: it exits at every
///     boot until <data>/module_paused.txt is deleted. The app shows why and does not restart it. A crash in a boot
///     where the module did not run at all is not its doing: it stays deferred.
#pragma once
#include "tnx_paths.h"
#include <string>

#define GUARD_LOW_BOOTS 10
#define GUARD_PAUSED_FILE TNX_MODULE_PAUSED_FILE
#define GUARD_LATE_FILE TNX_LATE_START_FILE   ///< written by the app right before it starts the module (fresh for 5 minutes)

namespace guard {
enum class Mode { Normal, LowMemory, Deferred, Paused };   ///< Deferred and Paused: main() exits at once
/// Call first in main(). Reads <dataDir>/memory_guard.txt and the fatal reports, updates both files, logs what it does.
Mode atBoot(const std::string& dataDir, void (*logf)(const char*, ...));
}
