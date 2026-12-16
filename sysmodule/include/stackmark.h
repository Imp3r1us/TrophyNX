/// @file stackmark.h
/// How much of each thread's stack is really used ("high-water mark"): the unused part of the stack is filled with a
/// pattern when the thread starts; later, the first word that no longer holds it shows how deep the stack ever went.
/// The stacks are fixed (main 128 KB from sys-trophynx.json, popup 64 KB) and come out of the shared system memory or
/// our own pool: the health lines in live_log.txt now say how much of them is used, so they can be cut safely later.
#pragma once
#include <cstddef>
#include <cstdint>

struct StackMark {
    uintptr_t lo = 0, hi = 0;   ///< the stack's memory region
    bool painted = false;
};

/// Called on the thread itself, as early as possible: finds its stack (svcQueryMemory on the stack pointer) and fills
/// what lies below the current frame (minus a safety gap) with the pattern. Only when the memory block found is
/// exactly `size` bytes (the stack size the thread was given): anything else could be more than this stack.
void stackPaintHere(StackMark& m, size_t size);
/// Bytes of the stack used at most so far (0 if it was not painted). Any thread may call it.
size_t stackUsed(const StackMark& m);
size_t stackSize(const StackMark& m);

/// Portable core (host-tested): fill [lo, end) with the pattern / bytes from the first changed word up to hi.
void stackFill(uintptr_t lo, uintptr_t end);
size_t stackUsedIn(uintptr_t lo, uintptr_t hi);
