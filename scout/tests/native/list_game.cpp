// A tiny Switch program for tests/native_test.sh: six ids passed as strings to one function, all from one place.
//   -DLIST_BUILD   one after the other at startup, as FEZ builds its achievement list: never an unlock
//   -DLIST_SWITCH  one of them, by number: an unlock
//   -DLIST_IFS     each one when its condition is met: an unlock
#include <switch.h>
volatile int g_sink;
const char* volatile g_last;
const char* g_names[16];
int g_count;
__attribute__((noinline)) void ByName(const char* id) { g_last = id; g_names[g_count & 15] = id; g_sink ^= id[0]; }
__attribute__((noinline)) void Grow() { g_sink += 3; }
#if defined(LIST_BUILD)
__attribute__((noinline)) void All(int) {
#define ONE(id) ByName(id); if (g_sink & 1) ++g_count; else Grow();
#elif defined(LIST_SWITCH)
__attribute__((noinline)) void All(int n) {
#define ONE(id) if (n == __COUNTER__) { ByName(id); g_sink = __LINE__ * 7 + __COUNTER__; return; }   // different ends: not one shared call
#else
__attribute__((noinline)) void All(int) {
#define ONE(id) if (g_sink & (1 << __COUNTER__)) ByName(id);
#endif
    ONE("ACH_ONE") ONE("ACH_TWO") ONE("ACH_THREE") ONE("ACH_FOUR") ONE("ACH_FIVE") ONE("ACH_SIX")
    g_sink += 1;
}
int main() {
    All(g_sink);
    return g_sink;
}
