// "mhrise" reader (Monster Hunter Rise, data00<n>Slot.bin) on the synthetic saves of tools/savelab/test/fixtures/mhrise,
// and the built-in list: one achievement per award, the best hunter counts, read whole (app) or in pieces (live module).
//   test_mhrise <fixtures dir> <0100B04011742000.json> [real saves...]   (real saves: only printed)
#include "rules.h"
#include "save_formats.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

static int fails = 0;
static void check(bool c, const char* what) {
    printf("%s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) fails++;
}

static std::vector<uint8_t> slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

struct MemSource : SaveSource {
    std::map<std::string, std::vector<uint8_t>> files;
    bool pieces = false;
    size_t memory = 1 << 20, most = 0, whole = 0;
    bool open(uint64_t) override { return true; }
    void close() override {}
    std::string lastError() override { return "none"; }
    bool readAll(const std::string& rel, std::vector<uint8_t>& out) override {
        auto it = files.find(rel);
        if (it == files.end()) return false;
        out = it->second;
        whole++;
        return true;
    }
    bool streaming() const override { return pieces; }
    bool fileSize(const std::string& rel, uint64_t& size) override {
        auto it = files.find(rel);
        if (it == files.end()) return false;
        size = it->second.size();
        return true;
    }
    bool readAt(const std::string& rel, uint64_t off, void* buf, size_t len) override {
        const std::vector<uint8_t>& d = files[rel];
        if (off > d.size() || len > d.size() - off) return false;
        memcpy(buf, d.data() + off, len);
        most = std::max(most, len);
        return true;
    }
    size_t memoryAvailable() override { return memory; }
    void listSaveFiles(std::vector<std::pair<std::string, uint64_t>>& out) override {
        out.clear();
        for (auto& kv : files) out.push_back({kv.first, kv.second.size()});
    }
};

static std::string awards(const std::vector<uint8_t>& b, bool stream = false) {
    MhriseDoc d;
    bool ok = stream ? d.parseStream([&b](uint64_t o, void* p, size_t n) {
                           if (o > b.size() || n > b.size() - o) return false;
                           memcpy(p, b.data() + o, n);
                           return true;
                       }, b.size(), 400 * 1024)
                     : d.parse(std::vector<uint8_t>(b));
    if (!ok) return "error: " + d.error;
    std::string s;
    std::vector<BymlValue> v;
    d.query("awards[*]", v);
    if (v.size() != 100) return "error: not 100 awards";
    for (size_t i = 0; i < v.size(); i++) if (v[i].num) s += (s.empty() ? "" : ",") + std::to_string(i);
    return s;
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test_mhrise <fixtures dir> <0100B04011742000.json> [real saves...]\n"); return 2; }
    std::string dir = argv[1];
    std::vector<uint8_t> s1 = slurp(dir + "/data001Slot.bin"), s2 = slurp(dir + "/data002Slot.bin"), s3 = slurp(dir + "/data003Slot.bin");
    std::vector<uint8_t> js = slurp(argv[2]);
    js.push_back(0);
    GameDef def;
    std::string err;
    check(parseGameDef((const char*)js.data(), def, err) && err.empty() && def.reader == "mhrise" && def.achs.size() == 100, "the built-in list parses");
    auto run = [&](MemSource& src) {
        Game g;
        applyGameDef(g, def);
        evaluateSave(g, src);
        std::string met;
        for (const Achievement& a : g.achs) if (a.value + 1e-9 >= a.rule.target) met += (met.empty() ? "" : ",") + a.id;
        if (g.saveStatus != SaveStatus::Ok) met = "status";
        return met;
    };
    if (argc > 3) {
        for (int i = 3; i < argc; i++) {
            std::vector<uint8_t> b = slurp(argv[i]);
            MemSource whole, pieces;
            whole.files["data001Slot.bin"] = pieces.files["data001Slot.bin"] = b;
            pieces.pieces = true;
            std::string a = run(whole), c = run(pieces);
            size_t n = a.empty() ? 0 : 1;
            for (char ch : a) if (ch == ',') n++;
            printf("%s: %zu bytes, %zu met, in pieces %s (largest read %zu)\n  %s\n", argv[i], b.size(), n, a == c ? "the same" : "DIFFERENT", pieces.most, awards(b).c_str());
        }
        return 0;
    }
    check(isMhrise(s1.data(), s1.size()) && isMhrise(s2.data(), s2.size()) && isMhrise(s3.data(), s3.size()), "the three saves are recognised");
    check(awards(s1) == "0,1,36" && awards(s1, true) == "0,1,36", "plain save, 64 bits");
    check(awards(s2) == "0,31,32,50,99" && awards(s2, true) == "0,31,32,50,99", "compressed save, 128 bits");
    check(awards(s3).empty() && awards(s3, true).empty(), "new hunter: no award");
    std::vector<uint8_t> bad(s1);
    bad[8] = 0x10;
    std::vector<uint8_t> other(s1);
    std::fill(other.begin() + 0x10, other.end(), (uint8_t)0);
    check(awards(bad).find("error: ") == 0 && awards(other).find("error: no hunter") == 0 && !isMhrise(other.data(), other.size()), "another packing or another RE Engine save is refused");
    bool refused = true;
    for (size_t n = 0; n < s2.size(); n += 7) refused = refused && awards(std::vector<uint8_t>(s2.begin(), s2.begin() + std::min(n, s2.size() - 6))).find("error: ") == 0;
    for (size_t n = 0; n < 48000; n += 97) refused = refused && awards(std::vector<uint8_t>(s1.begin(), s1.begin() + n)).find("error: ") == 0;
    check(refused, "a cut save is refused");
    unsigned seed = 1;
    for (int k = 0; k < 600; k++) {   // damaged saves: never a crash
        std::vector<uint8_t> b(k & 1 ? s1 : s2);
        for (int j = 0; j < 4; j++) { seed = seed * 1103515245u + 12345u; b[12 + (seed >> 8) % (b.size() - 12)] = (uint8_t)(seed >> 20); }
        awards(b, k & 2);
    }
    check(true, "damaged saves survived");

    const std::string a2 = "award_02";
    for (bool pieces : {false, true}) {
        MemSource src;
        src.pieces = pieces;
        src.files["data001Slot.bin"] = s1;
        src.files["data00-1.bin"] = other;   // system data: not a hunter
        std::string met = run(src);
        printf("     %s\n", met.c_str());
        check(std::count(met.begin(), met.end(), ',') == 2 && met.find(a2) == 0, pieces ? "in pieces: 3 awards" : "whole: 3 awards");
        src.files["data002Slot.bin"] = s2;
        src.files["data003Slot.bin"] = s3;
        met = run(src);
        check(std::count(met.begin(), met.end(), ',') == 6, "three hunters: an award of any of them counts (7)");
        check(src.most <= 512 * 1024 && (!pieces || src.whole == 0), "in pieces: never read whole");
    }
    MemSource small;
    small.pieces = true;
    small.memory = 40 * 1024;
    small.files["data002Slot.bin"] = s2;
    check(run(small) == "status", "too little memory: reported, nothing unlocked");
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    puts("mhrise: all tests passed");
    return 0;
}
