/// @file hookport.h
/// Direct reports from TrophyScout's unlock hooks. A hook patched into a game (an Atmosphère exefs patch made by
/// TrophyScout, github.com/Imp3r1us/TrophyScoutNX) sets a bit in the game's memory each time the game unlocks an
/// achievement; the memory rules read that bit through dmnt:cht. Since TrophyScout 0.15.20 the hook also connects to
/// the named port "tnx:hook" when a bit goes from 0 to 1 and sends one message (no reply data), so the unlock
/// is saved and shown at once, even when the memory rules aren't reading the game (dmnt off, safe mode, crash).
///
/// Message (raw HIPC, one request, the kernel adds the sender's process id):
///   word 0  4 (request)          word 1  6 data words | special header (bit 31)
///   word 2  1 (send PID)         words 3-4  PID (filled by the kernel)
///   data    'TNXH' (0x48584E54), version 1, build ID bytes 0-7 (2 words), offset in main of the bit's byte, mask
/// The module unlocks the running game's achievement whose memory rule is that bit test (mem::hookMatch), only for
/// the application that is running. The game never waits for the module: the reply carries nothing.
#pragma once
#include <switch.h>

namespace hookport {

struct Report {
    u64 pid = 0;
    u8 build[8] = {};
    u32 offset = 0;
    u32 mask = 0;
};

/// Creates the port and its thread (a few KB). false: no direct reports (the memory rules still work).
bool start(void (*log)(const char*, ...));
/// Moves up to `max` queued reports to `out`; returns how many.
size_t drain(Report* out, size_t max);

}  // namespace hookport
