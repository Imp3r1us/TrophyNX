// A tiny Switch program shaped like an Unreal game (Hazelight's build: It Takes Two) that lists its functions with code
// instead of data, for tests/native_test.sh. UHT's parameter tables, the name pool and its inlined lookups are the
// real ones. One variant per define:
//   UE_CODE    UnlockAchievement(world, player, FName): hooked with x2, names read from the pool.
//   UE_DEAD    the same, emptied: it does nothing on Switch, nothing to hook.
//   UE_OBJECT  its third parameter is an object, not a name: nothing to hook.
#include <switch.h>

extern "C" {
volatile u64 g_sink;
struct Param { const char* name; const char* notify; u64 flags; u32 type, object_flags; u32 dim, offset; void* extra; };
struct FunctionParams {
    void *outer, *super;
    const char *name, *owner, *delegate;
    u64 size;
    const Param* const* params;
    u32 count, object_flags, flags, rpc;
};
struct Native { const void* type; u64 traits; const char* name; void* thunk; void* function; u64 pad[3]; };
struct Frame { u64* locals; void* object; };
struct Pool { u64 lock; u32 block, cursor; u64 pad[3]; u8* blocks[8192]; } g_pool;
Native g_natives[64];

extern const char kUnlock[] = "UnlockAchievement";
extern const char kShow[] = "ShowAchievement";
extern const Param kWorld = {"WorldContext", nullptr, 0x80, 0x12, 0x45, 1, 0, nullptr};
extern const Param kPlayer = {"Player", nullptr, 0x80, 0x12, 0x45, 1, 8, nullptr};
#ifdef UE_OBJECT
extern const Param kThird = {"Achievement", nullptr, 0x80, 0x12, 0x45, 1, 16, nullptr};
#else
extern const Param kThird = {"Achievement", nullptr, 0x80, 0x14, 0x45, 1, 16, nullptr};
#endif
extern const Param* const kParams[] = {&kWorld, &kPlayer, &kThird};
__attribute__((noipa)) void outer() { g_sink += 5; }
extern const FunctionParams kUnlockParams = {(void*)outer, nullptr, kUnlock, nullptr, nullptr, 24, kParams, 3, 0x45, 0x04022401, 0};
extern const FunctionParams kShowParams = {(void*)outer, nullptr, kShow, nullptr, nullptr, 24, kParams, 3, 0x45, 0x04022401, 0};
const FunctionParams* volatile g_params;

// The game's functions.
#ifdef UE_DEAD
__attribute__((noipa)) void unlockAchievement(void*, void*, u64) {}
#else
__attribute__((noipa)) void unlockAchievement(void* world, void* player, u64 name) {
    if (!player) return;
    g_sink += name + reinterpret_cast<u64>(world);
    outer();
}
#endif
__attribute__((noipa)) void showAchievement(void* world, void* player, u64 name) {
    g_sink ^= name + reinterpret_cast<u64>(world) + reinterpret_cast<u64>(player);
    outer();
}
__attribute__((noipa)) void step(Frame* f, void*, u64* out) { *out = *f->locals++; }
__attribute__((noipa)) void execUnlock(void*, Frame* f, void*) {
    u64 v[3];
    for (u64& x : v) step(f, f->object, &x);
    unlockAchievement(reinterpret_cast<void*>(v[0]), reinterpret_cast<void*>(v[1]), v[2]);
    asm volatile("");
}
__attribute__((noipa)) void execShow(void*, Frame* f, void*) {
    u64 v[3];
    for (u64& x : v) step(f, f->object, &x);
    showAchievement(reinterpret_cast<void*>(v[0]), reinterpret_cast<void*>(v[1]), v[2]);
    asm volatile("");
}

// The tables, filled by code (volatile: no copy from data).
__attribute__((noipa)) void registerNatives(volatile Native* n) {
    n[20].name = kUnlock;
    n[20].thunk = reinterpret_cast<void*>(execUnlock);
    n[20].traits = 0;
    n[20].function = reinterpret_cast<void*>(unlockAchievement);
    n[21].name = kShow;
    n[21].thunk = reinterpret_cast<void*>(execShow);
    n[21].function = reinterpret_cast<void*>(showAchievement);
}

// The engine's name lookup, inlined where names are read.
#define LOOKUP(fn)                                                                                                    \
    __attribute__((noipa)) u8* fn(u32 index) {                                                                        \
        u64 x = index, at, base;                                                                                      \
        asm volatile("adrp %1, g_pool\n add %1, %1, :lo12:g_pool\n lsr %0, %2, #13\n and %0, %0, #0x7fff8\n"          \
                     "add %0, %1, %0\n ldr %0, [%0, #40]\n" : "=&r"(at), "=&r"(base) : "r"(x));                       \
        return reinterpret_cast<u8*>(at) + 2 * (index & 0xFFFF);                                                      \
    }
LOOKUP(nameEntry)
LOOKUP(nameLength)
LOOKUP(nameText)
}

int main(int argc, char**) {
    static u8 block[256] = {0x00, 0x02, 'H', 'i', 'g', 'h', 'F', 'i', 'v', 'e'};
    g_pool.blocks[0] = block;
    registerNatives(g_natives);
    g_params = argc ? &kUnlockParams : &kShowParams;
    g_sink = nameEntry(0)[0] + nameLength(0)[1] + nameText(0)[2];
    u64 locals[3] = {1, 2, 0};
    Frame f = {locals, nullptr};
    reinterpret_cast<void (*)(void*, Frame*, void*)>(g_natives[20 + (argc > 5)].thunk)(nullptr, &f, nullptr);
    return static_cast<int>(g_sink);
}
