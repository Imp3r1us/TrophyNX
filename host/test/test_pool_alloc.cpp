// The live module's allocator (sysmodule/source/pool_alloc.cpp): random allocations, frees and resizes against a
// shadow copy of each block's contents, with the bookkeeping checked as it goes; growing and shrinking the pool
// like heap.cpp does with the heap region.
//   g++ -std=gnu++17 -Isysmodule/include host/test/test_pool_alloc.cpp sysmodule/source/pool_alloc.cpp
#include "pool_alloc.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); g_fail++; } } while (0)

struct Live { unsigned char* p; size_t n; unsigned char tag; };

static uint32_t g_rng = 12345;
static uint32_t rnd() { g_rng = g_rng * 1103515245u + 12345u; return g_rng >> 8; }

static bool intact(const Live& l) {
    for (size_t i = 0; i < l.n; i++) if (l.p[i] != (unsigned char)(l.tag + i)) return false;
    return true;
}
static void fill(Live& l) { for (size_t i = 0; i < l.n; i++) l.p[i] = (unsigned char)(l.tag + i); }

static void checkPool(const pool::Pool& p, const char* where) {
    const char* why = "";
    if (!p.check(&why)) { printf("FAIL %s: %s\n", where, why); g_fail++; exit(1); }
}

static size_t randomSize() {
    switch (rnd() % 10) {
    case 0: return rnd() % 200000;   // big (save buffers)
    case 1: case 2: return rnd() % 4096;
    default: return rnd() % 96;      // tree nodes, strings
    }
}

static void randomRun(pool::Pool& p, int ops, bool allowAligned) {
    std::vector<Live> live;
    const size_t before = p.used();   // blocks the caller holds
    for (int op = 0; op < ops; op++) {
        unsigned r = rnd() % 10;
        if (r < 5 || live.empty()) {
            Live l;
            l.n = randomSize();
            l.tag = (unsigned char)rnd();
            size_t align = (allowAligned && rnd() % 8 == 0) ? ((size_t)16 << (rnd() % 9)) : 16;
            l.p = (unsigned char*)p.alloc(l.n, align);
            if (!l.p) continue;
            CHECK(((uintptr_t)l.p % align) == 0, "alignment %zu", align);
            CHECK(p.usable(l.p) >= l.n, "usable size");
            fill(l);
            live.push_back(l);
        } else if (r < 8) {
            size_t i = rnd() % live.size();
            CHECK(intact(live[i]), "contents changed before free");
            p.free(live[i].p);
            live[i] = live.back();
            live.pop_back();
        } else {
            size_t i = rnd() % live.size();
            size_t n = randomSize();
            if (p.resizeInPlace(live[i].p, n)) {
                Live& l = live[i];
                size_t keep = n < l.n ? n : l.n;
                for (size_t k = 0; k < keep; k++) CHECK(l.p[k] == (unsigned char)(l.tag + k), "resize lost data");
                l.n = n;
                fill(l);
                CHECK(p.usable(l.p) >= n, "usable after resize");
            }
        }
        if (op % 97 == 0) checkPool(p, "random run");
    }
    for (Live& l : live) { CHECK(intact(l), "contents changed"); p.free(l.p); }
    checkPool(p, "after freeing everything");
    CHECK(p.used() == before, "blocks left behind after freeing everything");
}

int main() {
    const size_t MB = 1 << 20;
    void* raw = aligned_alloc(0x200000, 16 * MB);
    pool::Pool a;   // plain struct, like heap.cpp's (set up by init only)
    a.init(raw, 512 * 1024);
    checkPool(a, "init");
    CHECK(a.largestFree() == 512 * 1024 - 32, "largest free of a fresh pool: %zu", a.largestFree());

    randomRun(a, 60000, true);
    CHECK(a.largestFree() == 512 * 1024 - 32, "fragments left behind: %zu", a.largestFree());

    // the heap region: starts empty, grows in 2 MB steps, shrinks back
    pool::Pool b;
    b.init(raw, 0);
    CHECK(b.alloc(10, 16) == nullptr, "empty pool gave memory");
    CHECK(b.shrinkable(2 * MB) == 0, "empty pool shrinkable");
    b.init(raw, 2 * MB);
    void* big = b.alloc(3 * MB, 16);
    CHECK(big == nullptr, "3 MB from a 2 MB pool");
    void* x = b.alloc(1500 * 1024, 16);
    CHECK(x != nullptr, "1.5 MB from 2 MB");
    b.grow(4 * MB);
    checkPool(b, "grow");
    CHECK(b.tailFree() >= 2 * MB, "tail after grow: %zu", b.tailFree());
    big = b.alloc(2 * MB, 16);
    CHECK(big != nullptr, "2 MB after growing to 4 MB");
    CHECK(b.shrinkable(2 * MB) == 4 * MB, "used tail: no shrink");
    b.free(big);
    checkPool(b, "free big");
    CHECK(b.shrinkable(2 * MB) == 2 * MB, "shrink to 2 MB: %zu", b.shrinkable(2 * MB));
    b.shrink(b.shrinkable(2 * MB));
    checkPool(b, "shrink to 2 MB");
    CHECK(b.length() == 2 * MB, "length after shrink");
    // a small block pinned near the end keeps the pool from shrinking below it
    void* pin = b.alloc(100, 16);
    b.free(x);
    CHECK(b.shrinkable(2 * MB) == 2 * MB, "pinned: %zu", b.shrinkable(2 * MB));
    b.free(pin);
    CHECK(b.shrinkable(2 * MB) == 0, "all free: back to 0");
    b.shrink(0);
    checkPool(b, "shrink to 0");
    CHECK(b.length() == 0 && b.alloc(1, 16) == nullptr, "pool gone");

    // grow / shrink in the middle of random use
    b.init(raw, 2 * MB);
    for (int round = 0; round < 20; round++) {
        std::vector<void*> keep;
        for (int i = 0; i < 200; i++) if (void* q = b.alloc(rnd() % 3000, 16)) keep.push_back(q);
        if (b.length() < 16 * MB) b.grow(b.length() + 2 * MB);
        checkPool(b, "grow mid-use");
        randomRun(b, 3000, true);
        for (void* q : keep) b.free(q);
        b.shrink(b.shrinkable(2 * MB));
        checkPool(b, "shrink mid-use");
        if (b.length() == 0) b.init(raw, 2 * MB);
    }

    // shrink where the free tail would be smaller than a block: keeps one more step
    b.init(raw, 4 * MB);
    void* fill1 = b.alloc(2 * MB - 16 - 16 - 16, 16);   // ends 16 bytes short of 2 MB
    CHECK(fill1 != nullptr, "fill");
    size_t s = b.shrinkable(2 * MB);
    CHECK(s == 4 * MB || s == 2 * MB, "odd shrink %zu", s);
    b.shrink(s);
    checkPool(b, "shrink with a small tail");
    b.free(fill1);

    // peak
    pool::Pool c;
    c.init(raw, 256 * 1024);
    void* q1 = c.alloc(100000, 16);
    void* q2 = c.alloc(50000, 16);
    c.free(q1);
    c.free(q2);
    CHECK(c.peak() >= 150000 && c.used() == 0, "peak %zu used %zu", c.peak(), c.used());

    free(raw);
    if (g_fail) { printf("%d failure(s)\n", g_fail); return 1; }
    printf("pool_alloc: all tests passed\n");
    return 0;
}
