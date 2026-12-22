// A tiny Switch program shaped like a port that kept a store's achievement calls, for tests/native_test.sh:
//   STORE_EPIC   EOS_Achievements_UnlockAchievements imported from another module (Epic's SDK for Switch)
//   STORE_XBOX   an XblAchievementsUpdateAchievementAsync stub in main, with a progress
//   STORE_SONY   an exported sceNpTrophyUnlockTrophy stub
//   STORE_GOG    galaxy::api::IStats::SetAchievement, a stub
//   STORE_STEAM  the Steam flat API's stub, and one nothing calls
#include <switch.h>
volatile long g_sink;
extern "C" {
#ifdef STORE_EPIC
struct EOS_Achievements_UnlockAchievementsOptions {
    int ApiVersion;
    void* UserId;
    const char** AchievementIds;
    unsigned AchievementsCount;
};
void EOS_Achievements_UnlockAchievements(void* handle, const EOS_Achievements_UnlockAchievementsOptions* options, void* data, void* done);
#endif
#define STUB __attribute__((noipa, used))
STUB int XblAchievementsUpdateAchievementAsync(void* ctx, unsigned long xuid, const char* id, unsigned percent, void* async);
STUB int sceNpTrophyUnlockTrophy(int ctx, int handle, int id, int* platinum);
STUB bool SteamAPI_ISteamUserStats_SetAchievement(void* self, const char* name);
#ifdef STORE_XBOX
int XblAchievementsUpdateAchievementAsync(void* ctx, unsigned long xuid, const char* id, unsigned percent, void*) { g_sink += id[0] + percent + xuid + (ctx != 0); return 0; }
#endif
#ifdef STORE_SONY
int sceNpTrophyUnlockTrophy(int ctx, int handle, int id, int* platinum) { g_sink += ctx + handle + id; *platinum = -1; return 0; }
#endif
#if defined(STORE_STEAM) || defined(STORE_DEAD)
bool SteamAPI_ISteamUserStats_SetAchievement(void*, const char* name) { g_sink += name[0]; return true; }
#endif
}
#ifdef STORE_GOG
namespace galaxy { namespace api {
struct IStats { void SetAchievement(const char* name); };
STUB void IStats::SetAchievement(const char* name) { g_sink += name[0]; }
} }
galaxy::api::IStats g_stats;
#endif
const char* const volatile g_ids[3] = {"ACH_FIRST_STEP", "ACH_BOSS_DOWN", "ACH_ALL_DONE"};
__attribute__((noipa)) void reach(int stage) {   // the game's own function, without a telling name
#ifdef STORE_EPIC
    const char* id = g_ids[stage % 3];
    EOS_Achievements_UnlockAchievementsOptions o = {1, nullptr, &id, 1};
    EOS_Achievements_UnlockAchievements(nullptr, &o, nullptr, nullptr);
#endif
#ifdef STORE_XBOX
    static const char* const ids[3] = {"1", "2", "3"};
    if (XblAchievementsUpdateAchievementAsync(nullptr, 5, ids[stage % 3], stage * 50, nullptr) < 0) g_sink++;
#endif
#ifdef STORE_SONY
    int platinum;
    if (sceNpTrophyUnlockTrophy(1, 2, stage + 3, &platinum) < 0) g_sink++;
#endif
#ifdef STORE_GOG
    g_stats.SetAchievement(g_ids[stage % 3]);
#endif
#ifdef STORE_STEAM
    if (!SteamAPI_ISteamUserStats_SetAchievement(nullptr, g_ids[stage % 3])) g_sink++;
#endif
}
int main(int argc, char**) {
    reach(argc);
    return (int)g_sink;
}
