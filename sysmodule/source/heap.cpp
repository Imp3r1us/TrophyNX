// The module's memory, see heap.h.
//
// malloc & co. are replaced here (newlib's own are not linked): every allocation of the module, libnx and the C++
// library comes from one of two pools (pool_alloc.h):
//   A: a fixed array in .bss (HEAP_FIXED_SIZE), always tried first. .bss is committed in 4 KB pages, so the
//      module holds only this much while idle. The old heap had to be 2 MB: svcSetHeapSize works in 2 MB steps.
//   B: the process heap region (svcSetHeapSize), 0 while idle, taken in 2 MB steps when a task leases it (popup,
//      save read) or when A is full, and given back as soon as nothing is left in it.
#include "heap.h"
#include "pool_alloc.h"
#include "syslimits.h"
#include <switch.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <reent.h>

static const size_t GRANULE = 0x200000;              // svcSetHeapSize works in 2 MB steps
static const s64 MIN_FREE_AFTER = 6 * 1024 * 1024;   // past the first step: never leave less than this to the others
static const s64 MIN_FREE_FIRST = 1 * 1024 * 1024;   // first step (what the module always held before): this much
static const size_t AUTO_GROW_MAX = 0x4000000;       // A full and no lease: B grows by itself up to this (64 MB)

alignas(0x1000) static char g_fixed[HEAP_FIXED_SIZE];
static pool::Pool g_a, g_b;   // plain structs: set up in __libnx_initheap, before any constructor runs
static char* g_bBase;         // start of the heap region (svcSetHeapSize gives it)
static Mutex g_alloc;         // around every pool call (zero = unlocked)
static bool g_ready;
static unsigned g_autoGrows, g_growFails;
static size_t g_taskPeak;     // most bytes used (both pools) since the current task began (heapTaskBegin)

extern "C" {
extern char* fake_heap_start;
extern char* fake_heap_end;

// libnx calls this before anything else (instead of its default heap).
void __libnx_initheap(void) {
    g_a.init(g_fixed, sizeof(g_fixed));
    g_b.init(nullptr, 0);
    g_ready = true;
    fake_heap_start = fake_heap_end = nullptr;   // newlib's sbrk: unused, malloc is below
}
}

// B to newLen bytes (a multiple of GRANULE); the caller holds g_alloc.
static bool setB(size_t newLen) {
    const size_t old = g_b.length();
    if (newLen == old) return true;
    if (newLen < old) g_b.shrink(newLen);   // shrinkable() said so: nothing used past newLen
    void* addr = nullptr;
    if (R_FAILED(svcSetHeapSize(&addr, newLen))) {
        if (newLen < old) g_b.grow(old);   // still mapped: undo
        return false;
    }
    if (newLen > old) {
        if (old == 0 || (char*)addr != g_bBase) g_b.init(addr, newLen);   // (the region never moves while in use)
        else g_b.grow(newLen);
        g_bBase = (char*)addr;
    }
    return true;
}

static size_t roundUp(size_t v, size_t a) { return (v + a - 1) / a * a; }

// Length B needs so that `bytes` (aligned to align) fit in its free block at the end.
static size_t bTarget(size_t bytes, size_t align) {
    size_t tail = g_b.tailFree();
    size_t want = bytes + (align > 16 ? align : 0) + 64;
    return roundUp(g_b.length() + (want > tail ? want - tail : 0) + (g_b.length() ? 0 : 32), GRANULE);
}

static void* allocLocked(size_t size, size_t align) {
    if (!g_ready) __libnx_initheap();
    void* p = g_a.alloc(size, align);
    if (!p) p = g_b.alloc(size, align);
    if (!p) {   // nothing fits: grow B rather than fail (a failed new aborts the module)
        size_t target = bTarget(size, align);
        if (target <= AUTO_GROW_MAX && setB(target)) {
            g_autoGrows++;
            p = g_b.alloc(size, align);
        } else g_growFails++;
    }
    const size_t used = g_a.used() + g_b.used();
    if (used > g_taskPeak) g_taskPeak = used;
    return p;
}

