// Scan sharing core (share.cpp): the upload is the bundle, gzipped, with the user id emptied; collector answers.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_share.cpp source/share.cpp source/fileutil.cpp -x c source/cJSON.c -lz
// (writeSaveBackup and the platform calls are faked below)
#include "share.h"
#include <zlib.h>
#include <cstdio>
#include <string>
#include <vector>

// A fake console and collector for shareGames(): writeSaveBackup (scan.cpp) writes a small backup per batch, the
// collector answers 429 the first time, then ids.
static std::string g_dir = "/tmp/test_share_data";
std::string plat::dataDir() { return g_dir; }
uint64_t plat::now() { return 1; }
static int g_slept = 0, g_posts = 0;
void plat::sleepMs(int ms) { g_slept += ms; }
static std::vector<std::vector<std::string>> g_batches;   // names of the games in each backup written
bool writeSaveBackup(const std::vector<ScanGame>& games, const std::string& outPath, uint64_t& rawBytes, std::string& err) {
    std::vector<std::string> names;
    std::string json = "{\"format\":\"trophynx-scan\",\"backup\":true,\"games\":[]}";
    for (const ScanGame& g : games) names.push_back(g.name);
    g_batches.push_back(names);
    rawBytes = json.size();
    return writeFile(outPath, json) || (err = "cannot write", false);
}
int plat::httpPostFile(const std::string& url, const std::vector<std::string>&, const std::string& path, std::vector<uint8_t>& out,
                       ProgressFn, void*, std::string& err) {
    g_posts++;
    if (url.empty()) { err = "no url"; return 0; }
    std::vector<uint8_t> gz;
    if (!readFile(path, gz) || gz.size() < 2 || gz[0] != 0x1f || gz[1] != 0x8b) { err = "not gzip"; return 0; }
    std::string body = g_posts == 1 ? "{\"ok\":false,\"error\":\"too many uploads, try again later\"}"
                                    : "{\"ok\":true,\"id\":\"id" + std::to_string(g_posts) + "\"}";
    out.assign(body.begin(), body.end());
    return g_posts == 1 ? 429 : 200;
}

static int fails = 0;
static void ok(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }

static std::string gunzipFile(const std::string& path) {
    std::vector<uint8_t> in;
    if (!readFile(path, in)) return "<unreadable>";
    z_stream z = {};
    inflateInit2(&z, 15 + 16);
    std::string out;
    std::vector<char> buf(1 << 16);
    z.next_in = in.data();
    z.avail_in = (uInt)in.size();
    int r;
    do {
        z.next_out = (Bytef*)buf.data();
        z.avail_out = (uInt)buf.size();
        r = inflate(&z, Z_NO_FLUSH);
        out.append(buf.data(), buf.size() - z.avail_out);
    } while (r == Z_OK);
    inflateEnd(&z);
    return r == Z_STREAM_END ? out : "<bad gzip>";
}

