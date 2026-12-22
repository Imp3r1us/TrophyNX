// Names and points on a hook's achievements (source/naming.*): grades, Steam's percentages, the player's links.
#include "naming.h"

#include <cstdio>

#define NCHECK(cond)                                                    \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

int runNamingTests() {
    int failures = 0;
    using reflist::pointsOf;
    NCHECK(pointsOf("bronze") == 10 && pointsOf("Silver") == 25 && pointsOf("gold") == 50 && pointsOf("platinum") == 100);
    NCHECK(pointsOf("89.6%") == 10 && pointsOf("30%") == 10 && pointsOf("29.9%") == 25 && pointsOf("10%") == 25);
    NCHECK(pointsOf("9.9%") == 50 && pointsOf("3%") == 50 && pointsOf("2.9%") == 100 && pointsOf("0%") == 100);
    NCHECK(pointsOf("") == 0 && pointsOf("%") == 0 && pointsOf("12") == 0 && pointsOf("x%") == 0 && pointsOf("120%") == 0 && pointsOf("nan%") == 0);

    // Steam's answer: percent as text today, a number before.
    const auto pc = naming::parsePercentages("{\"achievementpercentages\":{\"achievements\":[{\"name\":\"ACH_A\",\"percent\":\"64.9\"},"
                                             "{\"name\":\"ACH_B\",\"percent\":4.5},{\"name\":\"\",\"percent\":\"1\"},{\"name\":\"ACH_C\"}]}}");
    NCHECK(pc.size() == 2 && pc.at("ACH_A") == "64.9%" && pc.at("ACH_B") == "4.5%");
    NCHECK(naming::parsePercentages("<html>").empty() && naming::parsePercentages("{\"achievementpercentages\":{}}").empty());

    std::string text = "# source: Steam 1 Game\n# appid: 1\nACH_A | Welcome | Finish the tutorial\nACH_B | Giant Slayer | Defeat the first boss | hidden\n"
                       "ACH_C | Untouched | Never get hit |  | 1.5%\n";
    NCHECK(naming::addGrades(text, pc, true) == 2);
    reflist::List list;
    std::string why;
    NCHECK(reflist::parse(text, list, why) && list.entries.size() == 3 && naming::hasGrades(list));
    NCHECK(list.entries[0].grade == "64.9%" && !list.entries[0].hidden && list.entries[1].grade == "4.5%" && list.entries[1].hidden && list.entries[2].grade == "1.5%");
    NCHECK(naming::addGrades(text, pc, true) == 0);   // once

    // The game's own name for it says little: the words of the description help.
    NCHECK(naming::suggest("ACH_KILL_BOSS_1", list)[0] == 1);
    NCHECK(naming::suggest("ACH_TUTORIAL_END", list)[0] == 0);
    NCHECK(naming::likeness("ACH_C", list.entries[2]) == 100 && naming::likeness("ACH_QUUX", list.entries[2]) == 0);

    const naming::Links links = naming::parseLinks("# note\nACH_KILL_BOSS_1 = ACH_B\r\nACH_X = -\nbroken\n");
    NCHECK(links.size() == 2 && links.at("ACH_KILL_BOSS_1") == "ACH_B" && naming::parseLinks(naming::linksText(links)) == links);

    // A link takes the name from the one that had guessed it, and gives the points.
    std::vector<hook::Achievement> a(4);
    a[0].name = "ACH_WELCOME"; a[0].display = "Welcome";
    a[1].name = "ACH_KILL_BOSS_1"; a[1].value = 1;
    a[2].name = "ACH_BOSS_9"; a[2].value = 2; a[2].display = "Giant Slayer";
    a[3].name = "ACH_X"; a[3].value = 3; a[3].display = "Untouched";
    std::vector<hook::Achievement> b = a;
    naming::apply(b, list, links);
    NCHECK(b[0].points == 10 && b[0].desc == "Finish the tutorial" && !b[0].linked);
    NCHECK(b[1].display == "Giant Slayer" && b[1].points == 50 && b[1].hidden && b[1].linked);
    NCHECK(b[2].display.empty() && b[2].points == 0 && b[3].display.empty() && b[3].linked);

    // On an installed hook: the TrophyNX list changes, its other achievements don't.
    hook::Result r;
    r.ok = true;
    r.build_id_full = "95242479FF9760B27C62E8D9FD4FDC8F";
    r.build_id = r.build_id_full.substr(0, 16);
    r.counter = 0x1000;
    r.bits = 0x1008;
    r.by_name = true;
    r.enum_name = "names (C string)";
    r.achievements = a;
    hook::Target target;
    target.method = "Achievements.Unlock";
    target.address = 0x100;
    target.cave = 0x200;
    r.hooks.push_back(target);
    std::string trophynx, hook_txt, out_list;
    hook::MergeStats st;
    NCHECK(hook::mergeList("{\"title_id\":\"X\",\"name\":\"Game\",\"achievements\":[{\"id\":\"own\",\"name\":\"Mine\",\"points\":10}]}", r, "X", "Game", trophynx, st, why));
    NCHECK(st.added == 3 && st.left_out == 1);   // ACH_KILL_BOSS_1 had no name
    NCHECK(naming::relink(hook::infoText(r), trophynx, "X", list, links, hook_txt, out_list, why));
    NCHECK(hook_txt.find("ach 1 ACH_KILL_BOSS_1\tGiant Slayer\n") != std::string::npos && hook_txt.find("ach 2 ACH_BOSS_9\t\n") != std::string::npos);
    NCHECK(out_list.find("\"id\": \"ach_kill_boss_1\"") != std::string::npos && out_list.find("\"points\": 50") != std::string::npos);
    NCHECK(out_list.find("Mine") != std::string::npos && out_list.find("names (C string)") != std::string::npos);
    // Not installed, or another version's hook is: the list isn't touched.
    NCHECK(naming::relink(hook::infoText(r), "", "X", list, links, hook_txt, out_list, why) && out_list.empty());
    r.build_id_full[0] = '0';
    NCHECK(naming::relink(hook::infoText(r), trophynx, "X", list, links, hook_txt, out_list, why) && out_list.empty());

    // The flat 10 of older versions: only what Scout added, only when the list knows better.
    std::string regraded;
    NCHECK(naming::regrade(trophynx, list, regraded) == 2);   // Giant Slayer 50, Untouched 100; Welcome is worth 10
    NCHECK(regraded.find("\"points\": 50") != std::string::npos && regraded.find("\"points\": 100") != std::string::npos);
    std::string again;
    NCHECK(naming::regrade(regraded, list, again) == 0 && again.empty() && naming::regrade("not json", list, again) == 0);
    return failures;
}
