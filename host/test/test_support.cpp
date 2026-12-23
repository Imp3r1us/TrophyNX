// g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_support.cpp source/rules.cpp source/memrules.cpp source/fileutil.cpp
//     source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/test_support && /tmp/test_support
// Support status of a game ("support" of a definition, romfs/support.json): parsing, and that only what has evidence
// is claimed. Run from the repository root (it also reads romfs/games and romfs/support.json).
#include "rules.h"
#include <cstdio>
#include <string>

static int fails = 0;
static void check(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }

static Game gameFrom(const char* json) {
    GameDef d;
    std::string err;
    Game g;
    if (!parseGameDef(json, d, err)) return g;
    applyGameDef(g, d);
    return g;
}

int main() {
    const char* base = R"({"title_id": "0100000000001000", "name": "T", "reader": "json", "save_files": ["s"], %s
                           "achievements": [{"id": "a", "name": "A", "desc": "", "rule": {"type": "flag", "path": "x"}}]})";
    char buf[1024];
    auto def = [&](const char* support) { snprintf(buf, sizeof(buf), base, support); return gameFrom(buf); };

    // a save-based list with no "support": supported, not verified
    Game g = def("");
    check(g.hasDefinition && supportLevel(g) == SupportLevel::NeedsTesting, "no support block -> needs testing");
    check(g.achs.size() == 1, "achievements still parsed next to support");

    g = def(R"("support": {"status": "tested", "tested": [{"version": "1.0.2", "evidence": "issue #9", "date": "2026-12-01"}],
                           "limits": "DLC not read", "ref": "issue #9"},)");
    check(supportLevel(g) == SupportLevel::Tested, "tested with evidence -> tested");
    check(g.support.tested.size() == 1 && g.support.tested[0].version == "1.0.2" && g.support.tested[0].date == "2026-12-01",
          "confirmation fields parsed");
    check(g.support.limits == "DLC not read" && g.support.ref == "issue #9", "limits and ref parsed");

    g = def(R"("support": {"status": "tested"},)");
    check(supportLevel(g) == SupportLevel::NeedsTesting, "tested without any confirmation -> needs testing");
    g = def(R"("support": {"status": "tested", "tested": [{"version": "1.0"}]},)");
    check(supportLevel(g) == SupportLevel::NeedsTesting, "tested whose confirmation has no evidence -> needs testing");
    bool explained = false;
    for (const std::string& s : supportLog(g)) if (s.find("ignored") != std::string::npos) explained = true;
    check(explained, "log says why tested was not used");

    g = def(R"("support": {"status": "verified!!"},)");
    check(supportLevel(g) == SupportLevel::NeedsTesting, "unknown status -> needs testing");
    g = def(R"("support": {"status": "requested"},)");
    check(supportLevel(g) == SupportLevel::NeedsTesting, "requested on a game that has a list is ignored");
    g = def(R"("support": {"status": "in_progress", "ref": "issue #3"},)");
    check(supportLevel(g) == SupportLevel::InProgress, "in progress");
    g = def(R"("support": "tested",)");
    check(supportLevel(g) == SupportLevel::NeedsTesting, "support that isn't an object is ignored");

    // play-time set: nothing to verify, whatever it claims
    g = gameFrom(R"({"title_id": "0100000000002000", "name": "P", "reader": "", "save_files": [],
                     "support": {"status": "tested", "tested": [{"evidence": "x"}]},
                     "achievements": [{"id": "h", "name": "H", "desc": "", "rule": {"type": "playtime_hours", "target": 1}}]})");
    check(supportLevel(g) == SupportLevel::PlaytimeOnly, "tested play-time set -> play-time only");
    g = gameFrom(R"({"title_id": "0100000000002000", "name": "P", "reader": "", "save_files": [],
                     "support": {"status": "in_progress", "ref": "issue #35"}, "achievements": []})");
    check(supportLevel(g) == SupportLevel::InProgress, "play-time set being worked on -> in progress");

    // games without a list: only the index can say anything
    Game none;
    none.id = 0x0100000000003000ULL;
    check(supportLevel(none) == SupportLevel::None, "no list, no entry -> none");
    std::map<uint64_t, SupportInfo> idx;
    std::string err;
    check(parseSupportIndex(R"({"games": {"0100000000003000": {"name": "R", "status": "requested", "ref": "issue #1"},
                                          "0100000000004000": {"name": "W", "status": "in_progress"},
                                          "12": {"status": "requested"},
                                          "0100000000005000": {"name": "X", "status": "tested", "tested": [{"evidence": "e"}]}}})",
                            idx, err), "index parsed");
    check(!err.empty() && idx.size() == 3, "bad title ID reported and skipped");
    none.support = idx[0x0100000000003000ULL];
    check(supportLevel(none) == SupportLevel::Requested && none.support.ref == "issue #1", "requested from the index");
    none.support = idx[0x0100000000004000ULL];
    check(supportLevel(none) == SupportLevel::InProgress, "in progress from the index");
    none.support = idx[0x0100000000005000ULL];
    check(supportLevel(none) == SupportLevel::None, "tested in the index (no list) -> none");
    idx.clear();
    parseSupportIndex(R"({"hooks": {"0100000000006000": {"name": "H", "status": "works", "evidence": "e"},
                                    "0100000000007000": {"name": "H", "status": "works"}}})", idx, err);
    check(idx[0x0100000000006000ULL].hook == "works" && idx[0x0100000000007000ULL].hook == "untested", "a hook works only with evidence");
    err.clear();
    check(!parseSupportIndex("{not json", idx, err) && !err.empty(), "invalid index reported");

    // the shipped lists: every "tested" game resolves to Tested, and the index loads
    std::map<uint64_t, GameDef> defs;
    std::string errors;
    std::vector<std::string> loaded;
    loadGameDefs("romfs/games", defs, errors, loaded);
    check(!defs.empty() && errors.empty(), "romfs/games loads without errors");
    int tested = 0, claimed = 0;
    for (auto& kv : defs) {
        Game r;
        applyGameDef(r, kv.second);
        if (kv.second.support.status == "tested") claimed++;
        if (supportLevel(r) == SupportLevel::Tested) tested++;
    }
    check(claimed > 0 && tested == claimed, "every shipped \"tested\" list has its evidence");
    std::map<uint64_t, SupportInfo> shipped;
    errors.clear();
    loadSupportIndex("romfs/support.json", shipped, errors);
    check(errors.empty() && !shipped.empty(), "romfs/support.json loads");
    for (auto& kv : shipped) if (!kv.second.status.empty()) check(!defs.count(kv.first), "index entries are games without a list");
    auto from = [&](uint64_t id) {
        Game r;
        if (defs.count(id)) applyGameDef(r, defs[id]);
        r.support.hook = shipped.count(id) ? shipped[id].hook : "";
        return unlockSource(r);
    };
    check(from(0x01004D501F078000ULL) == UnlockSource::Hook, "War in the North needs a hook");
    check(from(0x0100B04011742000ULL) == UnlockSource::SaveOrHook, "Monster Hunter Rise reads the save");
    check(from(0x01002B30028F6000ULL) == UnlockSource::Save, "Celeste reads the save, no hook known");
    check(from(0x01004D300C5AE000ULL) == UnlockSource::None, "a play-time set without a known hook claims nothing");
    check(shipped[0x010062B01525C000ULL].status == "requested" && shipped[0x010062B01525C000ULL].hook == "works", "a requested game keeps its hook");

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
