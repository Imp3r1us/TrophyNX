#include "scan.h"
#include "byml.h"
#include "json_doc.h"
#include "save_formats.h"
#include "cJSON.h"
#include "platform.h"
#include "version.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

static const size_t MAX_FILE_COPY = 4u << 20;    // copy readable saves up to 4 MB each (Odyssey: 2,097,164 bytes)...
static const size_t MAX_TOTAL_COPY = 17u << 20;  // ...and 17 MB in all (bundle < 25 MB once base64-encoded: GitHub web upload limit)
static const size_t HEAD_BYTES = 64u << 10;      // files that won't be copied: only their start is read, to name the format
static const size_t OUT_BUFFER = 256u << 10;     // bundle written in big blocks (small SD writes are slow on the Switch)

static uint64_t msNow() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Does the text start like JSON once XORed with key? (checks the first bytes only, before copying the whole file)
static bool xorLooksJson(const std::vector<uint8_t>& d, const std::string& k) {
    for (size_t i = 0; i < d.size() && i < 64; i++) {
        uint8_t c = d[i] ^ (uint8_t)k[i % k.size()];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        return c == '{' || c == '[';
    }
    return false;
}

static double entropyOf(const std::vector<uint8_t>& d, size_t n) {
    if (!n) return 0;
    size_t cnt[256] = {0};
    for (size_t i = 0; i < n; i++) cnt[d[i]]++;
    double h = 0;
    for (size_t c : cnt) if (c) { double p = (double)c / n; h -= p * std::log2(p); }
    return h;
}

// Signature only (the start of a file the scan won't copy): same names as the deep checks, nothing parsed.
static std::string quickTreeFormat(const std::vector<uint8_t>& data) {
    const uint8_t* p = data.data();
    size_t n = data.size();
    for (size_t b : {(size_t)0, (size_t)0x10})
        if (n >= b + 0x10 && ((p[b] == 'Y' && p[b + 1] == 'B') || (p[b] == 'B' && p[b + 1] == 'Y'))) return "byml";
    if (isDrifter(p, n)) return "drifter";
    if (isFez(p, n)) return "fez";
    if (isMhrise(p, n)) return "mhrise";
    if (isDeltarune(p, n)) return "deltarune";
    if (isSgb(p, n)) return "sgb";
    if (isGvas(p, n)) return "gvas";
    if (isNrbf(p, n)) return "nrbf";
    if (isRpgMaker(p, n)) return "rpgmaker";
    size_t s = 0;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) s = 3;
    while (s < n && (p[s] == ' ' || p[s] == '\t' || p[s] == '\r' || p[s] == '\n')) s++;
    if (s < n && (p[s] == '{' || p[s] == '[')) return "json";
    if (n >= 64) for (const std::string& k : knownXorKeys()) if (xorLooksJson(data, k)) return "json-xor";
    if (isGameMaker(p, n)) return "gamemaker";
    return "";
}

