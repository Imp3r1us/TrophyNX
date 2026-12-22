// A tiny Switch program shaped like a stripped game whose unlock logs itself, for tests/native_test.sh (step 6 of
// makeNative; built without exported symbols). One variant per define:
//   LOG_UNLOCK  award(manager, port, number): returns at once (achievements off on Switch), checks number < 12, logs
//               "Achievement %d unlocked." on a path of its own. Expected: hooked with w2, 12 numbers.
//   LOG_DEAD    texts that look alike: a count, a failure, a port, a number read from memory, a function nothing
//               calls: nothing must be hooked.
#include <switch.h>

extern "C" {
volatile int g_sink;
const char* volatile g_text;
struct Manager {
    int current;
    bool on;
    unsigned char done[16];
};
Manager g_manager;
int g_level;

__attribute__((noipa)) void logLine(void* ctx, int level, const char* where, const char* format, ...) {
    g_text = format;
    g_sink += level + (ctx != nullptr) + (where != nullptr);
}
__attribute__((noipa)) void* logContext(int kind) { return kind ? &g_manager : nullptr; }
__attribute__((noipa)) int allUnlocked(Manager* m) { return m->done[0] && m->done[11]; }

#ifdef LOG_UNLOCK
__attribute__((noipa)) void award(Manager* m, unsigned port, unsigned number) {
    if (!m->on) return;
    void* ctx = logContext(static_cast<int>(port));
    if (port > 3) {
        logLine(ctx, 2, "award", "Trying to award achievements for guest on port %d\n", port);
        return;
    }
    if (number >= 12) return;
    if (m->done[number]) return;
    m->done[number] = 1;
    logLine(logContext(1), 0, "award", "Achievement %d unlocked.", number);
    if (allUnlocked(m)) logLine(ctx, 0, "award", "All achievements unlocked.");
    g_sink += static_cast<int>(port);
}
__attribute__((noipa)) void bossBeaten(int boss) { award(&g_manager, 0, static_cast<unsigned>(boss) - 1); }
#endif

#ifdef LOG_DEAD
__attribute__((noipa)) void count(int n) { logLine(nullptr, 0, "count", "%d achievements unlocked", n); }
__attribute__((noipa)) void failed(int n) { logLine(nullptr, 2, "failed", "Failed to unlock achievement %d", n); }
__attribute__((noipa)) void points(int n) { logLine(nullptr, 0, "points", "Awarded %d points for an achievement", n); }
__attribute__((noipa)) void stored(Manager* m) { logLine(m, 0, "stored", "Unlocked trophy %d", m->current); }
__attribute__((noipa, used, aligned(64))) void uncalled(int n) { logLine(nullptr, 0, "uncalled", "Trophy unlocked: %d", n); }
#endif
}

int main() {
    g_level = static_cast<int>(armGetSystemTick() & 15);
#ifdef LOG_UNLOCK
    bossBeaten(g_level);
    award(&g_manager, 1, 4);
#endif
#ifdef LOG_DEAD
    count(g_level);
    failed(g_level);
    points(g_level);
    stored(&g_manager);
#endif
    return g_sink;
}
