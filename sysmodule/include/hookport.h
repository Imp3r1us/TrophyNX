/// @file hookport.h
/// Direct reports from TrophyScout's unlock hooks. A hook patched into a game (an Atmosphère exefs patch made by
/// TrophyScout, github.com/Imp3r1us/TrophyScoutNX) sets a bit in the game's memory each time the game unlocks an
/// achievement; the memory rules read that bit through dmnt:cht. Since TrophyScout 0.15.20 the hook also connects to
/// the named port "tnx:hook" when a bit goes from 0 to 1 and sends one message (no reply data), so the unlock
/// is saved and shown at once, even when the memory rules aren't reading the game (dmnt off, safe mode, crash).
///
/// Message: include/hookmsg.h (raw HIPC, one request, the kernel adds the sender's process id). TrophyScout is
/// optional: without its patches nothing arrives, the thread just waits (one idle thread, an 8 KB stack).
/// The module unlocks the running game's achievement whose memory rule is that bit test (mem::hookMatch), only for
/// the application that is running. The game never waits for the module: the reply carries nothing.
#pragma once
#include <switch.h>
#include "hookmsg.h"

namespace hookport {

using Report = hookmsg::Report;

/// Creates the port and its thread (a few KB). false: no direct reports (the memory rules still work).
bool start(void (*log)(const char*, ...));
/// Moves up to `max` queued reports to `out`; returns how many.
size_t drain(Report* out, size_t max);

}  // namespace hookport
