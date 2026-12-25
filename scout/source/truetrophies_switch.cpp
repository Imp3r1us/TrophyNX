// TrueTrophies on the console: the sitemap's game pages (kept on the SD card for 30 days, so the 4.7 MB sitemap is
// read once a month at most) and up to 4 trophy pages per game, or the one the player chose, through libcurl (net.h).
#include "truetrophies.h"

#include "game_selector.h"
#include "net.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

namespace truetrophies {

namespace {

constexpr long kCacheSeconds = 30L * 24 * 3600;
constexpr size_t kMaxPages = 4;

std::string utcNow() {
    const std::time_t t = std::time(nullptr);
    std::tm tm {};
    gmtime_r(&t, &tm);
    char b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

std::string cachePath() { return std::string(selector::kRootDir) + "/cache/truetrophies_games.txt"; }

// The cached paths, when the file is less than 30 days old (its first line: "# retrieved <unix time>").
bool readCache(std::vector<std::string>& out) {
    FILE* fp = std::fopen(cachePath().c_str(), "rb");
    if (!fp) return false;
    char line[512];
    bool fresh = false;
    if (std::fgets(line, sizeof(line), fp)) {
        long long when = 0;
        fresh = std::sscanf(line, "# retrieved %lld", &when) == 1 && std::time(nullptr) - when < kCacheSeconds &&
                std::time(nullptr) >= when;
    }
    while (fresh && std::fgets(line, sizeof(line), fp)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (!s.empty()) out.push_back(s);
    }
    std::fclose(fp);
    return fresh && !out.empty();
}

void writeCache(const std::vector<std::string>& paths) {
    mkdir((std::string(selector::kRootDir) + "/cache").c_str(), 0777);
    FILE* fp = std::fopen(cachePath().c_str(), "wb");
    if (!fp) return;
    std::fprintf(fp, "# retrieved %lld\n", static_cast<long long>(std::time(nullptr)));
    for (const auto& p : paths) std::fprintf(fp, "%s\n", p.c_str());
    std::fclose(fp);
}

// Every game page: the kept copy, else the site's sitemap. The network is up.
bool loadGames(std::vector<std::string>& paths, std::string& why) {
    if (readCache(paths)) return true;
    paths.clear();
    std::string xml;
    if (!net::get(kSitemapUrl, xml, why, {}, 32u << 20)) {
        why = "TrueTrophies' game list: " + why;
        return false;
    }
    paths = pathsFromSitemap(xml);
    if (paths.empty()) {
        why = "TrueTrophies' game list has no game pages (the site changed?)";
        return false;
    }
    writeCache(paths);
    return true;
}

// lists/<tid>.txt; a list already there is kept as .bak.
bool writeList(const std::string& page, const std::string& tid, const std::vector<reflist::Entry>& entries,
               const Keys* keys, std::string& out_path, std::string& why) {
    out_path = std::string(selector::kListsDir) + "/" + tid + ".txt";
    if (FILE* old = std::fopen(out_path.c_str(), "rb")) {
        std::fclose(old);
        const std::string bak = out_path + ".bak";
        std::remove(bak.c_str());
        std::rename(out_path.c_str(), bak.c_str());
    }
    const std::string t = listText(page, utcNow(), tid, entries, keys);
    FILE* fp = std::fopen(out_path.c_str(), "wb");
    const bool ok = fp && std::fwrite(t.data(), 1, t.size(), fp) == t.size();
    if (fp) std::fclose(fp);
    if (!ok) why = "can't write " + out_path;
    return ok;
}

} // namespace

bool searchGames(const std::string& term, std::vector<Page>& out, std::string& why) {
    out.clear();
    std::vector<std::string> paths;
    if (!readCache(paths)) {
        if (!net::online(why)) return false;
        net::Session session;
        if (!session.ok) {
            why = "couldn't start the network (sockets / curl)";
            return false;
        }
        if (!loadGames(paths, why)) return false;
    }
    out = search(paths, term);
    return true;
}

bool fetchPage(const std::string& path, const std::string& tid, std::string& out_path, std::string& summary,
               bool& empty_page, std::string& why) {
    empty_page = false;
    if (!net::online(why)) return false;
    net::Session session;
    if (!session.ok) {
        why = "couldn't start the network (sockets / curl)";
        return false;
    }
    std::string html;
    if (!net::get(pageUrl(path), html, why)) return false;
    const std::vector<reflist::Entry> entries = parseTrophies(html);
    if (entries.empty()) {
        empty_page = true;
        why = "no trophies on TrueTrophies " + path;
        return false;
    }
    if (!writeList(path, tid, entries, nullptr, out_path, why)) return false;
    summary = std::to_string(entries.size()) + " trophies from TrueTrophies " + path;
    return true;
}

bool fetchList(const std::string& switch_title, const std::string& tid, size_t slots, const Keys* keys,
               std::string& out_path, std::string& summary, std::string& why) {
    if (!net::online(why)) return false;
    net::Session session;
    if (!session.ok) {
        why = "couldn't start the network (sockets / curl)";
        return false;
    }
    std::vector<std::string> paths;
    if (!loadGames(paths, why)) return false;
    const std::vector<Page> pages = candidates(paths, switch_title);
    if (pages.empty()) {
        why = "no TrueTrophies page is named \"" + switch_title + "\"";
        return false;
    }
    std::string tried;
    for (size_t i = 0; i < pages.size() && i < kMaxPages; ++i) {
        std::string html, err;
        if (!net::get(pageUrl(pages[i].path), html, err)) {
            tried += (tried.empty() ? "" : ", ") + pages[i].path + " (" + err + ")";
            continue;
        }
        std::vector<reflist::Entry> entries = parseTrophies(html);
        if (keys ? !rekey(entries, *keys) : !fits(entries.size(), slots)) {
            tried += (tried.empty() ? "" : ", ") + pages[i].path + " (" + std::to_string(entries.size()) + " trophies)";
            continue;
        }
        if (!writeList(pages[i].path, tid, entries, keys, out_path, why)) return false;
        summary = std::to_string(entries.size()) + " trophies from TrueTrophies " + pages[i].path;
        return true;
    }
    why = "no TrueTrophies page of \"" + switch_title + "\" has " + std::to_string(slots) + " trophies: " + tried;
    return false;
}

bool fillDescriptions(const std::string& tid, const std::vector<std::string>& titles, size_t& filled, std::string& why) {
    filled = 0;
    const std::string path = std::string(selector::kListsDir) + "/" + tid + ".txt";
    std::string old;
    if (FILE* fp = std::fopen(path.c_str(), "rb")) {
        char b[4096];
        for (size_t n; (n = std::fread(b, 1, sizeof(b), fp)) > 0;) old.append(b, n);
        std::fclose(fp);
    }
    if (!wantsDescriptions(old) || !net::online(why)) return false;
    net::Session session;
    if (!session.ok) {
        why = "couldn't start the network (sockets / curl)";
        return false;
    }
    std::vector<std::string> paths;
    if (!loadGames(paths, why)) return false;
    std::vector<std::string> pages;
    for (const auto& t : titles) {
        if (t.empty()) continue;
        for (const Page& p : candidates(paths, t)) {
            if (std::find(pages.begin(), pages.end(), p.path) == pages.end()) pages.push_back(p.path);
        }
    }
    std::string text;
    for (size_t i = 0; i < pages.size() && i < kMaxPages && !filled; ++i) {
        std::string html;
        if (!net::get(pageUrl(pages[i]), html, why)) return false;   // asked again at the next analysis
        text = withDescriptions(old, parseTrophies(html), pages[i], filled);
    }
    if (!filled) {
        why = pages.empty() ? "no TrueTrophies page has this game's name" : "TrueTrophies' page has no text for them";
        text = kNoDescriptions + old;
    }
    // Written beside, then put in its place: a failed write loses nothing.
    const std::string tmp = path + ".tmp";
    FILE* fp = std::fopen(tmp.c_str(), "wb");
    bool ok = fp && std::fwrite(text.data(), 1, text.size(), fp) == text.size();
    if (fp) ok = std::fclose(fp) == 0 && ok;
    if (ok) {
        std::remove(path.c_str());
        ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    }
    if (!ok) {
        filled = 0;
        why = "can't write " + path;
    }
    return filled > 0;
}

} // namespace truetrophies
