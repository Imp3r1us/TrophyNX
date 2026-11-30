// Crash guard: what the module does after the console stopped with error 2001-0132.
//
// 2001-0132 (result 0x10801, LimitReached) means the memory or resources that every background module shares ran
// out, and a system module died. TrophyNX can't tell whose fault it was, but it is one of the modules sharing that
// memory, so it steps back: Atmosphère writes each fatal error to sdmc:/atmosphere/fatal_reports/, and at boot the
// module looks for new 2001-0132 reports.
//   - first one: LOW-MEMORY mode for the next GUARD_LOW_BOOTS boots (the heap never grows: popups and saves in the
//     2 MB heap; no memory watches; live save and scans on close only with plenty of free memory);
//   - another one while in low-memory mode: the module PAUSES itself: it exits at every boot (its memory goes back
//     to the system) until <data>/module_paused.txt is deleted. The app shows why and does not restart it.
#pragma once
#include <string>

#define GUARD_LOW_BOOTS 10
#define GUARD_PAUSED_FILE "module_paused.txt"

namespace guard {
enum class Mode { Normal, LowMemory, Paused };
// Call first in main(). Reads <dataDir>/memory_guard.txt and the fatal reports, updates both files, logs what it does.
Mode atBoot(const std::string& dataDir, void (*logf)(const char*, ...));
}
