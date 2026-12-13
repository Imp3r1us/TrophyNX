// See stackmark.h.
#include "stackmark.h"
#ifdef __SWITCH__
#include <switch.h>
#endif

static const uint64_t PATTERN = 0x5AC3A55AC35A3CA5ULL;
static const uintptr_t GAP = 2048;   // left alone below the current frame: what the painting itself uses

void stackFill(uintptr_t lo, uintptr_t end) {
    lo = (lo + 7) & ~(uintptr_t)7;
    for (volatile uint64_t* p = (volatile uint64_t*)lo; (uintptr_t)p + 8 <= end; p++) *p = PATTERN;
}

size_t stackUsedIn(uintptr_t lo, uintptr_t hi) {
    lo = (lo + 7) & ~(uintptr_t)7;
    const volatile uint64_t* p = (const volatile uint64_t*)lo;
    while ((uintptr_t)p + 8 <= hi && *p == PATTERN) p++;
    return hi - (uintptr_t)p;
}

#ifdef __SWITCH__
__attribute__((noinline)) void stackPaintHere(StackMark& m, size_t size) {
    const uintptr_t sp = (uintptr_t)__builtin_frame_address(0);
    MemoryInfo mi = {};
    u32 pi = 0;
    if (R_FAILED(svcQueryMemory(&mi, &pi, sp)) || mi.size != size || sp - mi.addr < GAP) return;
    m.lo = mi.addr;
    m.hi = mi.addr + mi.size;
    stackFill(m.lo, sp - GAP);
    m.painted = true;
}
#endif

size_t stackUsed(const StackMark& m) { return m.painted ? stackUsedIn(m.lo, m.hi) : 0; }
size_t stackSize(const StackMark& m) { return m.painted ? m.hi - m.lo : 0; }
