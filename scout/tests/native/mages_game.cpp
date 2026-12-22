// A tiny Switch program shaped like the MAGES. visual novel engine, for tests/native_test.sh (step 7 of makeNative; built
// without exported symbols): a script interpreter with a table of commands, 0x2F = achievement (type 1, a number).
//   MAGES_EMPTY  what 0x2F calls is emptied, as on Switch, and a menu calls it too: hooked at the command's own call
//   MAGES_LIVE   it does something: hooked the same way
//   MAGES_OTHER  look-alikes: 0x2F reads two numbers, the same code sits at 0x2E: nothing must be hooked
#include <switch.h>

struct Vm {
    int state[4];
    const unsigned char* at;
};
typedef void (*Command)(Vm*);
volatile int g_sink;
int g_flags[64];

__attribute__((noipa)) void readNumber(Vm* vm, int* out) {
    *out = *vm->at++;
    if (*out == 0xFF) *out = *vm->at++ * 256;
}
#ifdef MAGES_LIVE
__attribute__((noipa)) void unlock(int n) { g_flags[n & 63] = 1; g_sink += n; }
#else
__attribute__((noipa, aligned(32))) void unlock(int) {}
#endif
template <int N> __attribute__((noipa)) void plain(Vm* vm) {
    int v;
    vm->at += 2;
    readNumber(vm, &v);
    g_sink += v * N;
}
__attribute__((noipa)) void achievement(Vm* vm) {
    vm->at += 2;
    const unsigned char type = *vm->at++;
    if (type == 1) {
        int n;
        readNumber(vm, &n);
        unlock(n);
    }
}
__attribute__((noipa)) void twoNumbers(Vm* vm) {
    vm->at += 2;
    const unsigned char type = *vm->at++;
    if (type == 1) {
        int n, m;
        readNumber(vm, &n);
        readNumber(vm, &m);
        g_sink += n + m;
    }
}
#define P4(n) plain<n>, plain<n + 1>, plain<n + 2>, plain<n + 3>
#define P16(n) P4(n), P4(n + 4), P4(n + 8), P4(n + 12)
#ifdef MAGES_OTHER
Command g_commands[] = {P16(1), P16(17), P4(33), P4(37), P4(41), plain<45>, plain<46>, achievement, twoNumbers, P4(49), P4(53)};
#else
Command g_commands[] = {P16(1), P16(17), P4(33), P4(37), P4(41), plain<45>, plain<46>, plain<47>, achievement, P4(49), P4(53)};
#endif
static_assert(sizeof(g_commands) / sizeof(g_commands[0]) == 0x38, "0x2F is where the engine has it");

__attribute__((noipa)) void run(Vm* vm, int count) {
    while (count-- > 0) g_commands[vm->at[1] % 0x38](vm);
}
int main() {
    unsigned char script[64] = {};
    script[1] = 0x2F;
    script[2] = 1;
    script[3] = static_cast<unsigned char>(armGetSystemTick() & 15);
    Vm vm{{}, script};
    run(&vm, 4);
    if (g_sink == 5) unlock(24);   // a menu, with a number of its own
    return g_sink;
}