// Whole file: a tree format is named only once its reader parses it.
static std::string deepTreeFormat(const std::vector<uint8_t>& data) {
    for (size_t b : {(size_t)0, (size_t)0x10}) {   // BYML at 0 or 0x10
        if (data.size() >= b + 0x10 && ((data[b] == 'Y' && data[b + 1] == 'B') || (data[b] == 'B' && data[b + 1] == 'Y'))) {
            BymlDoc d;
            std::vector<uint8_t> copy(data);
            if (d.parse(std::move(copy))) return "byml";
        }
    }
    std::string err;
    if (isDrifter(data.data(), data.size())) {   // The Drifter Save<n>.sav (gzip of .NET streams), before the plain .NET reader
        cJSON* t = drifterToJson(data.data(), data.size(), err);
        if (t) { cJSON_Delete(t); return "drifter"; }
    }
    if (isFez(data.data(), data.size())) return "fez";   // FEZ SaveSlot<n> (isFez reads it whole)
    if (isMhrise(data.data(), data.size())) return "mhrise";   // Monster Hunter Rise data00<n>Slot.bin
    if (isDeltarune(data.data(), data.size())) {   // DELTARUNE deltarune.sav (JSON of GameMaker text files)
        cJSON* t = deltaruneToJson(data.data(), data.size(), err);
        if (t) { cJSON_Delete(t); return "deltarune"; }
    }
    if (isSgb(data.data(), data.size())) {   // Supergiant (Hades)
        cJSON* t = sgbToJson(data.data(), data.size(), err);
        if (t) { cJSON_Delete(t); return "sgb"; }
    }
    if (isGvas(data.data(), data.size()) || isNrbf(data.data(), data.size())) {   // Unreal / .NET (Unity) saves
        bool gv = isGvas(data.data(), data.size());
        cJSON* t = gv ? gvasToJson(data.data(), data.size(), err) : nrbfToJson(data.data(), data.size(), err);
        if (t) { cJSON_Delete(t); return gv ? "gvas" : "nrbf"; }
    }
    if (isRpgMaker(data.data(), data.size())) {   // RPG Maker MV (LZString base64) / MZ (zlib) / plain JsonEx
        cJSON* t = rpgMakerToJson(data.data(), data.size(), err);
        if (t) { cJSON_Delete(t); return "rpgmaker"; }
    }
    size_t s = 0;
    if (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) s = 3;
    while (s < data.size() && (data[s] == ' ' || data[s] == '\t' || data[s] == '\r' || data[s] == '\n')) s++;
    if (s < data.size() && (data[s] == '{' || data[s] == '[')) {
        JsonDoc j;
        std::vector<uint8_t> copy(data);
        if (j.parse(std::move(copy))) return "json";
    }
    {   // text XORed with a known key (SIGNALIS lstr.replika): copied as is, the Save Lab finds the key again
        size_t n = std::min<size_t>(data.size(), 65536), hi = 0;
        for (size_t i = 0; i < n; i++) if (data[i] >= 0x80) hi++;
        if (data.size() >= 64 && hi <= n / 100) {
            for (const std::string& k : knownXorKeys()) {
                if (!xorLooksJson(data, k)) continue;   // most text files: no copy of the whole file per key
                std::vector<uint8_t> copy(data);
                for (size_t i = 0; i < copy.size(); i++) copy[i] ^= (uint8_t)k[i % k.size()];
                JsonDoc j;
                if (j.parse(std::move(copy))) return "json-xor";
            }
        }
    }
    if (isGameMaker(data.data(), data.size())) return "gamemaker";   // INI / base64 INI / ds_list-ds_map hex lines
    return "";
}

std::string scanFormat(const std::vector<uint8_t>& data, double* entropyOut, bool deep) {
    size_t n = std::min<size_t>(data.size(), 65536);
    double e = entropyOf(data, n);
    if (entropyOut) *entropyOut = e;
    if (data.empty()) return "empty";
    std::string tree = deep ? deepTreeFormat(data) : quickTreeFormat(data);
    if (!tree.empty()) return tree;
    size_t s = 0;
    if (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) s = 3;
    while (s < data.size() && (data[s] == ' ' || data[s] == '\t' || data[s] == '\r' || data[s] == '\n')) s++;
    const uint8_t* p = data.data();
    if (data.size() >= 4) {
        if ((p[0] == 0x78 && (p[1] == 0x01 || p[1] == 0x5E || p[1] == 0x9C || p[1] == 0xDA)) ||
            (p[0] == 0x28 && p[1] == 0xB5 && p[2] == 0x2F && p[3] == 0xFD) || (p[0] == 0x1F && p[1] == 0x8B) ||
            (p[0] == 0x04 && p[1] == 0x22 && p[2] == 0x4D && p[3] == 0x18) || (p[0] == 'Y' && p[1] == 'a' && p[2] == 'z' && p[3] == '0') ||
            (p[0] == 'P' && p[1] == 'K' && p[2] == 3 && p[3] == 4))
            return "compressed";
    }
    size_t printable = 0;
    for (size_t i = 0; i < n; i++) { uint8_t c = data[i]; if (c == 9 || c == 10 || c == 13 || (c >= 32 && c != 127)) printable++; }
    if (n && printable >= n * 97 / 100 && e < 6.5) return s < data.size() && data[s] == '<' ? "xml" : "text";
    if (e >= 7.6) return "encrypted";
    return "binary";
}

