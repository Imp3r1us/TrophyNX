// A tiny Switch program for tests/native_test.sh: a game that keeps its own achievements (ownNumbers in hook.cpp; built
// without exported symbols). main builds the table of 12 names in code; Set(number, on) sets the saved entry.
//   -DOWN_SAVED    hooked at the store, named by the table; Give, called with "Whip" and "Shield", isn't the unlock
//   -DOWN_ORDER    the table is built in another order than the list: hooked, numbers without names
//   -DOWN_DATA     the table is data, in another order: its rows name the numbers
//   -DOWN_BITS     the achievements are bits of a saved word: hooked where bit <number> is set
//   -DOWN_NONE     main has no such table: not taken
//   -DOWN_COUNT    Set keeps a progress (any value), not true / false: not taken
//   -DOWN_ASK      the function called with every number only reads the entry: not taken
#include <switch.h>
struct Entry { char text[24]; int shown; };
Entry g_table[12];
u32 g_saved[64];
volatile int g_sink;
const char* volatile g_last;
__attribute__((noipa)) void Copy(char* to, const char* from) { while ((*to++ = *from++)) {} }
__attribute__((noipa)) u32* Saved() { return g_saved; }
__attribute__((noipa)) void Popup(int n) { g_sink += n; }
__attribute__((noipa)) void Give(const char* item) { g_last = item; g_sink ^= item[0]; }
#if defined(OWN_ASK)
__attribute__((noipa)) void Set(int n, bool) { if (Saved()[n + 3]) Popup(n); }
#elif defined(OWN_COUNT)
__attribute__((noipa)) void Set(int n, int value) { Saved()[n + 3] = static_cast<u32>(value); Popup(n); }
#elif defined(OWN_BITS)
__attribute__((noipa)) void Set(int n, u32 on) {
    if (!(on & 1)) return;
    Saved()[3 + n / 32] |= 1u << (n % 32);
    Popup(n);
}
#else
__attribute__((noipa)) void Set(int n, u32 on) {   // `on & 1`: how the games' compiler (clang) reads a bool
    const bool had = Saved()[n + 3] != 0;
    Saved()[n + 3] = on & 1;
    if ((on & 1) && !had) Popup(n);
}
#endif
#if defined(OWN_DATA)
struct Row { int points; const char* id; int more[2]; };
Row g_rows[12] = {{1, "Lopsided", {}}, {1, "Pawned", {}}, {1, "Whip", {}}, {1, "Shield", {}}, {1, "Victory", {}}, {1, "Hammer", {}},
                  {1, "Fishing", {}}, {1, "SpeedRun", {}}, {1, "Parasol", {}}, {1, "Minigame", {}}, {1, "Axe", {}}, {1, "Miniboss", {}}};
__attribute__((noipa)) void Build() { for (int k = 0; k < 12; ++k) Copy(g_table[k].text, g_rows[k].id); }
#elif defined(OWN_NONE)
__attribute__((noipa)) void Build() { Copy(g_table[0].text, "Victory"); Copy(g_table[1].text, "Axe"); }
#else
__attribute__((noipa)) void Build() {
#define NAME(k, id) Copy(g_table[k].text, id);
    NAME(0, "Victory") NAME(1, "Whip") NAME(2, "Shield") NAME(3, "Hammer")
#ifdef OWN_ORDER
    NAME(4, "Lopsided") NAME(5, "Fishing") NAME(6, "Pawned") NAME(7, "Parasol") NAME(8, "Minigame") NAME(9, "Axe") NAME(10, "Miniboss") NAME(11, "SpeedRun")
#else
    NAME(4, "Fishing") NAME(5, "Axe") NAME(6, "Miniboss") NAME(7, "SpeedRun") NAME(8, "Parasol") NAME(9, "Minigame") NAME(10, "Pawned") NAME(11, "Lopsided")
#endif
}
#endif
#define EVENT(k) __attribute__((noipa)) void Event##k() { if (g_sink & (1 << k)) Set(k, 1); g_sink += k * 3; }
EVENT(0) EVENT(1) EVENT(2) EVENT(3) EVENT(4) EVENT(5) EVENT(6) EVENT(7) EVENT(8) EVENT(9) EVENT(10) EVENT(11)
int main() {
    Build();
    Event0(); Event1(); Event2(); Event3(); Event4(); Event5(); Event6(); Event7(); Event8(); Event9(); Event10(); Event11();
    if (g_sink & 64) Give("Whip");
    if (g_sink & 128) Give("Shield");
    if (g_sink & 256) Give("Hammer");
    return g_sink + g_table[g_sink & 7].text[0];
}
