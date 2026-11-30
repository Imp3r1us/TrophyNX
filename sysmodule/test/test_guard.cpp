// Host test of the crash guard (guard.cpp). Run from an empty folder: "sdmc:/atmosphere/fatal_reports" is then a
// plain relative path, like on the console.
#include "guard.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <sys/stat.h>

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

int main() {
    mkdir("sdmc:", 0777); mkdir("sdmc:/atmosphere", 0777); mkdir("sdmc:/atmosphere/fatal_reports", 0777); mkdir("data", 0777);
    long long now = (long long)time(NULL);
    report(now - 30 * 24 * 3600, "0x10801 (2001-0132)");   // an old crash, before the guard existed
    expect(guard::atBoot("data", logf) == Mode::Normal, "first boot: a month-old 2001-0132 is history");
    expect(guard::atBoot("data", logf) == Mode::Normal, "normal boot");
    report(now - 100, "0xCAFE (2168-0002)");
    expect(guard::atBoot("data", logf) == Mode::Normal, "another fatal error does not count");
    report(now - 50, "0x10801 (2001-0132)");
    expect(guard::atBoot("data", logf) == Mode::LowMemory, "new 2001-0132 -> low-memory mode");
    for (int i = 0; i < GUARD_LOW_BOOTS - 1; i++)
        if (guard::atBoot("data", logf) != Mode::LowMemory) { expect(false, "low-memory mode lasts its boots"); break; }
    expect(guard::atBoot("data", logf) == Mode::Normal, "back to normal after GUARD_LOW_BOOTS boots");
    report(now - 20, "0x10801 (2001-0132)");
    expect(guard::atBoot("data", logf) == Mode::LowMemory, "crash -> low-memory again");
    report(now - 10, "0x10801 (2001-0132)");
    expect(guard::atBoot("data", logf) == Mode::Paused, "second crash in low-memory mode -> paused");
    expect(exists("data/" GUARD_PAUSED_FILE), "pause file written");
    expect(guard::atBoot("data", logf) == Mode::Paused, "stays paused at the next boots");
    remove("data/" GUARD_PAUSED_FILE);
    expect(guard::atBoot("data", logf) == Mode::Normal, "pause file deleted -> normal, old reports not counted again");
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails;
}
