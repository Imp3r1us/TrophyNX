// Scan sharing core (share.cpp): the upload is the bundle, gzipped, with the user id emptied; collector answers.
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_share.cpp source/share.cpp source/fileutil.cpp -x c source/cJSON.c -lz
#include "share.h"
#include <zlib.h>
#include <cstdio>
#include <string>
#include <vector>

// share.cpp's app half needs these; the test only uses the core.
std::string plat::dataDir() { return "/nonexistent"; }
int plat::httpPostFile(const std::string&, const std::vector<std::string>&, const std::string&, std::vector<uint8_t>&,
                       ProgressFn, void*, std::string& err) { err = "no network in tests"; return 0; }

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
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
