// Scout achievements in a game's list: which ones are Scout's, duplicates merged, hidden ones dropped (rules.h), and
// each game's hook state from the SD card (hookstate.h).
#include "hookstate.h"
#include "platform.h"
#include "rules.h"
#include <cstdio>
#include <string>

static int fails = 0;
static void ok(bool c, const char* what) {
    if (!c) fails++;
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
}

static std::string bit(const char* id, const char* name, const char* desc, int mask, const char* extra = R"("_source":"trophyscout-hook",)") {
    return std::string("{\"id\":\"") + id + "\",\"name\":\"" + name + "\",\"desc\":\"" + desc + "\"," + extra +
           "\"rule\":{\"type\":\"memory\",\"value_type\":\"u8\",\"cmp\":\"&\",\"target\":" + std::to_string(mask) +
           ",\"builds\":{\"C32A27E10515B7B8\":\"main+4A2D8D8\"}}}";
}
static std::string own(const char* id, const char* name, const char* desc, const char* extra = "") {
    return std::string("{\"id\":\"") + id + "\",\"name\":\"" + name + "\",\"desc\":\"" + desc + "\"," + extra +
           R"("rule":{"type":"flag","path":"a","target":1}})";
}
static GameDef parse(const std::string& head, const std::string& achs) {
    GameDef d;
    std::string err;
    std::string text = R"({"title_id":"0100307018934000",)" + head + R"("achievements":[)" + achs + "]}";
    ok(parseGameDef(text.c_str(), d, err) && err.empty(), "list parsed");
    return d;
}
static const char* const READER = R"("reader":"json","save_files":["s.json"],)";
static const Achievement* find(const GameDef& d, const char* id) {
    for (const Achievement& a : d.achs) if (a.id == id) return &a;
    return nullptr;
}

