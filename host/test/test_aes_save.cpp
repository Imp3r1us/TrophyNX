// AES-ECB wrapped saves (SMT V, Sifu): decrypting, the key search in the game's NSO, and the whole flow through a
// game definition with "decrypt". Fixtures: tools/savelab/test/fixtures/aes (made by make_aes_fixtures.py, DUMMY key).
// g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_aes_save.cpp source/rules.cpp source/memrules.cpp source/fileutil.cpp source/save_formats.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_aes_save
#include "rules.h"
#include "save_formats.h"
#include "platform.h"
#include "cJSON.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unistd.h>

static int fails = 0;
static void check(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static std::vector<uint8_t> slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static const std::string FX = "tools/savelab/test/fixtures/aes/";

static ByteReader readerOf(const std::vector<uint8_t>& d) {
    return [&d](uint64_t off, void* buf, size_t n) {
        if (off > d.size() || n > d.size() - off) return false;
        memcpy(buf, d.data() + off, n);
        return true;
    };
}
static std::vector<uint8_t> hexv(const char* h) {
    std::vector<uint8_t> o;
    for (; h[0] && h[1]; h += 2) { unsigned v = 0; sscanf(h, "%2x", &v); o.push_back((uint8_t)v); }
    return o;
}

class DirSource : public SaveSource {
public:
    std::string dir;
    bool stream = false;
    bool open(uint64_t) override { return true; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool streaming() const override { return stream; }
    bool fileSize(const std::string& rel, uint64_t& size) override {
        std::vector<uint8_t> b = slurp(dir + rel);
        size = b.size();
        return !b.empty();
    }
    bool readAt(const std::string& rel, uint64_t off, void* buf, size_t len) override {
        std::vector<uint8_t> b = slurp(dir + rel);
        if (off > b.size() || len > b.size() - off) return false;
        memcpy(buf, b.data() + off, len);
        return true;
    }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        out = slurp(dir + rel);
        return !out.empty();
    }
};

int main() {
    std::vector<uint8_t> kb = slurp(FX + "key.txt");
    std::string key(kb.begin(), kb.end());
    while (!key.empty() && (key.back() == '\n' || key.back() == '\r')) key.pop_back();
    std::vector<uint8_t> props = slurp(FX + "props.sav"), gv = slurp(FX + "gvas.sav");
    check(key.size() == 32 && props.size() == 128 && gv.size() == 240, "fixtures: dummy key and saves");

    // ---- FIPS-197 known answers (ciphertexts of 00112233..ff)
    {
        std::vector<uint8_t> out(16);
        struct Kat { const char* key; const char* ct; const char* name; };
        const Kat kat[] = {
            {"000102030405060708090a0b0c0d0e0f", "69c4e0d86a7b0430d8cdb78070b4c55a", "AES-128"},
            {"000102030405060708090a0b0c0d0e0f1011121314151617", "dda97ca4864cdfe06eaf70a0ec0d7191", "AES-192"},
            {"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", "8ea2b7ca516745bfeafc49904b496089", "AES-256"}};
        std::vector<uint8_t> pt = hexv("00112233445566778899aabbccddeeff");
        for (const Kat& k : kat) {
            std::vector<uint8_t> kk = hexv(k.key), ct = hexv(k.ct);
            char m[64];
            snprintf(m, sizeof m, "FIPS-197 %s", k.name);
            check(aesEcbDecrypt(kk.data(), kk.size(), ct.data(), 16, out.data()) && out == pt, m);
        }
        check(!aesEcbDecrypt((const uint8_t*)"short", 5, pt.data(), 16, out.data()), "a key of 5 bytes is refused");
    }

    // ---- key check and unwrap
    check(aesSaveKeyOk(props.data(), props.size(), key, 20, true) && !aesSaveKeyOk(props.data(), props.size(), "dummy" + key.substr(5), 20, true),
          "right key accepted, wrong key refused (headerless)");
    check(aesSaveKeyOk(gv.data(), gv.size(), key, 64, false) && !aesSaveKeyOk(gv.data(), gv.size(), key, 64, true) &&
              !aesSaveKeyOk(props.data(), props.size(), key, 64, false),
          "GVAS and bare property list are told apart");
    {
        std::vector<uint8_t> d = props;
        std::string err;
        check(aesSaveUnwrap(d, key, 20, true, err), "unwrap: headerless save");
        cJSON* t = gvasToJson(d.data(), d.size(), err);
        check(t && cJSON_IsTrue(cJSON_GetObjectItem(t, "bTutoFinished")) && cJSON_GetObjectItem(t, "KillCount")->valueint == 42,
              "headerless: made-up header, properties read");
        cJSON_Delete(t);
        d = gv;
        check(aesSaveUnwrap(d, key, 64, false, err), "unwrap: save after a 64-byte header");
        t = gvasToJson(d.data(), d.size(), err);
        check(t && cJSON_GetObjectItem(t, "KillCount")->valueint == 42, "GVAS save: properties read");
        cJSON_Delete(t);
        d = props;
        err.clear();
        check(!aesSaveUnwrap(d, std::string(32, 'x'), 20, true, err) && !err.empty(), "unwrap: wrong key refused");
        d.assign(10, 0);
        check(!aesSaveUnwrap(d, key, 20, true, err), "unwrap: file shorter than the header refused");
    }

    // ---- key search in the NSO (stored and LZ4-compressed segments)
    for (const char* n : {"main_plain.nso", "main_lz4.nso"}) {
        std::vector<uint8_t> nso = slurp(FX + n);
        std::string a, b;
        bool fa = aesSaveFindKeyIn(readerOf(nso), nso.size(), props.data(), props.size(), 20, true, a);
        bool fb = aesSaveFindKeyIn(readerOf(nso), nso.size(), gv.data(), gv.size(), 64, false, b);
        char m[64];
        snprintf(m, sizeof m, "key found in %s", n);
        check(fa && fb && a == key && b == key, m);
    }
    {
        std::vector<uint8_t> nso = slurp(FX + "main_nokey.nso"), junk(4096, 7);
        std::string a;
        check(!aesSaveFindKeyIn(readerOf(nso), nso.size(), props.data(), props.size(), 20, true, a), "no key in the NSO: not found");
        check(!aesSaveFindKeyIn(readerOf(junk), junk.size(), props.data(), props.size(), 20, true, a), "not an NSO: not found");
        nso.resize(nso.size() / 2);
        check(!aesSaveFindKeyIn(readerOf(nso), nso.size(), props.data(), props.size(), 20, true, a), "truncated NSO: not found, no crash");
    }

    // ---- the whole flow through a definition
    const std::string def =
        "{\"title_id\":\"01007B5017A12000\",\"name\":\"AES test\",\"reader\":\"gvas\",\"key_file\":\"aestest.txt\","
        "\"decrypt\":\"aes-ecb\",\"decrypt_skip\":20,\"decrypt_headerless\":true,"
        "\"save_files\":[\"props.sav\"],\"achievements\":[{\"id\":\"kills\",\"name\":\"Kills\",\"desc\":\"\",\"points\":5,"
        "\"rule\":{\"type\":\"flag\",\"path\":\"KillCount\",\"target\":40}}]}";
    GameDef gd;
    std::string err;
    check(parseGameDef(def.c_str(), gd, err) && gd.decrypt == "aes-ecb" && gd.decryptSkip == 20 && gd.decryptHeaderless,
          "definition with decrypt fields");
    const std::string tmp = "aes_test_keys";
    makeDirs(tmp);
    remove((tmp + "/aestest.txt").c_str());
    setSaveKeyDir(tmp);
    setSaveKeySearchDirs({});
    std::vector<uint8_t> nso = slurp(FX + "main_lz4.nso");
    int opens = 0;
    std::string openedRel;
    setSaveKeyGameReader([&](uint64_t tid, const std::string& rel, GameFile& out, std::string& why) {
        opens++;
        openedRel = rel;
        if (tid != 0x01007B5017A12000ULL) { why = "wrong title"; return false; }
        out.size = nso.size();
        out.read = readerOf(nso);
        out.close = [] {};
        return true;
    });
    DirSource src;
    src.dir = FX;
    {
        // the live module (streaming) never searches the game's code: no key file -> needs a key
        src.stream = true;
        Game g;
        g.id = gd.id;
        applyGameDef(g, gd);
        evaluateSave(g, src);
        check(opens == 0 && g.saveStatus == SaveStatus::NeedsKey, "module: no key file, no search of the game's code");
    }
    {
        src.stream = false;
        Game g;
        g.id = gd.id;
        applyGameDef(g, gd);
        evaluateSave(g, src);
        std::vector<uint8_t> written = slurp(tmp + "/aestest.txt");
        check(opens == 1 && openedRel == "exefs:main", "app: exefs main opened from the installed game");
        check(std::string(written.begin(), written.end()) == key, "app: key found and key file written");
        check(g.saveStatus == SaveStatus::Ok && !g.achs.empty() && g.achs[0].value == 42, "app: save decrypted and read at once");
    }
    {
        // key file now there: the module reads the encrypted save with it (whole file, not in pieces)
        src.stream = true;
        Game g;
        g.id = gd.id;
        applyGameDef(g, gd);
        evaluateSave(g, src);
        check(opens == 1 && g.saveStatus == SaveStatus::Ok && !g.achs.empty() && g.achs[0].value == 42, "module: reads the save with the key file");
    }
    // ---- a copied "main" in the keys folder (the system refuses the app the game's ExeFS): another game's main first in the
    // list must not stop the search; <TITLEID>.main and a folder named after the title are found too
    {
        setSaveKeyGameReader(nullptr);
        const std::string dumps = "aes_test_dumps";
        makeDirs(dumps);
        makeDirs(dumps + "/other");
        auto put = [](const std::string& path, const std::vector<uint8_t>& d) { FILE* f = fopen(path.c_str(), "wb"); if (f) { fwrite(d.data(), 1, d.size(), f); fclose(f); } };
        put(dumps + "/other/main", slurp(FX + "main_nokey.nso"));       // another game's file
        put(dumps + "/01007B5017A12000.main", slurp(FX + "main_lz4.nso"));
        setSaveKeySearchDirs({dumps});
        remove((tmp + "/aestest.txt").c_str());
        src.stream = false;
        Game g;
        g.id = gd.id;
        applyGameDef(g, gd);
        evaluateSave(g, src);
        std::vector<uint8_t> written = slurp(tmp + "/aestest.txt");
        check(std::string(written.begin(), written.end()) == key && g.saveStatus == SaveStatus::Ok, "copied <TITLEID>.main found next to another game's main");
        bool hint = false;
        for (const std::string& l : g.debug) if (l.find("you can delete it") != std::string::npos) hint = true;
        check(hint, "the log says the copied file can be deleted");
        remove((dumps + "/other/main").c_str());
        remove((dumps + "/01007B5017A12000.main").c_str());
        rmdir((dumps + "/other").c_str());
        put(dumps + "/main", slurp(FX + "main_lz4.nso"));
        remove((tmp + "/aestest.txt").c_str());
        Game g2;
        g2.id = gd.id;
        applyGameDef(g2, gd);
        evaluateSave(g2, src);
        check(g2.saveStatus == SaveStatus::Ok, "a plain \"main\" is found too");
        remove((dumps + "/main").c_str());
        rmdir(dumps.c_str());
        setSaveKeySearchDirs({});
    }

    // ---- xorshift128 (JoJo): known keystream, then the whole flow with the binary_le reader, app and module
    {
        std::vector<uint8_t> z(16, 0);
        xorshift128Crypt(z.data(), z.size(), 0x0565545A);
        check(z == hexv("cdd2571b88e2d2a1d90e93f32d83f9ae"), "xorshift128: keystream of the game seed");
        std::vector<uint8_t> xs = slurp(FX + "xorshift.sav"), p = xs;
        xorshift128Crypt(p.data(), p.size(), 0x0565545A);
        uint32_t v = 0;
        memcpy(&v, &p[0x20], 4);
        check(xs.size() == 75 && p[0] == 3 && v == 1234 && p[73] == 7 && p[74] == 8, "xorshift128: save decrypted, odd length kept");
        xorshift128Crypt(p.data(), p.size(), 0x0565545A);
        check(p == xs, "xorshift128: same call encrypts back");
        const std::string xdef =
            "{\"title_id\":\"010017A0128C4000\",\"name\":\"XS test\",\"reader\":\"binary_le\",\"file_size\":75,"
            "\"decrypt\":\"xorshift128\",\"decrypt_seed\":\"0x0565545A\",\"save_files\":[\"xorshift.sav\"],"
            "\"achievements\":[{\"id\":\"v\",\"name\":\"V\",\"desc\":\"\",\"points\":5,"
            "\"rule\":{\"type\":\"flag\",\"offset\":\"0x20\",\"size\":4,\"target\":1000,\"max\":100000}}]}";
        GameDef xd;
        std::string xerr;
        check(parseGameDef(xdef.c_str(), xd, xerr) && xd.decryptSeed == 0x0565545A && xd.keyFile.empty(), "definition with decrypt_seed (hex text)");
        for (bool stream : {false, true}) {
            src.stream = stream;
            Game g;
            g.id = xd.id;
            applyGameDef(g, xd);
            evaluateSave(g, src);
            check(g.saveStatus == SaveStatus::Ok && !g.achs.empty() && g.achs[0].value == 1234, stream ? "module: binary_le save decrypted and read" : "app: binary_le save decrypted and read");
        }
        xd.fileSize = 76;   // the size check sees the decrypted file
        Game g;
        g.id = xd.id;
        applyGameDef(g, xd);
        src.stream = false;
        evaluateSave(g, src);
        check(g.saveStatus == SaveStatus::Unreadable, "binary_le: a wrong size is still refused after decrypting");
    }
    remove((tmp + "/aestest.txt").c_str());
    rmdir(tmp.c_str());
    setSaveKeyDir("");
    setSaveKeyGameReader(nullptr);
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