int main() {
    // ---- address
    ok(shareUrlFrom("") == SHARE_URL_DEFAULT, "no update.json: built-in address");
    ok(shareUrlFrom("{\"share_url\":\"https://c.example/upload\"}") == "https://c.example/upload", "update.json share_url");
    ok(shareUrlFrom("{\"share_url\":\"\"}").empty(), "share_url \"\" turns sharing off");
    ok(shareUrlFrom("{\"share_url\":\"ftp://x\"}").empty(), "only http(s)");
    ok(shareUrlFrom("not json") == SHARE_URL_DEFAULT, "broken update.json: built-in address");

    // ---- upload: user emptied, everything else byte for byte, any size (several 64 KB chunks)
    std::string head = "{\"format\":\"trophynx-scan\",\"version\":1,\"app_version\":\"0.36.0\",\"generated\":5,\"user\":\"AB\\\"CD0123\",\"games\":[\n";
    std::string body;
    for (int i = 0; i < 4000; i++) body += ",{\"title_id\":\"0100000000000000\",\"name\":\"user\",\"files\":[{\"path\":\"\\\"user\\\":\\\"keep\\\"\",\"data_b64\":\"QUJD\"}]}";
    body[0] = ' ';
    std::string bundle = head + body + "]}\n";
    std::string expect = bundle;
    expect.replace(expect.find("AB\\\"CD0123"), 10, "");
    const char* in = "/tmp/test_share_bundle.json";
    const char* out = "/tmp/test_share_bundle.json.gz";
    ok(writeFile(in, bundle), "fixture written");
    uint64_t raw = 0, gz = 0;
    std::string err;
    ok(makeShareUpload(in, out, raw, gz, err), "upload made");
    ok(raw == expect.size() && gz > 0 && gz < raw / 4, "sizes (compressed)");
    std::string back = gunzipFile(out);
    ok(back == expect, "gunzipped = bundle without the user id");
    ok(back.find("\"user\":\"\"") != std::string::npos && back.find("\\\"user\\\":\\\"keep\\\"") != std::string::npos,
       "only the header's user is emptied");

    // ---- a bundle without a user field is sent as it is
    std::string noUser = "{\"format\":\"trophynx-scan\",\"games\":[{\"user\":\"stays\"}]}";
    writeFile(in, noUser);
    ok(makeShareUpload(in, out, raw, gz, err) && gunzipFile(out) == noUser, "no header user: unchanged");
    ok(!makeShareUpload("/nonexistent/x.json", out, raw, gz, err) && !err.empty(), "missing bundle: error");

    // ---- collector answers
    std::string e;
    ok(shareResponseId(200, "{\"ok\":true,\"id\":\"0123456789abcdef\"}", e) == "0123456789abcdef", "id read");
    e.clear();
    ok(shareResponseId(413, "{\"ok\":false,\"error\":\"scan too large\"}", e).empty() && e == "scan too large", "error read");
    e.clear();
    ok(shareResponseId(502, "<html>", e).empty() && e == "HTTP 502", "non-JSON answer");
    e.clear();
    ok(shareResponseId(200, "{\"ok\":true}", e).empty() && !e.empty(), "no id = failure");
    remove(in);
    remove(out);

    // ---- batches: in order, at most max bytes each, a game bigger than max left out
    std::vector<size_t> big;
    auto b = shareBatches({10, 10, 5, 30, 25, 1}, 25, &big);
    ok(b.size() == 3 && b[0] == std::vector<size_t>({0, 1, 2}) && b[1] == std::vector<size_t>({4}) && b[2] == std::vector<size_t>({5}),
       "batches of at most 25");
    ok(big == std::vector<size_t>({3}), "a game over the limit is left out");

    // ---- shareGames: backups per batch, gzipped, posted; 429 waits and retries; ids kept in shared_scans.txt
    makeDirs(g_dir);
    remove((g_dir + "/shared_scans.txt").c_str());
    writeFile(g_dir + "/update.json", "{\"share_url\":\"https://c.example/upload\"}");
    std::vector<ScanGame> games(4);
    const char* names[] = {"A", "B", "C", "D"};
    uint64_t sizes[] = {20ull << 20, 10ull << 20, 30ull << 20, 1ull << 20};
    for (int i = 0; i < 4; i++) { games[i].id = 0x0100000000010000ULL + i; games[i].name = names[i]; games[i].bytes = sizes[i]; }
    ShareResult r = shareGames(games, nullptr, nullptr);
    ok(g_batches.size() == 2 && g_batches[0] == std::vector<std::string>({"A"}) && g_batches[1] == std::vector<std::string>({"B", "D"}),
       "two uploads: A, then B + D (C is too big)");
    ok(g_slept == 20000 && g_posts == 3, "429: waited and sent again");
    ok(r.sentGames == 3 && r.ids == std::vector<std::string>({"id2", "id3"}), "3 games sent, 2 ids");
    ok(r.error.find("too big") != std::string::npos, "the game left out is reported");
    std::vector<uint8_t> log;
    std::string logs = readFile(g_dir + "/shared_scans.txt", log) ? std::string(log.begin(), log.end()) : "";
    ok(logs.find("id2  A") != std::string::npos && logs.find("id3  B, D") != std::string::npos, "ids written to shared_scans.txt");
    ok(!pathExists(g_dir + "/share_upload.json") && !pathExists(g_dir + "/share_upload.json.gz"), "temporary files removed");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
