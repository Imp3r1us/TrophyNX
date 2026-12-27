/// @file heap.h
/// The module's memory, sized on demand.
///
/// Every background module shares one "system" memory group (~306 MB), and on a console with a few
/// sysmodules it can be almost full: when a game launches, Nintendo's own modules then fail with
/// 2001-0132 (LimitReached) and the console shuts down. So the module keeps very little while idle: a fixed
/// pool of HEAP_FIXED_SIZE (in .bss: definitions, logs, the popup thread). The heap region (svcSetHeapSize, 2 MB
/// steps) is 0 while idle; it is taken only while a popup is on screen or a save is read, when there is room for it,
/// then given back. heap.cpp replaces malloc: both pools serve every allocation, the fixed one first.
#pragma once
#include <cstddef>

#define HEAP_FIXED_SIZE 0x80000    ///< 512 KB in .bss, always held (idle use is about 220 KB)
#define HEAP_STEP_SIZE  0x200000   ///< first step of the heap region: what the module held all the time before
#define HEAP_BIG_SIZE   0x400000   ///< a popup or a scan on close, when the system has plenty of room
#define HEAP_MAX_SIZE   0x1000000  ///< 16 MB: most a save read may grow the heap region to (heapReserve)

/// Takes the heap region for `why` (HEAP_BIG_SIZE if the system has room, else HEAP_STEP_SIZE). False (logged): not
/// even the first step fits - the task then has the fixed pool only (popup: Ultrahand toast; scan on close: files
/// that don't fit are skipped). Nested/parallel leases (popup thread + main loop) are counted; each successful
/// acquire needs a release.
/// want: HEAP_BIG_SIZE (default) takes 4 MB when the system has room; HEAP_STEP_SIZE never more than the first 2 MB
/// step (a popup needs well under 1 MB since 0.31.0).
bool heapAcquire(const char* why, size_t want = HEAP_BIG_SIZE);
void heapRelease();
/// A save file that doesn't fit (any reader, any game): grows the heap region until `freeBytes` fit in one piece, up
/// to HEAP_MAX_SIZE and only while the system keeps its spare memory (up to HEAP_STEP_SIZE: a smaller spare, in every
/// mode). Holds one lease until heapUnreserve(), which the save readers call when they are done. False (logged).
bool heapReserve(size_t freeBytes, const char* why);
void heapUnreserve();
/// Gives back the free end of the heap region when no task holds it (also called by heapRelease). The main loop calls
/// it every second: when the fixed pool is full, malloc grows the region by itself rather than fail.
void heapTrim();
/// Low-memory mode (crash guard, guard.h): the heap region never grows past HEAP_STEP_SIZE.
void heapSetLowMemory(bool on);
/// Free bytes of the memory every background module shares (false if unreadable).
bool heapSystemFree(long long& freeBytes);
/// Fixed pool + heap region, and what malloc can still hand out in them (in pieces).
size_t heapSize();
size_t heapFree();
struct HeapStats {
    size_t fixedSize, fixedUsed, fixedPeak;   ///< the .bss pool
    size_t extraSize, extraUsed;              ///< the heap region
    unsigned autoGrows, growFails;            ///< malloc grew the region by itself / could not
};
void heapStats(HeapStats& s);
/// Logger for the heap (main.cpp's logf).
void heapSetLog(void (*logFn)(const char* fmt, ...));
/// One heavy task at a time (a popup on screen, a scan on close, a live save read): each waits for the one running, so
/// their memory never adds up. Nested calls on the same thread count as one task. heapTaskEnd logs how much memory the
/// task took at most ("memory: <name> used N KB at most ..."), and the system's sessions (syslimits.h, SessionMeter).
void heapTaskBegin(const char* name);
void heapTaskEnd();
/// Sessions of the system group in use, and their limit (false if unreadable).
bool heapSystemSessions(long long& used, long long& limit);
/// Counts the sessions now, for heapTaskEnd's line: called by the running task where it holds the most.
void heapTaskSample();
