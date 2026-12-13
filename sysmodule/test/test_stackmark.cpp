// Host test for the stack high-water mark core (sysmodule/include/stackmark.h).
// g++ -std=gnu++17 -Isysmodule/include sysmodule/test/test_stackmark.cpp sysmodule/source/stackmark.cpp -o /tmp/t && /tmp/t
#include "stackmark.h"
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    std::vector<uint64_t> mem(1024);   // a pretend 8 KB stack: grows down from the end
    const uintptr_t lo = (uintptr_t)mem.data(), hi = lo + mem.size() * 8;
    stackFill(lo, hi - 512);           // the live frames: the top 512 bytes
    assert(stackUsedIn(lo, hi) == 512);
    mem[1024 - 200] = 1;               // a deeper call touched 1600 bytes from the top
    assert(stackUsedIn(lo, hi) == 1600);
    mem[3] = 7;                        // almost overflowed
    assert(stackUsedIn(lo, hi) == hi - lo - 24);
    StackMark none;
    assert(stackUsed(none) == 0 && stackSize(none) == 0);
    printf("ok\n");
    return 0;
}
