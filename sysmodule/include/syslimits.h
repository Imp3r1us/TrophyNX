/// @file syslimits.h
/// When a system resource every background module shares counts as "almost used up" (healthCheck in main.cpp, safe mode).
/// No libnx here: host/test/test_syslimits.cpp.
#pragma once

/// Events, transfer memory, threads: from 90 % of the limit.
inline bool nearLimit(long long used, long long limit) { return limit > 0 && used * 10 >= limit * 9; }

/// Sessions (1126 in all on firmware 23): what is left counts, not a percentage. A console with a few background modules
/// is at 940 to 1060 while a game runs, without any trouble: at 90 % (1014) the module went in and out of safe mode all the
/// time (issue #209). It steps back below 40 left, and comes back from 60, so that a few more or less change nothing.
static const long long SESSIONS_LEFT_ON = 40, SESSIONS_LEFT_OFF = 60;
inline bool sessionsTight(long long used, long long limit, bool wasTight) {
    return limit > 0 && limit - used < (wasTight ? SESSIONS_LEFT_OFF : SESSIONS_LEFT_ON);
}

/// The sessions in use while one task runs (a popup, a save read), for the log: is SESSIONS_LEFT_ON enough? The system
/// only counts them for all modules together, so what the game or another module opens meanwhile is in it too.
struct SessionMeter {
    long long start = 0, peak = 0, limit = 0;   // limit 0: nothing read
    void begin(long long used, long long max) { start = peak = used; limit = max; }
    void sample(long long used) { if (limit > 0 && used > peak) peak = used; }
    long long more() const { return peak - start; }
    long long left() const { return limit - peak; }
};