std::string scanVerdict(const std::vector<std::string>& formats, bool hasReader) {
    if (hasReader) return "supported";
    if (formats.empty()) return "no-save";
    bool tree = false, text = false, binary = false;
    for (const std::string& f : formats) {
        if (f == "json" || f == "json-xor" || f == "byml" || f == "gvas" || f == "nrbf" || f == "sgb" || f == "deltarune" || f == "drifter" || f == "fez" || f == "mhrise" ||
            f == "rpgmaker" || f == "gamemaker") tree = true;
        else if (f == "xml" || f == "text") text = true;
        else if (f == "binary") binary = true;
    }
    if (tree) return "draftable";
    if (text) return "text";
    if (binary) return "binary";
    return "encrypted";
}

// ------------------------------------------------------------------ streaming JSON writer
static void jstr(FILE* f, const std::string& s) {
    fputc('"', f);
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}
static void b64(FILE* f, const std::vector<uint8_t>& d) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char buf[4096];
    size_t o = 0;
    for (size_t i = 0; i < d.size(); i += 3) {
        uint32_t v = d[i] << 16 | (i + 1 < d.size() ? d[i + 1] << 8 : 0) | (i + 2 < d.size() ? d[i + 2] : 0);
        buf[o++] = T[v >> 18 & 63];
        buf[o++] = T[v >> 12 & 63];
        buf[o++] = i + 1 < d.size() ? T[v >> 6 & 63] : '=';
        buf[o++] = i + 2 < d.size() ? T[v & 63] : '=';
        if (o >= sizeof(buf) - 4) { fwrite(buf, 1, o, f); o = 0; }
    }
    fwrite(buf, 1, o, f);
}

bool writeSaveBackup(const std::vector<ScanGame>& games, const std::string& outPath, uint64_t& rawBytes, std::string& err) {
    rawBytes = 0;
    FILE* f = fopen(outPath.c_str(), "wb");
    if (!f) { err = "cannot write " + outPath; return false; }
    std::vector<char> outBuf(OUT_BUFFER);
    setvbuf(f, outBuf.data(), _IOFBF, outBuf.size());
    fprintf(f, "{\"format\":\"trophynx-scan\",\"version\":1,\"backup\":true,\"app_version\":\"%s\",\"generated\":%llu,\"games\":[\n",
            APP_VERSION, (unsigned long long)plat::now());
    bool ok = true;
    for (size_t gi = 0; gi < games.size() && ok; gi++) {
        const ScanGame& g = games[gi];
        if (!plat::openSave(g.id)) { err = g.name + ": " + plat::lastError(); ok = false; break; }
        char idhex[17];
        snprintf(idhex, sizeof(idhex), "%016llX", (unsigned long long)g.id);
        fputs(gi ? ",\n{\"title_id\":" : "{\"title_id\":", f); jstr(f, idhex);
        fputs(",\"name\":", f); jstr(f, g.name);
        fputs(",\"reader\":", f); jstr(f, g.reader);
        fputs(",\"verdict\":", f); jstr(f, g.verdict);
        if (g.version) fprintf(f, ",\"game_version\":%u", g.version);
        if (g.unreadable) fputs(",\"unreadable\":true", f);
        fputs(",\"files\":[", f);
        std::vector<std::pair<std::string, uint64_t>> list;
        plat::listSaveFiles(list);
        for (size_t i = 0; i < list.size(); i++) {
            std::vector<uint8_t> data;
            if (!plat::readSaveFile(list[i].first, data)) { err = g.name + ": cannot read " + list[i].first; ok = false; break; }
            double ent = 0;
            std::string fmt = scanFormat(data, &ent, data.size() <= MAX_FILE_COPY);
            fputs(i ? ",{\"path\":" : "{\"path\":", f); jstr(f, list[i].first);
            fprintf(f, ",\"size\":%llu,\"format\":\"%s\",\"entropy\":%.2f,\"data_b64\":\"", (unsigned long long)data.size(), fmt.c_str(), ent);
            b64(f, data);
            fputs("\"}", f);
            rawBytes += data.size();
        }
        plat::closeSave();
        fputs("]}", f);
    }
    fputs("\n]}\n", f);
    if (ferror(f)) { ok = false; if (err.empty()) err = "write error (SD card full?)"; }
    fclose(f);
    if (!ok) remove(outPath.c_str());
    return ok;
}

