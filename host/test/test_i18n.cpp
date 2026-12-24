// Host test of the language files (romfs/lang/*.json) and of the string tables (include/i18n.h).
//   g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_i18n.cpp source/i18n.cpp source/fileutil.cpp -x c source/cJSON.c -o /tmp/test_i18n
//   /tmp/test_i18n          (from the repository root)
// Every language must have exactly the keys of English, with the same {placeholders}.
#include "i18n.h"
#include "platform.h"
#include "spaces.h"
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

static int fails = 0;
static void ok(bool c, const char* m) {
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", m);
}

typedef std::vector<std::pair<std::string, std::string>> KV;

static bool loadLang(const std::string& code, KV& out) {
    std::vector<uint8_t> b;
    if (!readFile("romfs/lang/" + code + ".json", b)) return false;
    return i18n::parseFlat(std::string(b.begin(), b.end()), out);
}

static std::vector<std::string> sorted(std::vector<std::string> v) {
    std::sort(v.begin(), v.end());
    return v;
}

int main() {
    // ---- the files
    std::vector<std::string> codes;
    for (const std::string& f : listDir("romfs/lang"))
        if (f.size() > 5 && f.compare(f.size() - 5, 5, ".json") == 0) codes.push_back(f.substr(0, f.size() - 5));
    std::sort(codes.begin(), codes.end());
    ok(std::find(codes.begin(), codes.end(), "en") != codes.end(), "romfs/lang/en.json exists");
    for (const char* c : {"fr", "es", "pt"}) ok(std::find(codes.begin(), codes.end(), c) != codes.end(), "fr, es and pt exist");

    KV en;
    ok(loadLang("en", en) && en.size() > 100, "en.json parses and has many keys");
    std::map<std::string, std::string> enMap(en.begin(), en.end());
    ok(enMap.size() == en.size(), "en.json has no duplicate key");
    for (const auto& e : en) if (e.second.empty() && e.first.compare(0, 5, "lang.") != 0) { printf("FAIL empty English text: %s\n", e.first.c_str()); fails++; }
    ok(enMap.count("lang.name") && enMap["lang.name"] == "English", "en has its own name");

    for (const std::string& code : codes) {
        if (code == "en") continue;
        KV kv;
        std::string label = "[" + code + "] ";
        if (!loadLang(code, kv)) { ok(false, (label + "parses").c_str()); continue; }
        std::map<std::string, std::string> m(kv.begin(), kv.end());
        ok(m.size() == kv.size(), (label + "no duplicate key").c_str());
        int missing = 0, extra = 0, badPh = 0, empty = 0;
        for (const auto& e : en) {
            auto it = m.find(e.first);
            if (it == m.end()) { printf("FAIL %smissing key %s\n", label.c_str(), e.first.c_str()); missing++; continue; }
            if (it->second.empty() && e.first.compare(0, 5, "lang.") != 0) { printf("FAIL %sempty text %s\n", label.c_str(), e.first.c_str()); empty++; }
            if (e.first.compare(0, 5, "lang.") == 0) continue;
            if (sorted(i18n::placeholders(e.second)) != sorted(i18n::placeholders(it->second))) {
                printf("FAIL %splaceholders of %s differ: \"%s\" vs \"%s\"\n", label.c_str(), e.first.c_str(), e.second.c_str(), it->second.c_str());
                badPh++;
            }
        }
        for (const auto& e : kv) if (!enMap.count(e.first)) { printf("FAIL %sunknown key %s (not in en.json)\n", label.c_str(), e.first.c_str()); extra++; }
        fails += missing + extra + badPh + empty;
        ok(missing == 0 && extra == 0, (label + "same keys as en").c_str());
        ok(badPh == 0, (label + "same placeholders as en").c_str());
        ok(m.count("lang.name") && !m["lang.name"].empty(), (label + "has lang.name").c_str());
    }

    // plural keys come in pairs, and {n} is in at least the "other" form
    std::set<std::string> bases;
    for (const auto& e : en) {
        size_t n = e.first.size();
        if (n > 4 && e.first.compare(n - 4, 4, ".one") == 0) bases.insert(e.first.substr(0, n - 4));
        if (n > 6 && e.first.compare(n - 6, 6, ".other") == 0) bases.insert(e.first.substr(0, n - 6));
    }
    bool pairs = !bases.empty();
    for (const std::string& b : bases) if (!enMap.count(b + ".one") || !enMap.count(b + ".other")) { printf("FAIL plural pair incomplete: %s\n", b.c_str()); pairs = false; }
    ok(pairs, "every plural key has .one and .other");

    // ---- the tables
    ok(i18n::placeholders("{a} x {b} {a}") == std::vector<std::string>({"a", "b"}), "placeholders(): in order, no duplicates");
    i18n::setBuiltinDir("romfs/lang");
    ok(i18n::load("en") && i18n::current() == "en", "load en");
    ok(std::string(i18n::tr("overview")) == "Overview", "tr(): English text");
    ok(std::string(i18n::tr("no.such.key")) == "no.such.key", "tr(): unknown key shows the key");
    ok(i18n::fmt("profile.achievements", {{"unlocked", "3"}, {"total", "10"}}) == "3 / 10 achievements", "fmt(): placeholders replaced");
    ok(i18n::fmt("profile.achievements", {{"unlocked", "3"}}) == "3 / {total} achievements", "fmt(): a missing value stays visible");
    ok(i18n::plural("game.launches", 1) == "1 launch" && i18n::plural("game.launches", 0) == "0 launches" && i18n::plural("game.launches", 2) == "2 launches",
       "plural(): English, 0 is plural");

    ok(i18n::load("fr") && i18n::current() == "fr", "load fr");
    ok(std::string(i18n::tr("overview")) == "Vue d'ensemble", "tr(): French text");
    ok(i18n::plural("game.launches", 0) == "0 lancement" && i18n::plural("game.launches", 1) == "1 lancement" && i18n::plural("game.launches", 2) == "2 lancements",
       "plural(): French, 0 is singular");
    const char* tmpdir = "/tmp/trophynx_i18n_test";
    makeDirs(tmpdir);
    ok(writeFile(std::string(tmpdir) + "/fr.json", "{\"overview\": \"Mon texte\", \"lang.name\": \"Test\"}"), "write a user language file");
    i18n::setUserDir(tmpdir);
    ok(i18n::load("fr") && std::string(i18n::tr("overview")) == "Mon texte", "a file on the SD card wins over the built-in one");
    ok(std::string(i18n::tr("hint.exit")) == "Exit", "a key missing from the file falls back to English");
    i18n::setUserDir("");

    ok(!i18n::load("xx") && i18n::current() == "en" && std::string(i18n::tr("overview")) == "Overview", "unknown language: English stays");
    ok(!i18n::load("../fr") && i18n::current() == "en", "language codes cannot walk out of the folder");
    ok(i18n::resolve("fr") == "fr" && i18n::resolve("") == "en" && i18n::resolve("auto") == "en", "resolve(): explicit code kept, auto = system language (en on the host)");
    i18n::select("es");
    ok(i18n::current() == "es" && std::string(i18n::tr("overview")) == "Resumen", "select()");

    ok(i18n::load("pt") && std::string(i18n::tr("overview")) == "Resumo", "tr(): Portuguese text");
    ok(i18n::plural("game.launches", 0) == "0 inicialização" && i18n::plural("game.launches", 2) == "2 inicializações", "plural(): Portuguese, 0 is singular");

    std::vector<i18n::LangInfo> av = i18n::available();
    ok(av.size() >= 3 && av[0].code == "en" && av[0].name == "English", "available(): English first with its own name");
    bool names = true;
    for (const auto& l : av) if (l.name == l.code) names = false;
    ok(names, "available(): every language has a lang.name");

    // the module's single-file form
    std::string bundle = "{\"en\":{\"a\":\"A\",\"lang.name\":\"English\"},\"fr\":{\"a\":\"Â\"}}";
    i18n::setBuiltinBundle(bundle.data(), bundle.size());
    ok(i18n::load("fr") && std::string(i18n::tr("a")) == "Â", "bundle: language object");
    ok(i18n::load("en") && std::string(i18n::tr("a")) == "A", "bundle: English");
    ok(i18n::available().size() == 2, "bundle: available()");

    // game achievement texts (romfs/lang/games/<code>/<TITLEID>.json)
    const std::string botw = "01007EF00011E000";
    i18n::setBuiltinDir("romfs/lang");
    ok(i18n::load("es") && i18n::gameText(botw, "shrine_1", false) != nullptr, "gameText(): Spanish BotW name found");
    ok(i18n::gameText(botw, "no_such_id", false) == nullptr, "gameText(): unknown id -> nullptr (English kept)");
    ok(i18n::gameText("0000000000000000", "shrine_1", false) == nullptr, "gameText(): game without a file -> nullptr");
    ok(i18n::load("fr") && i18n::gameText(botw, "shrine_1", false) == nullptr, "gameText(): language without a file -> nullptr");
    ok(i18n::load("en") && i18n::gameText(botw, "shrine_1", false) == nullptr, "gameText(): English -> nullptr");
    makeDirs(std::string(tmpdir) + "/games/es");
    ok(writeFile(std::string(tmpdir) + "/games/es/" + botw + ".json", "{\"shrine_1\": {\"name\": \"Mi nombre\"}}"), "write a user game file");
    i18n::setUserDir(tmpdir);
    ok(i18n::load("es") && std::string(i18n::gameText(botw, "shrine_1", false)) == "Mi nombre", "gameText(): SD card file wins");
    ok(i18n::gameText(botw, "shrine_1", true) != nullptr, "gameText(): a text the SD file lacks comes from the built-in file");
    i18n::setUserDir("");
    std::string gb = "{\"en\":{},\"es\":{\"g." + botw + ".shrine_1.name\":\"Packed\"}}";
    i18n::setBuiltinBundle(gb.data(), gb.size());
    ok(i18n::load("es") && std::string(i18n::gameText(botw, "shrine_1", false)) == "Packed", "gameText(): from the module's bundle");

    // French numbers showed a square on the console: its font has no narrow space
    ok(plainSpace(0x202F) == ' ' && plainSpace(0xA0) == ' ' && plainSpace(0x2009) == ' ', "special spaces are drawn as a plain space");
    ok(plainSpace(' ') == ' ' && plainSpace('3') == '3' && plainSpace(0xE9) == 0xE9 && plainSpace(0x2013) == 0x2013, "other characters are kept");

    printf("%d failure(s)\n", fails);
    return fails ? 1 : 0;
}
