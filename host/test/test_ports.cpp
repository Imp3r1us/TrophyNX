// Ports that report the original game's achievements (source/ports.cpp): the files of the three kinds of port, as their
// runtimes write them, become lists that rules.cpp then reads. Made-up games and texts.
#include "ports.h"
#include "platform.h"
#include "rules.h"
#include "tnx_paths.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

static int fails = 0;
static void check(bool c, const std::string& m) { printf("%s %s\n", c ? "ok  " : "FAIL", m.c_str()); if (!c) fails++; }

struct Limits : SaveSource {
    bool stream = false;
    bool open(uint64_t) override { return false; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string&, std::vector<uint8_t>&) override { return false; }
    bool streaming() const override { return stream; }
    size_t memoryAvailable() override { return 1 << 20; }
};

static void put(const std::string& path, const std::string& text) {
    makeDirs(path.substr(0, path.rfind('/')));
    writeFile(path, text);
}

// names.toml as AchievementNamesToml() of the ReXGlue ports writes it
static const char* NAMES =
    "# The game's achievements from default.xex\n\ntitle_id = \"5841ABCD\"\n"
    "\n[[achievements]]\nid = 1\ngamerscore = 10\nflags = 8\n"
    "label_english = \"First \\\"step\\\"\"\ndescription_english = \"You did it\"\nlocked_english = \"Do = it # now\"\n"
    "label_french = \"Premier pas\"\ndescription_french = \"Bravo\"\nlocked_french = \"\\u00C9tape\\nune\"\n"
    "\n[[achievements]]\nid = 12\ngamerscore = 50\nflags = 0\n"
    "label_english = \"Secret\"\ndescription_english = \"Found the room\"\nlocked_english = \"A secret\"\n"
    "\n[[achievements]]\nid = 0\ngamerscore = 0\nflags = 9\nlabel_german = \"Null\"\ndescription_german = \"\"\nlocked_german = \"\"\n";

static std::string be(uint64_t v, int n) { std::string s; while (n--) s += (char)(v >> (8 * n)); return s; }
static std::string trp(const std::map<std::string, std::string>& files) {
    std::string head = be(0xDCA24D00, 4) + be(3, 4) + be(0, 8) + be(files.size(), 4) + be(64, 4), body;
    head.resize(0x40, '\0');
    const size_t data = 0x40 + 64 * files.size();
    for (const auto& f : files) {
        std::string e = f.first;
        e.resize(32, '\0');
        head += e + be(data + body.size(), 8) + be(f.second.size(), 8) + std::string(16, '\0');
        body += f.second;
    }
    return head + body;
}
static const char* SFM = "<!--sig--><trophyconf><title-name>Game</title-name>\n"
    "<trophy id=\"000\" hidden=\"no\" ttype=\"P\" pid=\"-1\"><name>All &amp; more</name><detail>Get\n them all</detail></trophy>\n"
    "<trophy id=\"001\" hidden=\"yes\" ttype=\"G\" pid=\"000\"><name>Gold</name><detail>Hidden one</detail></trophy>\n"
    "<trophy id=\"010\" hidden=\"no\" ttype=\"B\" pid=\"000\"><name>Bronze</name><detail>Easy</detail></trophy></trophyconf>";
static const char* SFM_FR = "<trophyconf><trophy id=\"000\" hidden=\"no\" ttype=\"P\"><name>Tout</name><detail>Tout avoir</detail></trophy></trophyconf>";

// A .nro with only what holds its name.
static std::string nro(const std::string& name) {
    std::string s(0x80, '\0');
    memcpy(&s[0x10], "NRO0", 4);
    s[0x18] = (char)0x80;
    std::string a(0x40, '\0');
    memcpy(&a[0], "ASET", 4);
    a[0x18] = 0x40;
    a[0x21] = 0x40;   // size 0x4000
    std::string nacp(0x4000, '\0');
    memcpy(&nacp[0], name.data(), name.size());
    return s + a + nacp;
}

static std::string unlocked(const Game& g) {
    std::string s;
    for (const Achievement& a : g.achs) if (a.value + 1e-9 >= a.rule.target) s += a.id + " ";
    return s;
}

static Game evaluate(const std::string& lists, uint64_t id, bool stream) {
    std::map<uint64_t, GameDef> defs;
    std::string err;
    std::vector<std::string> loaded;
    loadGameDefs(lists, defs, err, loaded);
    if (!err.empty()) check(false, "the list has no error: " + err);
    Game g;
    g.id = id;
    if (!defs.count(id)) return g;
    g.name = defs[id].name;
    applyGameDef(g, defs[id]);
    Limits lim;
    lim.stream = stream;
    evaluateSave(g, lim);
    return g;
}

