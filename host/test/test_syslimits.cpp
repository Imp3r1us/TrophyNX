// When the live module steps back (sysmodule/include/syslimits.h).
#include "syslimits.h"
#include <cstdio>
#include <initializer_list>

static int fails = 0;
static void ok(bool c, const char* what) { printf("%s %s\n", c ? "ok  " : "FAIL", what); if (!c) fails++; }

int main() {
    ok(!nearLimit(809, 900) && nearLimit(810, 900) && !nearLimit(5, 0), "events: 90 %, nothing when the limit is unknown");
    bool t = false, ever = false;
    for (int used : {1014, 1005, 1018, 1035, 1059, 1013}) ever |= t = sessionsTight(used, 1126, t);   // the log of issue #209
    ok(!ever, "sessions: issue #209's console is fine");
    ok(!sessionsTight(1086, 1126, false) && sessionsTight(1087, 1126, false), "sessions: on below 40 left");
    ok(sessionsTight(1067, 1126, true) && !sessionsTight(1066, 1126, true), "sessions: off from 60 left");
    ok(!sessionsTight(10, 0, false), "sessions: limit unknown");
    SessionMeter m;
    m.sample(50);
    ok(m.more() == 0 && m.limit == 0, "meter: nothing without a first reading");
    m.begin(1000, 1126); m.sample(1012); m.sample(990);
    ok(m.more() == 12 && m.left() == 114, "meter: the most in use, and what was left then");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
