// A tiny Switch program shaped like an RE Engine game, for tests/native_test.sh (reEngine in hook.cpp; built without
// exported symbols): a made-up type database of 2 classes, a registration record with the methods' code, and a list of
// earned awards kept as bits.
//   RE_AWARDS   updateAwardUnlock sets bit <number> for each award earned: hooked there, 40 awards (getUnlockAwardNum)
//   RE_DEAD     the same, but nothing calls it: left out
//   RE_OTHER    look-alikes: it clears the bits; a method that sets bits isn't named after awards (updateReward)
//   RE_VERSION  a type database of another version: said, never guessed
#include <cstddef>
#include <switch.h>

struct Record {
    u32 pad[4];
    u32 bits[4];
};
typedef void (*Code)();
volatile int g_sink;
Record g_record;

__attribute__((noipa)) bool isUnlock(void*, u32 n) { return (static_cast<u32>(g_sink) >> (n & 7) & 1) != 0; }
__attribute__((noipa)) void updateAwardUnlock(void* vm, Record* r) {
    for (u32 n = 0; n < 40; ++n) {
        if (!isUnlock(vm, n)) continue;
#ifdef RE_OTHER
        r->bits[n >> 5] &= ~(1u << (n & 31));
#else
        if (!(r->bits[n >> 5] & 1u << (n & 31))) {
            r->bits[n >> 5] |= 1u << (n & 31);
            g_sink += static_cast<int>(n);
        }
#endif
    }
}
__attribute__((noipa)) u32 getUnlockAwardNum(void*, Record* r) {
    u32 count = 0;
#pragma GCC novector
    for (u32 n = 0; n != 40; ++n) count += (r->bits[n >> 5] & 1u << (n & 31)) != 0;
    return count;
}
__attribute__((noipa)) void updateReward(void*, Record* r, u32 n) { r->bits[n >> 5] |= 1u << (n & 31); }

struct Text {
    char none[1], owner[14], other[8], update[18], count[18], reward[13], ctor[6];
};
struct __attribute__((packed)) Method {
    u32 type, impl, code;
};
struct MethodImpl {
    u32 a, b, name;
};
struct Type {
    u64 q[9];
};
struct TypeImpl {
    u32 name, rest[11];
};
struct Database {
    char magic[4];
    u32 version, initialized, types, methods, more[17];
    u64 at[18];
    Type type[3];
    TypeImpl impl[3];
    Method method[4];
    MethodImpl method_impl[4];
    Text text;
};
static_assert(offsetof(Database, at) == 0x58 && sizeof(Type) == 0x48 && sizeof(TypeImpl) == 0x30 && sizeof(Method) == 12, "the engine's layout");
#ifdef RE_VERSION
#define VERSION 99
#else
#define VERSION 71
#endif
extern const Database g_database __attribute__((used, aligned(16))) = {
    {'T', 'D', 'B', 0}, VERSION, 0, 3, 4, {},
    {0, offsetof(Database, type), offsetof(Database, impl), offsetof(Database, method), offsetof(Database, method_impl), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     offsetof(Database, text), 0, 0},
    {{{0, 0}}, {{1, 1ull << 38}}, {{2, 2ull << 38}}},
    {{0, {}}, {offsetof(Text, owner), {}}, {offsetof(Text, other), {}}},
    {{1, 0, 0}, {1, 1, 0}, {1, 2, 0}, {2, 3, 0}},
    {{0, 0, offsetof(Text, update)}, {0, 0, offsetof(Text, count)}, {0, 0, offsetof(Text, reward)}, {0, 0, offsetof(Text, ctor)}},
    {"", "RecordManager", "Another", "updateAwardUnlock", "getUnlockAwardNum", "updateReward", ".ctor"}};

const Code g_methods[] = {reinterpret_cast<Code>(updateAwardUnlock), reinterpret_cast<Code>(getUnlockAwardNum), reinterpret_cast<Code>(updateReward)};
struct Registration {
    void* slot;
    u32 type, size, virtuals, methods;
    const void* more;
    const Code* code;
};
Registration g_registration __attribute__((used)) = {&g_record, 1, sizeof(Record), 0, 3, nullptr, g_methods};

int main() {
    g_sink = static_cast<int>(armGetSystemTick());
    void* vm = &g_registration;
#ifndef RE_DEAD
    updateAwardUnlock(vm, &g_record);
#endif
    updateReward(vm, &g_record, static_cast<u32>(g_sink) & 63);
    const Database* volatile db = &g_database;   // read at run time, so the linker keeps it
    return static_cast<int>(getUnlockAwardNum(vm, &g_record) + db->text.owner[g_sink & 7]);
}