int main(int argc, char** argv) {
    const std::string sd = std::string(argc > 1 ? argv[1] : "/tmp/ports_test") + "/sd/", data = sd + TNX_DATA_DIR, lists = data + "/" TNX_PORT_LISTS;

    // ---- the files
    std::string tid;
    std::vector<PortAchievement> a;
    check(parsePortNames(NAMES, "en", tid, a) && tid == "5841ABCD" && a.size() == 3, "names.toml: 3 achievements");
    check(a.size() == 3 && a[0].name == "First \"step\"" && a[0].desc == "Do = it # now" && !a[0].hidden && a[0].points == 10, "names.toml: texts, escapes, points");
    check(a.size() == 3 && a[1].hidden && a[1].desc == "Found the room", "names.toml: a secret achievement keeps its real text for later");
    check(a.size() == 3 && a[2].id == "x360_0" && a[2].name == "Null", "names.toml: id 0, and a game without English");
    parsePortNames(NAMES, "fr", tid, a);
    check(a.size() == 3 && a[0].name == "Premier pas" && a[0].desc == "\xC3\x89tape une" && a[1].name == "Secret", "names.toml: French, English when missing");
    check(!parsePortNames("", "en", tid, a) && !parsePortNames("title_id = \"../../x\"\n[[achievements]]\nid = 1\n", "en", tid, a) &&
          !parsePortNames("title_id = \"5841ABCD\"\n", "en", tid, a), "names.toml: empty, bad title id, no achievement: refused");
    for (size_t n = 0; n < strlen(NAMES); n += 7) parsePortNames(std::string(NAMES, n), "fr", tid, a);   // cut anywhere: no crash
    check(forwarderTarget(std::string("sdmc:/switch/a/b.nro\0\0", 22), sd) == sd + "switch/a/b.nro" && forwarderTarget("/switch/c.NRO\n", sd) == sd + "switch/c.NRO" &&
          forwarderTarget("/switch/../x.nro", sd).empty() && forwarderTarget("/retroarch/core.bin", sd).empty() && forwarderTarget("", sd).empty(), "the .nro a forwarder starts");

    // ---- the SD card
    const uint64_t X360 = 0x0500000000001000ULL, VITA = 0x0500000000002000ULL, PS3 = 0x0500000000003000ULL, OLD = 0x0500000000004000ULL,
                   BYNAME = 0x0500000000005000ULL, OTHER = 0x0500000000006000ULL, REAL = 0x0100000000007000ULL;
    put(sd + "switch/one-nx/one-nx.nro", nro("One"));
    put(sd + "switch/one-nx/user/achievements/names.toml", NAMES);
    put(sd + "switch/two-nx/two.nro", nro("Two"));
    put(sd + "switch/two-nx/game/PCSA99999/sce_sys/trophy/NPWR90001_00/TROPHY.TRP", trp({{"ICON0.PNG", "png"}, {"TROP.SFM", SFM}, {"TROP_02.SFM", SFM_FR}}));
    put(sd + "switch/two-nx/game/PCSA99999/sce_sys/trophy/NPWR90002_00/TROPHY.TRP", trp({{"TROP.SFM", SFM}}));
    put(sd + "switch/three-nx/three.nro", nro("Three"));
    put(sd + "switch/three-nx/PS3_GAME/TROPDIR/NPWR90003_00/TROPHY.TRP", trp({{"TROPCONF.SFM", "<x/>"}, {"TROP.SFM", SFM}}));
    put(sd + "switch/three-nx/gamedata/trophies/NPWR90003.json", "{\n  \"trophies\": [\n    { \"id\": 0, \"timestamp\": 5 },\n    { \"id\": 10, \"timestamp\": 6 }\n  ]\n}\n");
    put(sd + "switch/four-nx/four.nro", nro("Four"));
    put(sd + "switch/four-nx/achievements/5841ABCE.toml", "[unlocked.1]\nfiletime = 1\n");
    put(sd + "switch/five-nx/five.nro", nro("Fi-ve"));
    put(sd + "switch/five-nx/achievements/names.toml", NAMES);
    put(sd + "switch/tool.nro", nro("Tool"));

    std::map<uint64_t, std::string> starts = {{X360, "/switch/one-nx/one-nx.nro"}, {VITA, "sdmc:/switch/two-nx/two.nro"}, {PS3, "/switch/three-nx/three.nro"},
                                              {OLD, "/switch/four-nx/four.nro"}, {OTHER, "/switch/tool.nro"}};
    int opened = 0;
    GameFileOpener open = [&](uint64_t id, const std::string& rel, GameFile& f, std::string& why) {
        opened++;
        if (!starts.count(id) || rel != "nextNroPath") { why = "refused"; return false; }
        const std::string t = starts[id];
        f.size = t.size();
        f.read = [t](uint64_t off, void* b, size_t n) { if (off + n > t.size()) return false; memcpy(b, t.data() + off, n); return true; };
        f.close = [] {};
        return true;
    };
    std::vector<std::pair<uint64_t, std::string>> games = {{X360, "One"}, {VITA, "Two"}, {PS3, "Three"}, {OLD, "Four"}, {BYNAME, "FIVE"}, {OTHER, "Tool"}, {REAL, "One"}};
    std::vector<std::string> log;
    refreshPortLists(sd, data, games, open, "en", log);
    for (const std::string& l : log) printf("     %s\n", l.c_str());
    check(listDir(lists).size() == 4, "a list for each port with names, none for a tool, an old port or a real game");
    bool told = false;
    for (const std::string& l : log) told = told || (l.find("Four") == 0 && l.find("update the port") != std::string::npos);
    check(told, "an old port: the log says to update it");

    for (int stream = 0; stream < 2; stream++) {
        const std::string how = stream ? " (live module)" : " (app)";
        remove((sd + "switch/one-nx/user/achievements/5841ABCD.toml").c_str());
        Game g = evaluate(lists, X360, stream);
        check(g.achs.size() == 3 && unlocked(g).empty(), "Xbox 360: nothing unlocked yet" + how);
        put(sd + "switch/one-nx/user/achievements/5841ABCD.toml",
            "# Achievement unlock state - managed by ReXGlue runtime\n\n[unlocked.12]\nfiletime = 134112345678901234\n\n[unlocked.0]\nfiletime = 134112345678901235\n\n");
        g = evaluate(lists, X360, stream);
        check(g.saveStatus == SaveStatus::Ok && unlocked(g) == "x360_12 x360_0 ", "Xbox 360: the two unlocked, not 1: " + unlocked(g) + how);

        remove((sd + "switch/two-nx/data/trophy/NPWR90002_00/unlocked.txt").c_str());
        put(sd + "switch/two-nx/data/trophy/NPWR90001_00/unlocked.txt", "0\n10\n");
        g = evaluate(lists, VITA, stream);
        check(g.achs.size() == 6 && unlocked(g) == "NPWR90001_00_0 NPWR90001_00_10 ", "PS Vita: one game of the two started: " + unlocked(g) + how);
        put(sd + "switch/two-nx/data/trophy/NPWR90002_00/unlocked.txt", "1\n");
        g = evaluate(lists, VITA, stream);
        check(unlocked(g) == "NPWR90001_00_0 NPWR90001_00_10 NPWR90002_00_1 ", "PS Vita: each game has its own file: " + unlocked(g) + how);

        g = evaluate(lists, PS3, stream);
        check(unlocked(g) == "0 10 ", "PS3: trophies 0 and 10: " + unlocked(g) + how);
    }
    Game g = evaluate(lists, VITA, false);
    check(g.achs.size() == 6 && g.achs[0].name == "All & more" && g.achs[0].desc == "Get them all" && g.achs[0].tier == "platinum" && g.achs[1].hidden, "trophies: texts, grades, hidden ones");
    check(evaluate(lists, BYNAME, false).achs.size() == 3, "a forwarder that can't be read: found by the port's name");

    // ---- next starts
    opened = 0;
    log.clear();
    refreshPortLists(sd, data, games, open, "fr", log);
    check(opened == 1, "the forwarders already known are not opened again");
    check(evaluate(lists, X360, false).achs[0].name == "Premier pas" && evaluate(lists, VITA, false).achs[0].name == "Tout", "the lists follow the app's language");
    put(lists + "/note.txt", "x");
    games.erase(games.begin());
    refreshPortLists(sd, data, games, open, "en", log);
    check(!pathExists(lists + "/0500000000001000.json") && pathExists(lists + "/0500000000002000.json") && pathExists(lists + "/note.txt"), "a port that is gone: only its list is removed");
    printf("%d failure(s)\n", fails);
    return fails ? 1 : 0;
}
