// Achievement names downloaded from Steam in the player's language (source/ach_names.cpp), from made-up pages, and read
// back the way the app and the live module do (include/game_i18n.h).
#include "ach_names.h"
#include "game_i18n.h"
#include "platform.h"
#include "rules.h"
#include <cstdio>
#include <map>

static int fails = 0;
static void ok(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }

struct Row { std::string id, name, desc; };
static std::string page(const std::vector<Row>& rows) {   // as the community page holds them: JSON escaped in a script
    std::string s = "<html><script>x = \"";
    for (const Row& r : rows)
        s += "{\\\"internal_key\\\":1,\\\"api_name\\\":\\\"" + r.id + "\\\",\\\"name\\\":\\\"" + r.name + "\\\",\\\"description\\\":\\\"" + r.desc + "\\\",\\\"groupid\\\":5},";
    return s + "\"</script></html>";
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1];
    makeDirs(dir);
    const uint64_t TID = 0x0100ABCD00001000ull, NOW = 1800000000, DAY = 86400;
    std::map<std::string, std::string> pages;
    std::vector<std::string> asked;
    achnames::Page answer = achnames::Page::Ok;
    achnames::Fetch fetch = [&](long long app, const std::string& lang, std::string& out) {
        asked.push_back(std::to_string(app) + " " + lang);
        out = pages[lang];
        return answer;
    };
    ok(achnames::steamLanguage("pt") == "brazilian" && achnames::steamLanguage("en").empty() && achnames::steamLanguage("xx").empty(), "Steam's language names");

    const char* json = "{\"title_id\":\"0100ABCD00001000\",\"name\":\"Game\",\"steam_app\":42,\"reader\":\"json\",\"save_files\":[\"a\"],\"achievements\":["
        "{\"id\":\"one\",\"name\":\"First\",\"desc\":\"Do one\",\"steam\":\"ACH_ONE\",\"rule\":{\"type\":\"flag\",\"path\":\"a\"}},"
        "{\"id\":\"two\",\"name\":\"Second\",\"desc\":\"Do two\",\"steam\":\"Second\",\"rule\":{\"type\":\"flag\",\"path\":\"b\"}},"
        "{\"id\":\"own\",\"name\":\"Ours\",\"desc\":\"Not on Steam\",\"rule\":{\"type\":\"flag\",\"path\":\"c\"}}]}";
    GameDef def;
    std::string err;
    ok(parseGameDef(json, def, err) && def.steamApp == 42, "steam_app is read");
    Game g;
    g.id = TID;
    applyGameDef(g, def);
    for (const Achievement& a : g.achs) g.englishNames[a.id] = a.name;
    std::vector<achnames::Want> want = achnames::wanted(g);
    ok(g.steamApp == 42 && want.size() == 2 && want[1].id == "two", "only the achievements made from Steam's are looked for");

    pages["english"] = page({{"ACH_ONE", "First", "Do one"}, {"ACH_TWO", "Second", "Do two"}});
    pages["brazilian"] = page({{"ACH_ONE", "Primeira", "Faça uma"}, {"ACH_TWO", "Segunda", ""}});
    pages["french"] = pages["english"];
    int texts = 0;
    ok(achnames::due(dir, "pt", TID, 2, NOW), "no file yet: due");
    ok(achnames::download(fetch, dir, "pt", TID, 42, want, NOW, texts) == achnames::Page::Ok && texts == 2, "two names written");
    ok(asked == std::vector<std::string>({"42 brazilian", "42 english"}), "the English page is read for the names that are not ids");
    ok(!achnames::due(dir, "pt", TID, 2, NOW + DAY) && achnames::due(dir, "pt", TID, 3, NOW + DAY) && achnames::due(dir, "pt", TID, 2, NOW + 31 * DAY),
       "due again after a month, or when the list changed");

    i18n::setBuiltinDir("romfs/lang");
    i18n::setUserDir(dir + "/lang");
    i18n::load("pt");
    localizeGame(g);
    ok(g.achs[0].name == "Primeira" && g.achs[0].desc == "Faça uma", "Portuguese name and description");
    ok(g.achs[1].name == "Segunda" && g.achs[1].desc == "Do two", "a description Steam hides: the list's own is kept");
    ok(g.achs[2].name == "Ours", "an achievement that is not on Steam keeps its text");
    ok(achnames::wanted(g)[1].name == "Second", "looked for by its English name once translated");
    std::string n = "First", d = "Do one";
    localizeText(TID, "one", n, d);
    ok(n == "Primeira" && d == "Faça uma", "the live module's popups too");

    makeDirs(dir + "/lang/games/pt");
    writeFile(dir + "/lang/games/pt/0100ABCD00001000.json", "{\"one\":{\"name\":\"Minha\"}}");
    i18n::load("pt");
    localizeGame(g);
    ok(g.achs[0].name == "Minha" && g.achs[0].desc == "Faça uma", "a translation made by hand wins");
    g.achs[1].name = "Chosen";
    g.achs[1].linked = {"two"};
    localizeGame(g);
    ok(g.achs[1].name == "Chosen", "a name the player chose is kept");

    std::string bundle = "{\"en\":{},\"pt\":{\"lang.name\":\"P\"}}";
    i18n::setBuiltinBundle(bundle.data(), bundle.size());
    i18n::load("pt");
    n = "Second";
    localizeText(TID, "two", n, d);
    ok(n == "Segunda", "read by the live module, whose languages are in one bundle");
    i18n::load("en");
    n = "Second";
    localizeText(TID, "two", n, d);
    ok(n == "Second", "English: nothing changes");

    ok(achnames::download(fetch, dir, "fr", TID, 42, want, NOW, texts) == achnames::Page::Ok && texts == 0 && !achnames::due(dir, "fr", TID, 2, NOW + DAY),
       "a game Steam has in English only: nothing written, not asked again tomorrow");
    pages["german"] = page({{"X1", "Eins", ""}, {"X2", "Zwei", ""}});
    ok(achnames::download(fetch, dir, "de", TID, 42, want, NOW, texts) == achnames::Page::Ok && texts == 0, "another game's page: nothing written");
    pages["italian"] = "<html>no achievements</html>";
    ok(achnames::download(fetch, dir, "it", TID, 42, want, NOW, texts) == achnames::Page::Ok && texts == 0, "a page without achievements: nothing written");
    answer = achnames::Page::Failed;
    ok(achnames::download(fetch, dir, "pt", TID, 42, want, NOW, texts) == achnames::Page::Failed && !achnames::due(dir, "pt", TID, 2, NOW + DAY), "offline: the old file stays");
    ok(achnames::checkDue(dir, "pt", NOW), "never checked: due");
    achnames::checked(dir, "pt", NOW);
    ok(!achnames::checkDue(dir, "pt", NOW + DAY / 2) && achnames::checkDue(dir, "pt", NOW + DAY) && achnames::checkDue(dir, "es", NOW), "once a day for each language");

    printf("%d failure(s)\n", fails);
    return fails ? 1 : 0;
}
