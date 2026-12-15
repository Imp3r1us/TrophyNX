#include "share.h"
#include "version.h"
#include "cJSON.h"
#include <zlib.h>
#include <cstdio>
#include <cstring>
#include <vector>

std::string shareUrlFrom(const std::string& text) {
    std::string url = SHARE_URL_DEFAULT;
    if (!text.empty()) {
        cJSON* root = cJSON_Parse(text.c_str());
        cJSON* u = root ? cJSON_GetObjectItem(root, "share_url") : nullptr;
        if (cJSON_IsString(u) && u->valuestring) url = u->valuestring;
        cJSON_Delete(root);
    }
    if (url.compare(0, 8, "https://") != 0 && url.compare(0, 7, "http://") != 0) return "";
    return url;
}

// The header the scan writes first: {"format":...,"user":"<key>","games":[ ... Empties the user value in place.
static void blankUser(std::vector<char>& head) {
    std::string s(head.begin(), head.end());
    size_t games = s.find("\"games\"");
    size_t u = s.find("\"user\":");
    if (u == std::string::npos || (games != std::string::npos && u > games)) return;
    size_t q = u + 7;
    while (q < s.size() && (s[q] == ' ' || s[q] == '\t')) q++;
    if (q >= s.size() || s[q] != '"') return;
    size_t e = q + 1;
    while (e < s.size() && s[e] != '"') e += s[e] == '\\' ? 2 : 1;
    if (e >= s.size()) return;
    s.erase(q + 1, e - q - 1);
    head.assign(s.begin(), s.end());
}

bool makeShareUpload(const std::string& bundlePath, const std::string& outPath, uint64_t& rawBytes, uint64_t& gzBytes,
                     std::string& err) {
    rawBytes = gzBytes = 0;
    FILE* in = fopen(bundlePath.c_str(), "rb");
    if (!in) { err = "cannot open " + bundlePath; return false; }
    FILE* out = fopen(outPath.c_str(), "wb");
    if (!out) { fclose(in); err = "cannot write " + outPath; return false; }
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {   // +16: gzip
        fclose(in); fclose(out); remove(outPath.c_str());
        err = "zlib init failed";
        return false;
    }
    const size_t CHUNK = 64 * 1024;
    std::vector<char> buf(CHUNK);
    std::vector<unsigned char> zout(CHUNK);
    bool first = true, ok = true;
    for (;;) {
        buf.resize(CHUNK);
        size_t n = fread(buf.data(), 1, CHUNK, in);
        buf.resize(n);
        if (first) { blankUser(buf); first = false; }
        rawBytes += buf.size();
        bool last = n < CHUNK;
        z.next_in = (Bytef*)buf.data();
        z.avail_in = (uInt)buf.size();
        int r;
        do {
            z.next_out = zout.data();
            z.avail_out = (uInt)zout.size();
            r = deflate(&z, last ? Z_FINISH : Z_NO_FLUSH);
            if (r == Z_STREAM_ERROR) { ok = false; break; }
            size_t have = zout.size() - z.avail_out;
            if (have && fwrite(zout.data(), 1, have, out) != have) { ok = false; break; }
            gzBytes += have;
        } while (z.avail_out == 0);
        if (!ok || last) break;
    }
    if (ferror(in)) ok = false;
    deflateEnd(&z);
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (!ok) { remove(outPath.c_str()); err = "cannot compress the scan"; }
    return ok;
}

std::string shareResponseId(int status, const std::string& body, std::string& err) {
    std::string id;
    cJSON* root = cJSON_Parse(body.c_str());
    cJSON* okj = root ? cJSON_GetObjectItem(root, "ok") : nullptr;
    cJSON* idj = root ? cJSON_GetObjectItem(root, "id") : nullptr;
    cJSON* ej = root ? cJSON_GetObjectItem(root, "error") : nullptr;
    if (status == 200 && cJSON_IsTrue(okj) && cJSON_IsString(idj) && idj->valuestring && idj->valuestring[0])
        id = idj->valuestring;
    else if (cJSON_IsString(ej) && ej->valuestring) err = ej->valuestring;
    else err = status ? "HTTP " + std::to_string(status) : "no answer";
    cJSON_Delete(root);
    return id;
}

std::string shareUrl() {
    std::vector<uint8_t> b;
    std::string text;
    if (readFile(plat::dataDir() + "/update.json", b)) text.assign(b.begin(), b.end());
    return shareUrlFrom(text);
}

bool shareScan(const std::string& bundlePath, plat::ProgressFn progress, void* ctx, std::string& id, std::string& err) {
    id.clear();
    std::string url = shareUrl();
    if (url.empty()) { err = "sharing is off"; return false; }
    std::string gz = bundlePath + ".share.gz";
    uint64_t raw = 0, packed = 0;
    if (!makeShareUpload(bundlePath, gz, raw, packed, err)) return false;
    std::vector<std::string> headers = {"Content-Type: application/gzip", "Expect:",
                                        "X-TrophyNX-Version: " APP_VERSION};
    std::vector<uint8_t> resp;
    int status = plat::httpPostFile(url, headers, gz, resp, progress, ctx, err);
    remove(gz.c_str());
    if (status == 0) return false;
    id = shareResponseId(status, std::string(resp.begin(), resp.end()), err);
    return !id.empty();
}
