#include "store.h"
#include "store_file.h"
#include "i18n.h"
#include "prefs.h"
#include <cstdio>
#include <sys/stat.h>
#include <vector>

std::string dataDir() {
    static const char* NEW_DIR = "sdmc:/switch/TrophyNX";
    static const char* OLD_DIR = "sdmc:/switch/SwitchAchievements";
    struct stat st;
    if (stat(NEW_DIR, &st) == 0) return NEW_DIR;
    if (stat(OLD_DIR, &st) == 0) return OLD_DIR;
    return NEW_DIR;
}

void langSync() { i18n::select(loadPrefs(dataDir()).language); }

std::string userKeyOf(const AccountUid& uid) {
    char b[40];
    snprintf(b, sizeof(b), "%016lx%016lx", (unsigned long)uid.uid[1], (unsigned long)uid.uid[0]);
    return b;
}

std::string lastUser(AccountUid* uidOut) {
    AccountUid uid = {};
    if (R_FAILED(accountGetLastOpenedUser(&uid)) || !accountUidIsValid(&uid)) return "";
    if (uidOut) *uidOut = uid;
    return userKeyOf(uid);
}

static std::string storePath(const std::string& user) { return dataDir() + "/unlocks/" + user + ".json"; }

std::map<std::string, uint64_t> loadStore(const std::string& user, const std::string& prefix) {
    std::map<std::string, uint64_t> m;
    storeScan(storePath(user), prefix, [&](const std::string& k, uint64_t v) { m[k] = v; });
    return m;
}

void addToStore(const std::string& user, const std::map<std::string, uint64_t>& m) {
    std::string dir = dataDir();
    mkdir(dir.c_str(), 0777);
    mkdir((dir + "/unlocks").c_str(), 0777);
    storeMerge(storePath(user), m);
}
