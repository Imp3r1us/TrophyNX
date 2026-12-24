// Compatibility scan (scan.cpp): quick (start of the file) and deep (whole file, parsed) format names agree, and a
// scan over many big saves reads whole only what it can still copy.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_scan.cpp source/scan.cpp source/rules.cpp source/memrules.cpp \
//       source/fileutil.cpp source/save_formats.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -lz
#include "scan.h"
#include "save_formats.h"
#include "platform.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

// ---- a fake console: saves in memory, counting how many bytes the scan reads
static std::map<uint64_t, std::map<std::string, std::vector<uint8_t>>> g_saves;
static uint64_t g_open = 0;
static size_t g_bytesRead = 0;
std::string plat::dataDir() { return "/tmp/test_scan_data"; }
std::string plat::userKey() { return "0123456789ABCDEF"; }
uint64_t plat::now() { return 1; }
bool plat::openSave(uint64_t id) { g_open = g_saves.count(id) ? id : 0; return g_open != 0; }
std::string plat::lastError() { return "no save"; }
void plat::closeSave() { g_open = 0; }
void plat::listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) {
    out.clear();
    for (auto& f : g_saves[g_open]) out.push_back({f.first, f.second.size()});
}
bool plat::readSaveFile(const std::string& rel, std::vector<uint8_t>& out) {
    out = g_saves[g_open][rel];
    g_bytesRead += out.size();
    return true;
}
bool plat::readSaveFileHead(const std::string& rel, size_t max, std::vector<uint8_t>& out) {
    const std::vector<uint8_t>& d = g_saves[g_open][rel];
    out.assign(d.begin(), d.begin() + std::min(max, d.size()));
    g_bytesRead += out.size();
    return true;
}

