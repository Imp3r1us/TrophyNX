// Faster start (startcache.h): a save that did not change gives the same result without being read; anything that could
// change the result reads it again; a damaged file is ignored.
#include "startcache.h"
#include "platform.h"
#include "rules.h"
#include <cstdio>
#include <cstring>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct Src : SaveSource {
    std::string text = "{\"wins\": 3, \"boss\": true, \"items\": [1, 0, 1]}";
    int opened = 0;
    bool open(uint64_t) override { opened++; return true; }
    void close() override {}
    std::string lastError() override { return ""; }
    bool readAll(const std::string& f, std::vector<uint8_t>& out) override {
        if (f != "a.json") return false;
        out.assign(text.begin(), text.end());
        return true;
    }
};

static const char* LIST = R"({"title_id": "0100ABCD00012000", "name": "Game", "reader": "json", "save_files": ["a.json", "b.json"], "achievements": [
  {"id": "WINS", "name": "Wins", "desc": "", "rule": {"type": "flag", "path": "wins", "target": 5}},
  {"id": "BOSS ONE", "name": "Boss", "desc": "", "rule": {"type": "flag", "path": "boss"}},
  {"id": "ANY", "name": "Any", "desc": "", "rule": {"type": "any", "rules": [{"type": "flag", "path": "boss"}, {"type": "flag", "path": "wins", "target": 9}]}},
  {"id": "HOURS", "name": "Hours", "desc": "", "rule": {"type": "playtime_hours", "target": 5}}]})";

static Game makeGame(const std::string& dir, const std::set<uint64_t>* only = nullptr) {
    std::map<uint64_t, GameDef> defs;
    std::string errors;
    std::vector<std::string> loaded;
    loadGameDefs(dir, defs, errors, loaded, only);
    if (!errors.empty()) printf("%s\n", errors.c_str());
    Game g;
    g.id = 0x0100ABCD00012000ULL;
    if (defs.count(g.id)) applyGameDef(g, defs[g.id]);
    g.stats.launches = 4;
    g.stats.playtimeNs = 1000;
    g.stats.lastPlayed = 77;
    return g;
}

int main(int argc, char** argv) {
    const std::string root = std::string(argc > 1 ? argv[1] : "/tmp") + "/startcache", dir = root + "/games", file = root + "/saves.txt";
    makeDirs(dir);
    const std::string list = dir + "/0100ABCD00012000.json";
    writeFile(list, LIST);
    const std::string mark = "12.abcdef.5";

    Game full = makeGame(dir);
    CHECK(full.achs.size() == 4 && full.defHash);
    full.debug.push_back("before");
    Src src;
    evaluateSave(full, src);
    CHECK(full.saveStatus == SaveStatus::Ok && src.opened == 1);
    CHECK(full.achs[0].value == 3 && full.achs[1].value == 1 && full.achs[2].value == 1);
    SaveCache c;
    CHECK(!c.load(root + "/none.txt", "1"));
    const std::string key = saveCacheKey(full, mark);
    CHECK(!key.empty());
    c.keep(full, key, 1);
    CHECK(c.changed && c.save(file, "1") && !c.changed);

    SaveCache d;
    CHECK(d.load(file, "1") && d.games.size() == 1);
    Game g = makeGame(dir);
    g.achs[3].value = 2.5;   // from the play log, not the save
    CHECK(saveCacheKey(g, mark) == key && d.restore(g, key));
    CHECK(g.saveStatus == SaveStatus::Ok && g.achs[3].value == 2.5);
    for (int i = 0; i < 3; i++) CHECK(g.achs[i].value == full.achs[i].value);
    CHECK(g.debug.size() == full.debug.size() && g.debug.back() == full.debug.back());

    // Reasons to read the save again
    CHECK(saveCacheKey(g, "") == "");                          // the console can't tell
    CHECK(!d.restore(g, saveCacheKey(g, "12.abcdf0.5")));      // the save was written
    Game p = g;
    p.stats.launches++;
    CHECK(!d.restore(p, saveCacheKey(p, mark)));               // the game was played
    Game s = g;
    s.sdSaveDir = "sdmc:/switch/re3";
    CHECK(saveCacheKey(s, mark).empty());                      // a folder of the SD card
    Game more = g;
    more.achs.push_back(more.achs[0]);
    more.achs.back().id = "NEW";
    CHECK(!d.restore(more, key));                              // an achievement without a kept value
    writeFile(list, std::string(LIST) + " ");
    Game changed = makeGame(dir);
    CHECK(changed.defHash != g.defHash && !d.restore(changed, saveCacheKey(changed, mark)));   // another list
    CHECK(!d.load(file, "2") && d.games.empty());              // another version of the app
    std::vector<uint8_t> b;
    readFile(file, b);
    for (size_t n : {(size_t)0, (size_t)5, b.size() / 2, b.size() - 1, b.size() - 4}) {   // cut short
        writeFile(file, std::string(b.begin(), b.begin() + (std::ptrdiff_t)n));
        CHECK(!d.load(file, "1") && d.games.empty());
    }
    // Only a save that was read is kept, and a bad read forgets the old result
    Src bad;
    bad.text = "not json";
    Game u = makeGame(dir);
    evaluateSave(u, bad);
    CHECK(u.saveStatus != SaveStatus::Ok);
    c.keep(u, key, 0);
    CHECK(c.games.empty() && c.changed);

    // Lists of games that are not installed are not read; other file names always are
    std::set<uint64_t> other = {1}, mine = {0x0100ABCD00012000ULL};
    CHECK(!makeGame(dir, &other).hasDefinition && makeGame(dir, &mine).hasDefinition);
    remove(list.c_str());
    writeFile(dir + "/my game.json", LIST);
    CHECK(makeGame(dir, &other).hasDefinition);
    remove((dir + "/my game.json").c_str());

    NameCache n;
    n.games[0x0100ABCD00012000ULL] = {"3.0.123", "Pok\xC3\xA9mon: Let's Go  "};
    n.games[5] = {"1.0.9", "A"};
    CHECK(n.save(root + "/names.txt", "1 fr"));
    NameCache m;
    CHECK(m.load(root + "/names.txt", "1 fr") && m.games.size() == 2 && m.games[5].name == "A");
    CHECK(m.games[0x0100ABCD00012000ULL].name == "Pok\xC3\xA9mon: Let's Go  " && m.games[0x0100ABCD00012000ULL].stamp == "3.0.123");
    CHECK(!m.load(root + "/names.txt", "1 en"));

    PlayEventCache e;
    e.start = 0; e.last = 30192; e.lastTime = 1766000000; e.read = 892;
    e.events = {{0x0100ABCD00012000ULL, 1765000000, 0}, {0x0100ABCD00012000ULL, 1765003600, 1}};
    CHECK(e.save(root + "/log.txt", "1"));
    PlayEventCache f;
    CHECK(f.load(root + "/log.txt", "1") && f.last == 30192 && f.lastTime == 1766000000 && f.read == 892 && f.events.size() == 2);
    CHECK(f.events[1].program == 0x0100ABCD00012000ULL && f.events[1].time == 1765003600 && f.events[1].type == 1);
    CHECK(!f.load(root + "/log.txt", "2") && f.last == -1 && f.events.empty());

    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
