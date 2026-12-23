// A tiny Switch program whose port emptied its unlock(number, value), for tests/native_test.sh (step 8 of makeNative; built
// without exported symbols), as in The Lord of the Rings: War in the North.
//   EMPTIED_TABLE    a table of achievements with targets is still built: names, and a value counts from its target
//   EMPTIED_PLAIN    no table: only calls that pass -1 can count
//   EMPTIED_WORKS    the unlock does something, EMPTIED_LOG an emptied log(level, value) that never gets -1: no hook
#include <cstdio>
#include <switch.h>

struct Row {
    int number, spare, target, counted, more;
    char text[8], name[64];
};
Row g_rows[8];
int g_count;
volatile int g_sink;

__attribute__((noipa)) void add(int* table, const Row* row) {
    g_rows[(*table)++ & 7] = *row;
    g_sink += row->target;
}
#ifdef EMPTIED_WORKS
__attribute__((noipa)) void unlock(void*, int number, int value) { g_sink += number * value; }
#else
__attribute__((noipa, aligned(32))) void unlock(void*, int, int) {}
#endif

__attribute__((noipa)) void print(char* to, size_t size, const char* format, const char* text) { snprintf(to, size, format, text); }
#ifdef EMPTIED_TABLE
#define ROW(n, goal, id)                              \
    {                                                 \
        Row row = {};                                 \
        row.number = n;                               \
        row.target = goal;                            \
        print(row.name, sizeof(row.name), "%s", id);  \
        add(&g_count, &row);                          \
    }
__attribute__((noipa)) void build() {
    ROW(1, 0, "ACHIEVEMENT_REVIVE")
    ROW(2, 200, "ACHIEVEMENT_KILLS")
    ROW(3, 3, "ACHIEVEMENT_CRITICAL")
    ROW(4, 0, "ACHIEVEMENT_ALLIANCE")
    ROW(5, 25000, "ACHIEVEMENT_COINS")
    ROW(6, 0, "ACHIEVEMENT_STORY")
}
#else
void build() {}
#endif
#ifdef EMPTIED_LOG
#define OUTRIGHT 7
#else
#define OUTRIGHT -1
#endif

__attribute__((noipa)) void revive(void* p) { unlock(p, 1, OUTRIGHT); g_sink += 1; }
__attribute__((noipa)) void kill(void* p, int n) { unlock(p, 2, n); g_sink += 2; }
__attribute__((noipa)) void critical(void* p) { unlock(p, 3, OUTRIGHT); g_sink += 3; }
__attribute__((noipa)) void coins(void* p, int n) { unlock(p, 5, n); g_sink += 5; }

int main() {
    g_sink = static_cast<int>(armGetSystemTick());
    build();
    revive(const_cast<int*>(&g_sink));
    kill(const_cast<int*>(&g_sink), g_sink);
    critical(const_cast<int*>(&g_sink));
    coins(const_cast<int*>(&g_sink), g_sink);
    return g_sink + g_rows[g_sink & 7].name[g_sink & 63];
}
