// Host test of the crash guard (guard.cpp). Run from an empty folder: "sdmc:/atmosphere/fatal_reports" is then a
// plain relative path, like on the console.
#include "guard.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <sys/stat.h>
#include <utime.h>

static void logf(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); printf("  log: "); vprintf(fmt, ap); printf("\n"); va_end(ap);
}
static int fails = 0;
static void expect(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
static void report(long long ts, const char* result) {
    char p[160];
    snprintf(p, sizeof(p), "sdmc:/atmosphere/fatal_reports/%011lld_0100000000000023.log", ts);
    FILE* f = fopen(p, "wb");
    fprintf(f, "Atmosphère Fatal Report (v1.1):\nResult:                          %s\n\nProgram ID: 0100000000000023\n", result);
    fclose(f);
}
static bool exists(const char* p) { struct stat st; return stat(p, &st) == 0; }
using guard::Mode;

static Mode boot() { return guard::atBoot("data", logf); }
// the app starts the module after boot: it writes the flag first
static Mode lateStart(long long ageSeconds = 0) {
    FILE* f = fopen("data/" GUARD_LATE_FILE, "wb");
    fputs("1\n", f);
    fclose(f);
    if (ageSeconds) {
        struct utimbuf ut;
        ut.actime = ut.modtime = (time_t)(time(NULL) - ageSeconds);
        utime("data/" GUARD_LATE_FILE, &ut);
    }
    return guard::atBoot("data", logf);
}

int main() {
    mkdir("sdmc:", 0777); mkdir("sdmc:/atmosphere", 0777); mkdir("sdmc:/atmosphere/fatal_reports", 0777); mkdir("data", 0777);
    long long now = (long long)time(NULL);
    report(now - 30 * 24 * 3600, "0x10801 (2001-0132)");   // an old crash, before the guard existed
    expect(boot() == Mode::Normal, "first boot: a month-old 2001-0132 is history");
    expect(boot() == Mode::Normal, "normal boot");
    report(now - 100, "0xCAFE (2168-0002)");
    expect(boot() == Mode::Normal, "another fatal error does not count");

    // first crash: the module stays out of the boot, the app starts it later in low-memory mode
    report(now - 50, "0x10801 (2001-0132)");
    expect(boot() == Mode::Deferred, "new 2001-0132 -> deferred at boot (exits at once)");
    expect(lateStart() == Mode::LowMemory, "started by the app -> low-memory mode");
    expect(!exists("data/" GUARD_LATE_FILE), "the late-start flag is consumed");
    expect(lateStart() == Mode::LowMemory, "a second late start in the same boot is the same");
    bool lasts = true;
    for (int i = 0; i < GUARD_LOW_BOOTS - 1; i++)
        if (boot() != Mode::Deferred) { lasts = false; break; }
    expect(lasts, "deferred boots last GUARD_LOW_BOOTS (late starts do not count)");
    expect(boot() == Mode::Normal, "back to normal after GUARD_LOW_BOOTS boots");

    // a stale flag (the launch failed long ago) does not make a boot a late start
    report(now - 40, "0x10801 (2001-0132)");
    expect(boot() == Mode::Deferred, "crash -> deferred again");
    expect(lateStart(3600) == Mode::Deferred, "an hour-old flag is ignored");

    // crash while it was NOT running (deferred boot, never started late): not its doing, stays deferred
    report(now - 30, "0x10801 (2001-0132)");
    expect(boot() == Mode::Deferred, "crash in a boot where it did not run -> still deferred, not paused");

    // crash after a late start (it did run): paused
    expect(lateStart() == Mode::LowMemory, "late start again");
    report(now - 20, "0x10801 (2001-0132)");
    expect(boot() == Mode::Paused, "crash after it had run (late) -> paused");
    expect(exists("data/" GUARD_PAUSED_FILE), "pause file written");
    expect(boot() == Mode::Paused, "stays paused at the next boots");
    remove("data/" GUARD_PAUSED_FILE);
    expect(boot() == Mode::Normal, "pause file deleted -> normal, old reports not counted again");

    // a state file of an older version (no "ran" key): a crash during its low-memory period still pauses
    {
        FILE* f = fopen("data/memory_guard.txt", "wb");
        fputs("seen -\nlow_boots 5\n", f);
        fclose(f);
        report(now - 5, "0x10801 (2001-0132)");
        expect(boot() == Mode::Paused, "old state file: crash during the low-memory period -> paused");
    }
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails;
}