bool runCompatibilityScan(Library& lib, plat::ProgressFn progress, void* ctx, ScanSummary& out) {
    out = ScanSummary();
    std::string dir = plat::dataDir();
    out.bundlePath = dir + "/scan_bundle.json";
    std::string tmp = out.bundlePath + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) { out.error = "cannot write " + tmp; return false; }
    std::vector<char> outBuf(OUT_BUFFER);
    setvbuf(f, outBuf.data(), _IOFBF, outBuf.size());
    const uint64_t t0 = msNow();
    std::string report = "Compatibility scan (TrophyNX " APP_VERSION ")\n"
                         "supported = save-based set exists | draftable = JSON (also XORed)/BYML/GVAS/NRBF, drafts can be generated | text = XML/text, reader needed\n"
                         "binary = needs captures in Save Lab | encrypted = compressed or encrypted, not readable | no-save = nothing to read\n\n";
    fprintf(f, "{\"format\":\"trophynx-scan\",\"version\":1,\"app_version\":\"%s\",\"generated\":%llu,\"user\":",
            APP_VERSION, (unsigned long long)plat::now());
    jstr(f, plat::userKey());
    fputs(",\"games\":[\n", f);
    int total = (int)lib.games.size() - 1, done = 0;
    bool firstGame = true;
    for (size_t gi = 1; gi < lib.games.size(); gi++) {
        Game& g = lib.games[gi];
        if (progress) progress(done++, total, ctx);
        const uint64_t tg = msNow();
        out.games++;
        std::vector<std::string> formats;
        char idhex[17];
        snprintf(idhex, sizeof(idhex), "%016llX", (unsigned long long)g.id);
        fputs(firstGame ? "" : ",\n", f);
        firstGame = false;
        fputs("{\"title_id\":", f); jstr(f, idhex);
        fputs(",\"name\":", f); jstr(f, g.name);
        fputs(",\"reader\":", f); jstr(f, g.reader);
        std::string files, err;
        uint64_t gameBytes = 0;
        int gameFiles = 0;
        if (!plat::openSave(g.id)) {
            err = plat::lastError();
        } else {
            std::vector<std::pair<std::string, uint64_t>> list;
            plat::listSaveFiles(list);
            out.withSave++;
            fputs(",\"files\":[", f);
            bool firstFile = true;
            for (auto& e : list) {
                gameBytes += e.second;
                gameFiles++;
                std::vector<uint8_t> data;
                std::string fmt = "binary";
                double ent = 0;
                // A file that can still be copied is read whole and its format confirmed by parsing it. Any other
                // (too big, or the copy budget is spent) only has its start read and named from its signature:
                // the scan's work stays bounded however many games and saves there are.
                bool deep = e.second <= MAX_FILE_COPY && out.bytesCopied + e.second <= MAX_TOTAL_COPY;
                bool loaded = deep ? plat::readSaveFile(e.first, data) : plat::readSaveFileHead(e.first, HEAD_BYTES, data);
                if (loaded) fmt = scanFormat(data, &ent, deep);
                formats.push_back(fmt);
                fputs(firstFile ? "" : ",", f);
                firstFile = false;
                fputs("{\"path\":", f); jstr(f, e.first);
                fprintf(f, ",\"size\":%llu,\"format\":\"%s\",\"entropy\":%.2f", (unsigned long long)e.second, fmt.c_str(), ent);
                if (loaded && !deep) fputs(",\"quick\":true", f);   // named from its start only
                bool readable = fmt == "json" || fmt == "json-xor" || fmt == "byml" || fmt == "gvas" || fmt == "nrbf" || fmt == "sgb" || fmt == "deltarune" || fmt == "drifter" || fmt == "fez" || fmt == "mhrise" || fmt == "rpgmaker" || fmt == "gamemaker" || fmt == "xml" || fmt == "text";
                if (loaded && deep && readable && data.size() <= MAX_FILE_COPY && out.bytesCopied + data.size() <= MAX_TOTAL_COPY) {
                    fputs(",\"data_b64\":\"", f); b64(f, data); fputc('"', f);
                    out.bytesCopied += data.size();
                } else if (readable) fputs(",\"skipped\":\"size limit\"", f);
                fputc('}', f);
                char line[160];
                snprintf(line, sizeof(line), "    %s  %llu bytes  %s%s\n", e.first.c_str(), (unsigned long long)e.second, fmt.c_str(),
                         loaded && !deep ? " (from its start)" : "");
                files += line;
            }
            fputc(']', f);
            plat::closeSave();
        }
        std::string verdict = err.empty() ? scanVerdict(formats, !g.reader.empty()) : "no-save";
        if (err.empty() && gameFiles > 0) {
            ScanGame sg;
            sg.id = g.id; sg.name = g.name; sg.reader = g.reader; sg.verdict = verdict; sg.bytes = gameBytes; sg.files = gameFiles;
            out.list.push_back(sg);
        }
        if (verdict == "supported") out.supported++; else if (verdict == "draftable") out.draftable++;
        else if (verdict == "text") out.text++; else if (verdict == "binary") out.binary++; else if (verdict == "encrypted") out.encrypted++;
        fputs(",\"verdict\":", f); jstr(f, verdict);
        if (!err.empty()) { fputs(",\"error\":", f); jstr(f, err); }
        fputc('}', f);
        report += std::string(idhex) + "  " + g.name + "  ->  " + verdict + (g.reader.empty() ? "" : " (" + g.reader + ")") + (err.empty() ? "" : "  [" + err + "]") +
                  "  " + std::to_string((unsigned long long)(msNow() - tg)) + " ms\n" + files;
    }
    fputs("\n]}\n", f);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) { out.error = "write error (SD card full?)"; remove(tmp.c_str()); return false; }
    remove(out.bundlePath.c_str());
    if (rename(tmp.c_str(), out.bundlePath.c_str()) != 0) { out.error = "cannot rename " + tmp; return false; }
    char sum[256];
    snprintf(sum, sizeof(sum), "\n%d games, %d with a save: %d supported, %d draftable, %d text, %d binary, %d encrypted. %zu KB of saves copied. %.1f s.\n",
             out.games, out.withSave, out.supported, out.draftable, out.text, out.binary, out.encrypted, out.bytesCopied / 1024, (msNow() - t0) / 1000.0);
    report += sum;
    std::vector<uint8_t> rb(report.begin(), report.end());
    FILE* r = fopen((dir + "/scan_report.txt").c_str(), "wb");
    if (r) { fwrite(rb.data(), 1, rb.size(), r); fclose(r); }
    if (progress) progress(total, total, ctx);
    return true;
}