static int fails = 0;
static void ok(bool c, const std::string& m) { printf("%s %s\n", c ? "ok  " : "FAIL", m.c_str()); if (!c) fails++; }
static std::vector<uint8_t> bytes(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

int main() {
    // ---- the same name from the whole file and from its start
    std::string bigJson = "{\"gold\":5,\"items\":[";
    for (int i = 0; i < 20000; i++) bigJson += std::to_string(i) + ",";
    bigJson += "0]}";
    std::vector<uint8_t> xorJson = bytes("{\"level\":3,\"name\":\"replika\",\"flags\":[1,2,3],\"pad\":\"" + std::string(200, 'x') + "\"}");
    const std::string& key = knownXorKeys()[0];
    for (size_t i = 0; i < xorJson.size(); i++) xorJson[i] ^= (uint8_t)key[i % key.size()];
    std::mt19937 rng(7);
    std::vector<uint8_t> noise(200000);
    for (auto& b : noise) b = (uint8_t)rng();
    std::vector<uint8_t> gz = {0x1F, 0x8B, 8, 0};
    gz.insert(gz.end(), noise.begin(), noise.begin() + 5000);
    std::vector<uint8_t> lowBinary(100000);
    for (size_t i = 0; i < lowBinary.size(); i++) lowBinary[i] = (uint8_t)(i % 7 == 0 ? rng() : 0);
    struct Case { const char* name; std::vector<uint8_t> data; const char* want; } cases[] = {
        {"json", bytes(bigJson), "json"},
        {"json with BOM", bytes("\xEF\xBB\xBF  {\"a\":1}"), "json"},
        {"json-xor (SIGNALIS key)", xorJson, "json-xor"},
        {"xml", bytes("<?xml version=\"1.0\"?><save><gold>5</gold></save>" + std::string(300, ' ')), "xml"},
        {"text", bytes(std::string(2000, 'a') + "\nlevel 3\n"), "text"},
        {"compressed", gz, "compressed"},
        {"encrypted", noise, "encrypted"},
        {"binary", lowBinary, "binary"},
    };
    for (auto& c : cases) {
        std::vector<uint8_t> head(c.data.begin(), c.data.begin() + std::min<size_t>(c.data.size(), 65536));
        std::string deep = scanFormat(c.data, nullptr, true), quick = scanFormat(head, nullptr, false);
        ok(deep == c.want && quick == c.want, std::string(c.name) + ": deep " + deep + ", quick " + quick);
    }
    ok(scanFormat(bytes("{broken"), nullptr, true) == "text" && scanFormat(bytes("{broken"), nullptr, false) == "json",
       "deep confirms by parsing, quick trusts the signature");
    ok(scanFormat({}, nullptr, false) == "empty", "empty file");

    // ---- a library of 30 games with big saves: only what can be copied (17 MB) is read whole
    Library lib;
    lib.games.push_back(Game());   // the Overview
    std::vector<uint8_t> json3mb = bytes("{\"data\":\"" + std::string(3u << 20, 'a') + "\"}");
    std::vector<uint8_t> blob20mb(20u << 20, 0x41);
    for (int i = 0; i < 30; i++) {
        Game g;
        g.id = 0x0100000000010000ULL + ((uint64_t)i << 16);
        g.name = "Game " + std::to_string(i);
        lib.games.push_back(g);
        g_saves[g.id]["save.json"] = json3mb;   // copyable size, until the 17 MB budget is spent
        g_saves[g.id]["big.dat"] = blob20mb;    // never copyable: start only
    }
    lib.games.push_back(Game());   // one game without a save
    lib.games.back().id = 0x0100000000FF0000ULL;
    makeDirs(plat::dataDir());
    ScanSummary sum;
    g_bytesRead = 0;
    ok(runCompatibilityScan(lib, nullptr, nullptr, sum), "scan ran: " + sum.error);
    ok(sum.games == 31 && sum.withSave == 30 && sum.draftable == 30, "every game named draftable (" + std::to_string(sum.draftable) + ")");
    ok(sum.bytesCopied == 5 * json3mb.size(), "5 saves of 3 MB copied (the 17 MB budget)");
    size_t limit = 6 * json3mb.size() + 60 * 65536;   // the copied ones (+ the one that no longer fits) whole, the rest by their start
    ok(g_bytesRead <= limit, "read " + std::to_string(g_bytesRead >> 20) + " MB, not the 690 MB of saves");
    std::vector<uint8_t> bundle;
    ok(readFile(sum.bundlePath, bundle), "bundle written");
    std::string b(bundle.begin(), bundle.end());
    size_t quick = 0;
    for (size_t p = b.find("\"quick\":true"); p != std::string::npos; p = b.find("\"quick\":true", p + 1)) quick++;
    ok(quick == 30 + 25, "files named from their start are marked quick (" + std::to_string(quick) + ")");
    std::vector<uint8_t> report;
    ok(readFile(plat::dataDir() + "/scan_report.txt", report) && std::string(report.begin(), report.end()).find(" ms\n") != std::string::npos,
       "report has timings");

    // ---- backup for sharing: every file, binary included, whole, no user id
    std::vector<ScanGame> pick = {sum.list[0], sum.list[7]};
    uint64_t raw = 0;
    std::string err;
    const std::string bpath = plat::dataDir() + "/backup.json";
    ok(writeSaveBackup(pick, bpath, raw, err), "backup written: " + err);
    ok(raw == 2 * (json3mb.size() + blob20mb.size()), "backup has every byte of both games");
    std::vector<uint8_t> bk;
    readFile(bpath, bk);
    std::string bs(bk.begin(), bk.end());
    ok(bs.find("\"backup\":true") != std::string::npos && bs.find("\"user\"") == std::string::npos, "marked backup, no user id");
    ok(bs.find("big.dat") != std::string::npos && bs.find("\"format\":\"text\"") != std::string::npos, "the 20 MB file is in it");
    ok(sum.list.size() == 30 && sum.list[0].bytes == json3mb.size() + blob20mb.size() && sum.list[0].files == 2, "scan lists games with sizes");
    ok(bs.find("unreadable") == std::string::npos && bs.find("game_version") == std::string::npos, "nothing more for a game of the scan");
    std::vector<ScanGame> one = {pick[0]};   // "Send this save" on a game's page
    one[0].version = 131072;
    one[0].unreadable = true;
    ok(writeSaveBackup(one, bpath, raw, err), "one game written: " + err);
    readFile(bpath, bk);
    bs.assign(bk.begin(), bk.end());
    ok(bs.find("\"game_version\":131072,\"unreadable\":true") != std::string::npos, "an unreadable save: said so, with the game's version");
    std::vector<ScanGame> missing = {ScanGame()};
    missing[0].name = "gone";
    ok(!writeSaveBackup(missing, bpath, raw, err) && !pathExists(bpath), "a save that can't be opened: error, no file left");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
