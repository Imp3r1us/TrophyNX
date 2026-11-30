// Crash guard (see guard.h).
#include "guard.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <string>
#include <vector>

namespace {
const char* REPORTS = "sdmc:/atmosphere/fatal_reports";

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
    const std::string statePath = dataDir + "/memory_guard.txt";
    std::string p;
    if (readText(paused, p, 64)) {
        logf("crash guard: PAUSED (%s exists: the console stopped again with error 2001-0132 in low-memory mode). "
             "Delete that file and restart to turn the live module back on.", paused.c_str());
        return Mode::Paused;
    }

    // state: "seen <newest report name>\nlow_boots <n>\n"
    std::string seen;
    int lowBoots = 0;
    bool haveState = false;
    std::string st;
    if (readText(statePath, st, 512)) {
        haveState = true;
        char name[128] = {0};
        const char* s = strstr(st.c_str(), "seen ");
        if (s && sscanf(s, "seen %127s", name) == 1) seen = name;
        const char* l = strstr(st.c_str(), "low_boots ");
        if (l) lowBoots = atoi(l + 10);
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
    if (!crash.empty()) {
        if (lowBoots > 0) {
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
            logf("crash guard: the console stopped with 2001-0132 (%s): LOW-MEMORY mode for %d boots", crash.c_str(), lowBoots);
            mode = Mode::LowMemory;
        }
    } else if (lowBoots > 0) {
        logf("crash guard: low-memory mode, %d boot(s) left without a new 2001-0132", lowBoots);
        mode = Mode::LowMemory;
    }
    if (mode == Mode::LowMemory) lowBoots--;   // this boot counts
    char b[200];
    snprintf(b, sizeof(b), "seen %s\nlow_boots %d\n", newest.empty() ? "-" : newest.c_str(), lowBoots);
    writeText(statePath, b);
    return mode;
}

}  // namespace guard
