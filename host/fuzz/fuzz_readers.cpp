// Fuzz target: every save reader and the list (game definition) parser get arbitrary bytes. They read files that
// come from game saves and from downloaded or hand-made lists, so none of them may crash, hang or read out of bounds
// on a broken file. The first byte picks the reader, the rest is the file.
//
// libFuzzer (CI job "fuzz" in .github/workflows/build.yml):
//   clang -g -O1 -fsanitize=fuzzer-no-link,address,undefined -c source/cJSON.c -o cJSON.o
//   clang++ -std=gnu++17 -g -O1 -fsanitize=fuzzer,address,undefined -Iinclude host/fuzz/fuzz_readers.cpp \
//       source/rules.cpp source/memrules.cpp source/fileutil.cpp source/save_formats.cpp source/formats/*.cpp \
//       source/json_doc.cpp source/byml.cpp cJSON.o -o fuzz_readers
//   python3 host/fuzz/make_corpus.py corpus && ./fuzz_readers -max_total_time=120 -max_len=65536 corpus
// Without libFuzzer (any g++, e.g. to replay a crash): build with -DFUZZ_MAIN, then ./fuzz_readers <file>...
// host/test/run_tests.sh fuzz_seeds does that on the seed corpus (host/fuzz/make_corpus.py).
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "achievements.h"
#include "byml.h"
#include "json_doc.h"
#include "rules.h"
#include "save_formats.h"

namespace {

template <class Doc>
void readTree(const uint8_t* p, size_t n) {
    Doc d;
    std::vector<uint8_t> buf(p, p + n);
    if (d.parse(std::move(buf))) {
        std::vector<BymlValue> out;   // a few queries over what was read, like rules do
        d.query("a", out);
        d.query("a/b[0]", out);
        d.query("list[=1]", out);
    }
}

template <class Doc>
void readKeyed(const uint8_t* p, size_t n) {   // encrypted readers: a DUMMY password, never a real one
    Doc d;
    d.password = "DUMMY-fuzz-password";
    std::vector<uint8_t> buf(p, p + n);
    d.parse(std::move(buf));
}

void readGamedata(const uint8_t* p, size_t n, const char* format) {
    GamedataSave s;
    std::vector<uint8_t> buf(p, p + n);
    uint32_t v = 0;
    if (s.parse(std::move(buf), format)) s.get(0x12345678u, v);
}

void readDefinition(const uint8_t* p, size_t n) {
    std::string text((const char*)p, n);   // parseGameDef wants a 0-terminated string
    GameDef def;
    std::string err;
    parseGameDef(text.c_str(), def, err);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 1) return 0;
    const uint8_t* p = data + 1;
    const size_t n = size - 1;
    switch (data[0] % 16) {
        case 0: readTree<JsonDoc>(p, n); break;
        case 1: readTree<BymlDoc>(p, n); break;
        case 2: readTree<GvasDoc>(p, n); break;
        case 3: readTree<NrbfDoc>(p, n); break;
        case 4: readTree<SgbDoc>(p, n); break;
        case 5: readTree<LuaDoc>(p, n); break;
        case 6: readTree<XmlDoc>(p, n); break;
        case 7: readTree<DrifterDoc>(p, n); break;
        case 8: readTree<DeltaruneDoc>(p, n); break;
        case 9: readTree<RpgMakerDoc>(p, n); break;
        case 10: readTree<GameMakerDoc>(p, n); break;
        case 11: readKeyed<Es3Doc>(p, n); break;
        case 12: readKeyed<TheatrhythmDoc>(p, n); break;
        case 13: readGamedata(p, n, "gamedata_hash"); break;
        case 14: readGamedata(p, n, "totk_progress"); break;
        default: readDefinition(p, n); break;
    }
    return 0;
}

#ifdef FUZZ_MAIN
int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb");
        if (!f) { fprintf(stderr, "can't open %s\n", argv[i]); return 1; }
        std::vector<uint8_t> buf;
        uint8_t chunk[65536];
        size_t got;
        while ((got = fread(chunk, 1, sizeof(chunk), f)) > 0) buf.insert(buf.end(), chunk, chunk + got);
        fclose(f);
        LLVMFuzzerTestOneInput(buf.data(), buf.size());
    }
    printf("fuzz_readers: %d input(s) read without a crash\n", argc - 1);
    return 0;
}
#endif
