// A tiny Switch program shaped like a native port, for tests/native_test.sh: an exported Achievements::Unlock(int)
// (called with constants, built with -DWITH_NUMBER), a PS4 port's trophy code (-DWITH_PS4: PS4Trophies::UnlockTrophy
// still called by the game over a stub, PS5Trophies::UnlockTrophy left in but called by nothing), the other
// platforms' C APIs (-DWITH_PLATFORMS, plus -DWITH_VARIABLE_ID: a plain C unlock whose id is a variable, after a call with
// constants; -DWITH_C_NUMBERS: called with constants. Epic EOS's options struct, Xbox's percentage call, a plain C
// unlock_achievement), and UnlockByName(const char*) called with the ids of tests/native/list.txt.
#include <switch.h>
volatile int g_sink;
const char* volatile g_last;
#ifdef WITH_NUMBER
struct Achievements {
    void Unlock(int id);
};
__attribute__((noinline)) void Achievements::Unlock(int id) { g_sink += id * 3 + 1; }
Achievements g_ach;
#endif
#ifdef WITH_PS4
struct PS4Trophies {
    void UnlockTrophy(int trophyId);
};
struct PS5Trophies {
    void UnlockTrophy(int trophyId);
};
__attribute__((noinline)) void PS4Trophies::UnlockTrophy(int trophyId) { g_sink += trophyId; }
__attribute__((noinline, used)) void PS5Trophies::UnlockTrophy(int trophyId) { g_sink -= trophyId; }
PS4Trophies g_ps4;
struct Progress {
    void Finish(int stage);
};
__attribute__((noinline)) void Progress::Finish(int stage) { g_ps4.UnlockTrophy(stage + 4); }
Progress g_progress;
#endif
#ifdef WITH_PLATFORMS
struct EosOptions { int api_version; void* user; const char** ids; unsigned count; };
extern "C" void EOS_Achievements_UnlockAchievements(void* handle, const EosOptions* options, void* data, void* cb);
extern "C" void XblAchievementsUpdateAchievementAsync(void* ctx, const char* scid, const char* id, int percent, void* block);
extern "C" void unlock_achievement(const char* id);
#endif
#if defined(WITH_VARIABLE_ID) || defined(WITH_C_NUMBERS)
extern "C" void set_volume(int channel, int level, int fade);
extern "C" void unlock_trophy_c(int id);
#endif
__attribute__((noinline)) void UnlockByName(const char* id) { g_last = id; g_sink ^= id[0]; }
__attribute__((noinline)) void ShowText(const char* s) { g_last = s; }
int main() {
#ifdef WITH_NUMBER
    g_ach.Unlock(2);
    g_ach.Unlock(7);
#endif
#ifdef WITH_PS4
    g_progress.Finish(1);
#endif
#ifdef WITH_PLATFORMS
    const char* eos_ids[] = {"ACH_FIRST_STEP", "ACH_BOSS_DOWN"};
    const EosOptions eos{1, nullptr, eos_ids, 2};
    EOS_Achievements_UnlockAchievements(nullptr, &eos, nullptr, nullptr);
    XblAchievementsUpdateAchievementAsync(nullptr, "scid", "ACH_ALL_DONE", 50, nullptr);
    XblAchievementsUpdateAchievementAsync(nullptr, "scid", "ACH_ALL_DONE", 100, nullptr);
    unlock_achievement("ACH_FIRST_STEP");
#endif
#ifdef WITH_VARIABLE_ID
    set_volume(1, 2, 100);
    unlock_trophy_c(g_sink);
    set_volume(3, 4, 50);
    unlock_trophy_c(g_sink);
#endif
#ifdef WITH_C_NUMBERS
    set_volume(1, 2, 100);
    unlock_trophy_c(7);
    set_volume(3, 4, 50);
    unlock_trophy_c(12);
#endif
    UnlockByName("ACH_FIRST_STEP");
    UnlockByName("ACH_BOSS_DOWN");
    UnlockByName("ACH_ALL_DONE");
    ShowText("Hello");
    return g_sink;
}

#ifdef WITH_PLATFORMS
// Defined after main: the finder's "who calls this" reads the nearest exported symbol before a call site.
extern "C" __attribute__((noinline)) void EOS_Achievements_UnlockAchievements(void*, const EosOptions* o, void*, void*) {
    g_sink += static_cast<int>(o->count) + o->ids[0][0];
}
extern "C" __attribute__((noinline)) void XblAchievementsUpdateAchievementAsync(void*, const char*, const char* id, int percent, void*) {
    g_last = id;
    g_sink += percent;
}
extern "C" __attribute__((noinline)) void unlock_achievement(const char* id) { g_last = id; g_sink ^= id[1]; }
#endif
#if defined(WITH_VARIABLE_ID) || defined(WITH_C_NUMBERS)
extern "C" __attribute__((noinline)) void set_volume(int channel, int level, int fade) { g_sink += channel * level + fade; }
extern "C" __attribute__((noinline)) void unlock_trophy_c(int id) { g_sink ^= id; }
#endif
