// Folders and file names on the SD card (game_selector.h's helpers that need no libnx).
#include "game_selector.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>

namespace selector {

namespace {
bool isDirectory(const std::string& path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
} // namespace

u64 parseTitleId(const std::string& text) {
    if (text.size() != 16) return 0;
    u64 v = 0;
    for (char c : text) {
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<u64>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<u64>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= static_cast<u64>(c - 'A' + 10);
        else return 0;
    }
    return v;
}

std::string titleIdHex(u64 tid) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%016llX", static_cast<unsigned long long>(tid));
    return buf;
}

bool fileExists(const std::string& path) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

bool ensureDirectoryRecursive(const std::string& path) {
    if (path.empty()) return false;

    std::string clean = path;
    while (clean.size() > 1 && clean.back() == '/') {
        clean.pop_back();
    }

    if (isDirectory(clean)) return true;

    size_t start = 0;
    size_t scheme = clean.find(":/");
    if (scheme != std::string::npos) {
        start = scheme + 2;
    } else if (clean[0] == '/') {
        start = 1;
    }

    for (size_t i = start; i <= clean.size(); ++i) {
        if (i == clean.size() || clean[i] == '/') {
            std::string sub = clean.substr(0, i);
            if (!sub.empty() && sub.back() != ':') {
                if (mkdir(sub.c_str(), 0777) != 0 && errno != EEXIST) {
                    if (!isDirectory(sub)) return false;
                }
            }
        }
    }
    return isDirectory(clean);
}

bool ensureBaseDirectories() {
    bool ok = true;
    ok &= ensureDirectoryRecursive(kRootDir);
    ok &= ensureDirectoryRecursive(kGamesDir);
    ok &= ensureDirectoryRecursive(kInputDir);
    ok &= ensureDirectoryRecursive(kWorkDir);
    ok &= ensureDirectoryRecursive(kOutputDir);
    ok &= ensureDirectoryRecursive(kDraftsDir);
    return ok;
}

std::string sanitizeFileName(const std::string& raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 64));

    for (unsigned char ch : raw) {
        if (out.size() >= 64) break;
        if (ch < 0x20 || ch == '\\' || ch == '/' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }

    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    while (!out.empty() && out.front() == ' ') {
        out.erase(out.begin());
    }

    if (out.empty() || out == "." || out == "..") {
        return "game";
    }
    return out;
}

} // namespace selector