static void freeLocked(void* p) {
    if (g_a.owns(p)) g_a.free(p);
    else if (g_b.owns(p)) g_b.free(p);
}

static size_t usableLocked(void* p) {
    if (g_a.owns(p)) return g_a.usable(p);
    if (g_b.owns(p)) return g_b.usable(p);
    return 0;
}

extern "C" {
void* malloc(size_t size) {
    mutexLock(&g_alloc);
    void* p = allocLocked(size, 16);
    mutexUnlock(&g_alloc);
    if (!p) errno = ENOMEM;
    return p;
}

void free(void* p) {
    if (!p) return;
    mutexLock(&g_alloc);
    freeLocked(p);
    mutexUnlock(&g_alloc);
}

void* memalign(size_t align, size_t size) {
    if (align & (align - 1)) { errno = EINVAL; return nullptr; }
    mutexLock(&g_alloc);
    void* p = allocLocked(size, align);
    mutexUnlock(&g_alloc);
    if (!p) errno = ENOMEM;
    return p;
}

void* aligned_alloc(size_t align, size_t size) { return memalign(align, size); }

int posix_memalign(void** out, size_t align, size_t size) {
    if (align < sizeof(void*) || (align & (align - 1))) return EINVAL;
    void* p = memalign(align, size);
    if (!p) return ENOMEM;
    *out = p;
    return 0;
}

void* calloc(size_t n, size_t size) {
    if (size && n > (size_t)-1 / size) { errno = ENOMEM; return nullptr; }
    void* p = malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

void* realloc(void* p, size_t size) {
    if (!p) return malloc(size);
    if (!size) { free(p); return nullptr; }
    mutexLock(&g_alloc);
    size_t old = usableLocked(p);
    void* q = g_a.owns(p) ? g_a.resizeInPlace(p, size) : g_b.owns(p) ? g_b.resizeInPlace(p, size) : nullptr;
    if (!q) {
        q = allocLocked(size, 16);
        if (q) {
            memcpy(q, p, old < size ? old : size);
            freeLocked(p);
        }
    }
    mutexUnlock(&g_alloc);
    if (!q) errno = ENOMEM;
    return q;
}

void* valloc(size_t size) { return memalign(0x1000, size); }
void* pvalloc(size_t size) { return memalign(0x1000, roundUp(size, 0x1000)); }

size_t malloc_usable_size(void* p) {
    if (!p) return 0;
    mutexLock(&g_alloc);
    size_t n = usableLocked(p);
    mutexUnlock(&g_alloc);
    return n;
}

// newlib's own code calls the reentrant names
void* _malloc_r(struct _reent*, size_t size) { return malloc(size); }
void _free_r(struct _reent*, void* p) { free(p); }
void* _calloc_r(struct _reent*, size_t n, size_t size) { return calloc(n, size); }
void* _realloc_r(struct _reent*, void* p, size_t size) { return realloc(p, size); }
void* _memalign_r(struct _reent*, size_t align, size_t size) { return memalign(align, size); }
void* _valloc_r(struct _reent*, size_t size) { return valloc(size); }
void* _pvalloc_r(struct _reent*, size_t size) { return pvalloc(size); }
size_t _malloc_usable_size_r(struct _reent*, void* p) { return malloc_usable_size(p); }
}

// ---------------------------------------------------------------- leases
// Lock order: g_mtx, then g_alloc. Logs (which allocate) only once both are released.
static Mutex g_mtx;
static int g_leases = 0;
static bool g_reserved = false;
static void (*g_log)(const char*, ...) = nullptr;
static bool g_lowMem = false;

void heapSetLowMemory(bool on) { g_lowMem = on; }
void heapSetLog(void (*logFn)(const char*, ...)) { g_log = logFn; }

size_t heapSize() {
    mutexLock(&g_alloc);
    size_t n = g_a.length() + g_b.length();
    mutexUnlock(&g_alloc);
    return n;
}

size_t heapFree() {
    mutexLock(&g_alloc);
    size_t n = g_a.freeBytes() + g_b.freeBytes();
    mutexUnlock(&g_alloc);
    return n;
}

void heapStats(HeapStats& s) {
    mutexLock(&g_alloc);
    s.fixedSize = g_a.length();
    s.fixedUsed = g_a.used();
    s.fixedPeak = g_a.peak();
    s.extraSize = g_b.length();
    s.extraUsed = g_b.used();
    s.autoGrows = g_autoGrows;
    s.growFails = g_growFails;
    mutexUnlock(&g_alloc);
}

// What the shared system group uses of one resource, and its limit (InfoType_ResourceLimit only takes INVALID_HANDLE).
static bool systemUsage(LimitableResource what, s64& cur, s64& lim) {
    u64 h = 0;
    if (R_FAILED(svcGetInfo(&h, InfoType_ResourceLimit, INVALID_HANDLE, 0)) || h == 0) return false;
    bool ok = R_SUCCEEDED(svcGetResourceLimitCurrentValue(&cur, (Handle)h, what)) &&
              R_SUCCEEDED(svcGetResourceLimitLimitValue(&lim, (Handle)h, what));
    svcCloseHandle((Handle)h);
    return ok;
}

static bool systemFree(s64& freeBytes) {
    s64 cur = 0, lim = 0;
    const bool ok = systemUsage(LimitableResource_Memory, cur, lim);
    freeBytes = lim - cur;
    return ok;
}

bool heapSystemSessions(long long& used, long long& limit) {
    s64 cur = 0, lim = 0;
    if (!systemUsage(LimitableResource_Sessions, cur, lim)) return false;
    used = cur;
    limit = lim;
    return true;
}

bool heapSystemFree(long long& freeBytes) {
    s64 f = 0;
    if (!systemFree(f)) return false;
    freeBytes = f;
    return true;
}

// Grows B to `target` if the rules allow it (else false and why in err). The first step (B up to HEAP_STEP_SIZE: the
// 2 MB the module always held before) only needs MIN_FREE_FIRST left to the others, in every mode; past it,
// MIN_FREE_AFTER and not in low-memory mode. The caller holds g_mtx.
static bool growB(size_t target, char* err, size_t errSize) {
    mutexLock(&g_alloc);
    size_t cur = g_b.length();
    mutexUnlock(&g_alloc);
    if (target <= cur) return true;
    const bool first = target <= HEAP_STEP_SIZE;
    if (!first && g_lowMem) {
        snprintf(err, errSize, "low-memory mode: the heap grows to %u KB at most", (unsigned)(HEAP_STEP_SIZE >> 10));
        return false;
    }
    if (target > HEAP_MAX_SIZE) {
        snprintf(err, errSize, "more than the %u KB limit", (unsigned)(HEAP_MAX_SIZE >> 10));
        return false;
    }
    s64 sysFree = 0;
    const s64 spare = first ? MIN_FREE_FIRST : MIN_FREE_AFTER;
    const s64 grow = (s64)(target - cur);
    if (systemFree(sysFree) && sysFree - grow < spare) {
        snprintf(err, errSize, "system memory too low (%lld KB free, needs %lld KB + %lld KB spare)", (long long)(sysFree >> 10),
                 (long long)(grow >> 10), (long long)(spare >> 10));
        return false;
    }
    mutexLock(&g_alloc);
    bool ok = setB(target);
    mutexUnlock(&g_alloc);
    if (!ok) snprintf(err, errSize, "svcSetHeapSize refused %u KB", (unsigned)(target >> 10));
    return ok;
}

bool heapAcquire(const char* why, size_t want) {
    mutexLock(&g_mtx);
    if (g_leases > 0) { g_leases++; mutexUnlock(&g_mtx); return true; }
    char err[160] = "", err2[160] = "";
    bool ok = (want > HEAP_STEP_SIZE && growB(HEAP_BIG_SIZE, err, sizeof(err))) || growB(HEAP_STEP_SIZE, err2, sizeof(err2));
    if (ok) g_leases++;
    mutexUnlock(&g_mtx);
    if (!ok && g_log) g_log("memory: %s in the %u KB fixed pool only - %s", why, (unsigned)(HEAP_FIXED_SIZE >> 10), err2);
    return ok;
}

bool heapReserve(size_t freeBytes, const char* why) {
    mutexLock(&g_mtx);
    mutexLock(&g_alloc);
    const bool fits = g_a.largestFree() >= freeBytes || g_b.largestFree() >= freeBytes;
    const size_t target = fits ? 0 : bTarget(freeBytes, 16);
    mutexUnlock(&g_alloc);
    if (fits) { mutexUnlock(&g_mtx); return true; }
    char err[160] = "";
    bool ok = growB(target, err, sizeof(err));
    if (ok && !g_reserved) { g_reserved = true; g_leases++; }
    mutexUnlock(&g_mtx);
    if (g_log) {
        if (ok) g_log("memory: heap at %u KB for %s (%u KB needed free)", (unsigned)(target >> 10), why, (unsigned)(freeBytes >> 10));
        else g_log("memory: %s needs %u KB free - %s", why, (unsigned)(freeBytes >> 10), err);
    }
    return ok;
}

void heapUnreserve() {
    mutexLock(&g_mtx);
    bool had = g_reserved;
    g_reserved = false;
    mutexUnlock(&g_mtx);
    if (had) heapRelease();
}

void heapRelease() {
    mutexLock(&g_mtx);
    if (g_leases > 0) g_leases--;
    mutexUnlock(&g_mtx);
    heapTrim();
}

void heapTrim() {
    mutexLock(&g_mtx);
    if (g_leases > 0) { mutexUnlock(&g_mtx); return; }
    mutexLock(&g_alloc);
    const size_t before = g_b.length();
    const size_t to = g_b.shrinkable(GRANULE);
    const bool ok = to >= before || setB(to);
    const size_t now = g_b.length(), used = g_b.used();
    mutexUnlock(&g_alloc);
    mutexUnlock(&g_mtx);
    // logged when its size changes and something stays: memory kept by a block that outlived its task
    static size_t lastLogged = 0;
    if (g_log && now != lastLogged) {
        if (now) g_log("memory: extra heap stays at %u KB (%u KB still in use in it%s)", (unsigned)(now >> 10), (unsigned)(used >> 10),
                       ok ? "" : ", svcSetHeapSize refused to shrink it");
        else g_log("memory: extra heap given back");
    }
    lastLogged = now;
}

// ---------------------------------------------------------------- heavy tasks
static RMutex g_task;   // zero = unlocked
static const char* g_taskName = nullptr;
static size_t g_taskStart = 0;
static int g_taskDepth = 0;

static SessionMeter g_sessions;   // of the current task: only touched by the thread that holds g_task

void heapTaskSample() {
    long long used, limit;
    if (heapSystemSessions(used, limit)) g_sessions.sample(used);
}

void heapTaskBegin(const char* name) {
    rmutexLock(&g_task);
    if (g_taskDepth++ > 0) return;   // nested (same thread): one task
    mutexLock(&g_alloc);
    g_taskStart = g_taskPeak = g_a.used() + g_b.used();
    mutexUnlock(&g_alloc);
    g_taskName = name;
    long long used, limit;
    g_sessions = SessionMeter();
    if (heapSystemSessions(used, limit)) g_sessions.begin(used, limit);
}

void heapTaskEnd() {
    if (--g_taskDepth > 0) { rmutexUnlock(&g_task); return; }
    mutexLock(&g_alloc);
    const size_t peak = g_taskPeak, now = g_a.used() + g_b.used(), region = g_b.length();
    mutexUnlock(&g_alloc);
    const char* name = g_taskName;
    heapTaskSample();
    const SessionMeter ses = g_sessions;
    g_taskName = nullptr;
    rmutexUnlock(&g_task);
    if (g_log && name)
        g_log("memory: %s used %u KB at most (peak %u KB in all, %u KB left after it; heap region %u KB)", name,
              (unsigned)((peak - g_taskStart) >> 10), (unsigned)(peak >> 10), (unsigned)(now >> 10), (unsigned)(region >> 10));
    if (g_log && name && ses.limit > 0)
        g_log("sessions: %s: %lld more at most (all modules together), %lld of %lld left then", name, ses.more(), ses.left(), ses.limit);
}
