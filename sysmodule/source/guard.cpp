// Crash guard (see guard.h).
#include "guard.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace {
const char* REPORTS = TNX_SD TNX_ATMOSPHERE_FATAL_REPORTS;

bool readText(const std::string& path, std::string& out, size_t max) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.resize(max);
    size_t n = fread(&out[0], 1, max, f);
    fclose(f);
    out.resize(n);
    return true;
}

bool writeText(const std::string& path, const std::string& text) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    return ok;
}

// Atmosphère names reports "<11-digit POSIX time>_<program id>.log" and writes "Result: 0x10801 (2001-0132)".
bool isMemoryCrash(const std::string& name) {
    std::string t;
    if (!readText(std::string(REPORTS) + "/" + name, t, 1024)) return false;
    return t.find("2001-0132") != std::string::npos || t.find("0x10801") != std::string::npos;
}
}  // namespace

namespace guard {

Mode atBoot(const std::string& dataDir, void (*logf)(const char*, ...)) {
    const std::string paused = dataDir + "/" GUARD_PAUSED_FILE;
    const std::string statePath = dataDir + "/" TNX_MEMORY_GUARD_FILE;
    std::string p;
    if (readText(paused, p, 64)) {
        logf("crash guard: PAUSED (%s exists: the console stopped again with error 2001-0132 in low-memory mode). "
             "Delete that file and restart to turn the live module back on.", paused.c_str());
        return Mode::Paused;
    }

    // started by the app after boot (flag written just before): not a boot start
    bool late = false;
    {
        const std::string lateFlag = dataDir + "/" GUARD_LATE_FILE;
        struct stat ls;
        if (stat(lateFlag.c_str(), &ls) == 0) {
            const long long age = (long long)time(NULL) - (long long)ls.st_mtime;
            late = age >= -60 && age <= 300;   // a stale flag (the launch failed) is ignored
            remove(lateFlag.c_str());
        }
    }

    // state: "seen <newest report name>\nlow_boots <n>\nran <0|1>\n" (ran: the module was running in that session)
    std::string seen;
    int lowBoots = 0;
    bool ranBefore = true;   // no key (older versions): it did run
    bool haveState = false;
    std::string st;
    if (readText(statePath, st, 512)) {
        haveState = true;
        char name[128] = {0};
        const char* s = strstr(st.c_str(), "seen ");
        if (s && sscanf(s, "seen %127s", name) == 1) seen = name;
        const char* l = strstr(st.c_str(), "low_boots ");
        if (l) lowBoots = atoi(l + 10);
        const char* r = strstr(st.c_str(), "ran ");
        if (r) ranBefore = atoi(r + 4) != 0;
        if (lowBoots < 0 || lowBoots > GUARD_LOW_BOOTS) lowBoots = 0;
    }

    // new 2001-0132 reports (names sort by time). Without a state file (first boot with the guard): only reports of
    // the last 3 days count, older crashes are history.
    std::string newest = seen, crash;
    const long long now = (long long)time(NULL);
    if (DIR* d = opendir(REPORTS)) {
        while (struct dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.size() < 5 || n.compare(n.size() - 4, 4, ".log") != 0) continue;
            if (n > newest) newest = n;
            if (!seen.empty() && n <= seen) continue;
            if (!haveState) {
                long long ts = atoll(n.c_str());
                if (ts <= 0 || now - ts > 3 * 24 * 3600) continue;
            }
            if (isMemoryCrash(n) && n > crash) crash = n;
        }
        closedir(d);
    }

    Mode mode = Mode::Normal;
    const Mode lowMode = late ? Mode::LowMemory : Mode::Deferred;   // at boot the module stays out of the way
    if (!crash.empty()) {
        if (lowBoots > 0 && !ranBefore) {
            logf("crash guard: the console stopped with 2001-0132 (%s) while TrophyNX was not running (deferred): not its doing, "
                 "staying deferred", crash.c_str());
            mode = lowMode;
        } else if (lowBoots > 0) {
            writeText(paused, "The console stopped with error 2001-0132 (out of shared system memory) twice in a row,\n"
                              "the second time while TrophyNX's live module ran in low-memory mode.\n"
                              "The live module is paused: it no longer runs, so it can't use any of that memory.\n"
                              "Report: " + crash + "\n"
                              "Delete this file and restart the console to turn it back on.\n");
            logf("crash guard: the console stopped with 2001-0132 again (%s) in low-memory mode - live module PAUSED "
                 "(delete %s to turn it back on)", crash.c_str(), paused.c_str());
            mode = Mode::Paused;
            lowBoots = 0;
        } else {
            lowBoots = GUARD_LOW_BOOTS;
            logf("crash guard: the console stopped with 2001-0132 (%s): not running at boot for %d boots (the app starts "
                 "the module later, in low-memory mode)", crash.c_str(), lowBoots);
            mode = lowMode;
        }
    } else if (lowBoots > 0) {
        logf("crash guard: %s, %d boot(s) left without a new 2001-0132",
             late ? "started late by the app, low-memory mode" : "deferred: not running at boot", lowBoots);
        mode = lowMode;
    }
    if (!late && (mode == Mode::LowMemory || mode == Mode::Deferred)) lowBoots--;   // only a boot counts, not a late start
    // a deferred or paused boot did not run; anything else did
    const bool ran = mode != Mode::Deferred && mode != Mode::Paused;
    char b[200];
    snprintf(b, sizeof(b), "seen %s\nlow_boots %d\nran %d\n", newest.empty() ? "-" : newest.c_str(), lowBoots, ran ? 1 : 0);
    writeText(statePath, b);
    return mode;
}

}  // namespace guard