int main(int argc, char** argv) {
    {   // a list the player had, with Scout's achievements added to it
        GameDef d = parse(READER,
            own("epee", "\xC3\x89p\xC3\xA9" "e d\xE2\x80\x99or", "Win the golden sword") + "," + own("ach_final_boss", "The End", "Beat the last boss") + "," +
            own("jp", "\xE3\x81\xAF\xE3\x81\x98\xE3\x81\xBE\xE3\x82\x8A", "x") + "," + own("same_desc", "Collector", "Find all 40 hidden relics") + "," +
            bit("golden", "EPEE D'OR", "", 1) + "," + bit("TROPHY_FINAL_BOSS", "Finale", "", 2) + "," +
            bit("jp2", "\xE3\x81\xAF\xE3\x81\x98\xE3\x81\xBE\xE3\x82\x8A", "", 4) + "," + bit("relics40", "Hoarder", "Find all 40 hidden relics!", 8) + "," +
            bit("other", "\xE3\x81\x8A\xE3\x82\x8F\xE3\x82\x8A", "", 16));
        ok(!d.hookLayer && d.achs.size() == 5, "four duplicates merged, one stays Scout's own");
        const Achievement* a = find(d, "epee");
        ok(a && a->hasHookMem && !a->scout && a->rule.type == RuleType::Flag && a->aliases.size() == 1 && a->aliases[0] == "golden",
           "same name without accents or punctuation: the list's one stays, with the hook's rule and the old id");
        a = find(d, "ach_final_boss");
        ok(a && a->hasHookMem && a->hookMem.all[0].target == 2, "same id under another prefix");
        a = find(d, "jp");
        ok(a && a->hasHookMem && a->hookMem.all[0].target == 4, "same Japanese name");
        a = find(d, "same_desc");
        ok(a && a->hasHookMem && a->hookMem.all[0].target == 8, "same description");
        a = find(d, "other");
        ok(a && a->scout && !a->hasHookMem, "another Japanese name isn't the same one");
        std::vector<Achievement> some = d.achs, dropped;
        dropHiddenAchievements(some, {"other", "epee", "unknown"}, &dropped);
        ok(some.size() == 4 && dropped.size() == 1 && dropped[0].id == "other", "one hidden: only an achievement Scout added, never the list's own");
        dropScoutAchievements(d.achs);
        ok(d.achs.size() == 4 && find(d, "epee")->hasHookMem, "hidden: only Scout's own one goes, merged ones keep their hook rule");
    }
    {   // links the player made
        const std::string list = own("boss", "The Boss", "x") + "," + own("end", "The End", "y") + "," + bit("trophy_1", "Trophy 1", "", 1) + "," +
                                 bit("trophy_2", "Trophy 2", "", 2) + "," + bit("trophy_3", "Trophy 3", "", 4) + "," + bit("trophy_4", "Trophy 4", "", 8);
        std::vector<const mem::MemRule*> rules;
        GameDef d = parse(READER, list);
        applyScoutLinks(d.achs, {{"trophy_1", {"boss", "The Boss", ""}}, {"trophy_2", {"boss", "The Boss", ""}}, {"trophy_3", {"", "Real name", "Do it"}},
                                 {"boss", {"end", "The End", ""}}, {"gone", {"end", "", ""}}});
        const Achievement* a = find(d, "boss");
        if (a) liveMemRules(*a, rules);
        ok(a && d.achs.size() == 4 && !find(d, "trophy_1") && a->rule.type == RuleType::Flag && a->hookBeside() && rules.size() == 2 && rules[0]->all[0].target == 1 &&
           rules[1]->all[0].target == 2, "two linked to one of the list: it keeps its rule, and each hook bit unlocks it");
        ok(a && a->aliases.size() == 2 && a->linked.size() == 2, "their ids are kept: old unlocks count, and the link can be undone");
        a = find(d, "trophy_3");
        ok(a && a->name == "Real name" && a->desc == "Do it" && a->linked.size() == 1 && a->scout, "linked to a name only: it takes it");
        ok(find(d, "end") && !find(d, "end")->hookBeside(), "only Scout's achievements can be linked away");

        d = parse(READER, list);
        applyScoutLinks(d.achs, {{"trophy_1", {"trophy_2", "Trophy 2", ""}}, {"trophy_2", {"end", "The End", ""}}});
        ok(find(d, "end")->linked.size() == 2 && d.achs.size() == 4, "a chain of links ends in the last one");
        d = parse(READER, list);
        applyScoutLinks(d.achs, {{"trophy_2", {"trophy_1", "Trophy 1", ""}}, {"trophy_1", {"end", "The End", ""}}});
        ok(find(d, "end")->linked.size() == 2, "whatever their order");
        d = parse(READER, list);
        applyScoutLinks(d.achs, {{"trophy_1", {"trophy_2", "", ""}}, {"trophy_2", {"trophy_1", "", ""}}});
        ok(d.achs.size() >= 5, "a circle (a file edited by hand) loses nothing more");
        d = parse(READER, list);
        applyScoutLinks(d.achs, {{"trophy_1", {"old_id", "THE BOSS!", ""}}, {"trophy_2", {"old_id", "", ""}}});
        ok(find(d, "boss")->linked.size() == 1 && find(d, "trophy_2") && find(d, "trophy_2")->linked.empty(), "the list changed: found by its name, or left alone");
    }
    {   // names from other players
        GameDef d = parse(READER, own("boss", "The Boss", "x") + "," + bit("achievement_1", "Achievement 1", "", 1) + "," + bit("achievement_2", "Achievement 2", "", 2) + "," +
                                  bit("achievement_3", "Named here", "", 4) + "," + bit("achievement_4", "Achievement 4", "", 8) + "," + bit("achievement_5", "Achievement 5", "", 16));
        applyScoutLinks(d.achs, {{"achievement_2", {"", "Mine", ""}}});
        applySharedNames(d.achs, {{"achievement_1", {"", "Chef", "Cook"}}, {"achievement_2", {"", "Theirs", ""}}, {"achievement_3", {"", "Other", ""}},
                                  {"achievement_4", {"", "MINE!", ""}}, {"achievement_5", {"", "The boss", ""}}, {"boss", {"", "No", ""}}});
        ok(find(d, "achievement_1")->name == "Chef" && find(d, "achievement_1")->desc == "Cook" && find(d, "achievement_1")->linked.empty(), "a shared name: only a name, the player can still link it");
        ok(find(d, "achievement_2")->name == "Mine" && find(d, "achievement_3")->name == "Named here" && find(d, "boss")->name == "The Boss", "the player's own name and the list's stay");
        ok(find(d, "achievement_4")->name == "Achievement 4" && find(d, "achievement_5")->name == "Achievement 5", "a name that is taken isn't given twice");
        ok(scoutUnnamed(*find(d, "achievement_4")) && !scoutUnnamed(*find(d, "achievement_1")) && !scoutUnnamed(*find(d, "achievement_2")), "which ones still need a name");
    }
    {   // never merge on a doubtful sign
        GameDef d = parse(READER,
            own("a", "One", "Complete the chapter") + "," + own("b", "Two", "Complete the chapter") + "," + own("ach_01", "Three", "x") + "," +
            own("c", "Four", "Secret of the ruins") + "," +
            bit("s1", "Five", "Complete the chapter", 1) + "," + bit("trophy_01", "Six", "", 2) + "," +
            bit("s2", "Seven", "Secret of the ruins", 4) + "," + bit("s3", "Eight", "Secret of the ruins", 8));
        ok(d.achs.size() == 8, "a shared description, or ids that are only numbers, merge nothing");
    }
    {   // who made what
        GameDef d = parse(R"("_trophyscout_hook":{"created_list":true},)", bit("x", "X", "", 1, ""));
        ok(d.hookLayer && d.achs[0].scout, "a list Scout created: all of it is Scout's");
        d = parse("", bit("x", "X", "", 1, R"("_source":"trophyscout-memsearch",)"));
        ok(d.hookLayer, "a list with only memory search finds is laid over the game's own one too");
        d = parse(READER, own("x", "X", "", R"("_source":"steam",)"));
        ok(!d.hookLayer && !d.achs[0].scout, "another _source isn't Scout's");
        d = parse("", bit("x", "X", "", 1, ""));
        ok(!d.hookLayer && !d.achs[0].scout, "a memory achievement written by hand isn't Scout's");
    }
    if (argc > 1) {   // hook states
        const std::string root = std::string(argv[1]) + "/", data = root + "switch/TrophyNX";
        auto put = [&](const std::string& dir, const std::string& f) { makeDirs(root + dir); writeFile(root + dir + "/" + f, "x"); };
        put("switch/TrophyScout/drafts", "0100000000000001.json");
        put("switch/TrophyScout/drafts", "0100000000000002.json");
        put("switch/TrophyScout/hooks/0100000000000002", "hook.txt");
        put("switch/TrophyScout/drafts", "a_dumped_game.json");
        put("atmosphere/exefs_patches/TrophyScout_0100000000000003", "C32A27E10515B7B8.ips");
        put("atmosphere/exefs_patches/GameUnlockNX_0100000000000004", "C32A27E10515B7B8.ips");
        put("atmosphere/exefs_patches/TrophyScout_0100000000000005", "readme.txt");
        put("atmosphere/exefs_patches/SomethingElse", "C32A27E10515B7B8.ips");
        makeDirs(data);
        writeFile(data + "/stale_patches.txt", "0100000000000003 AAAAAAAAAAAAAAAA\n0100000000000009 BBBBBBBBBBBBBBBB\n");
        std::map<uint64_t, HookState> s = readHookStates(root, data);
        ok(s.size() == 4 && s[0x0100000000000001] == HookState::Analyzed && s[0x0100000000000002] == HookState::Ready, "analyzed, hook made");
        ok(s[0x0100000000000003] == HookState::Stale && s[0x0100000000000004] == HookState::Installed, "out of date, installed (old folder name)");
        forgetStalePatch(data, 0x0100000000000003);
        s = readHookStates(root, data);
        ok(s[0x0100000000000003] == HookState::Installed, "made again: no longer out of date");
    }
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
