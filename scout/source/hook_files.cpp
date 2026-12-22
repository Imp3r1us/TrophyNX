// What a hook leaves on the SD card: the TrophyNX list, hook.txt, the patch; installing and removing.
#include "hook_internal.h"

namespace hook {

// The hook's part of a TrophyNX list. Generated achievements carry "_source": kHookSource; a memory rule for an
// achievement the list already had (with its own rule: TrophyNX takes one rule per achievement) is kept beside
// it as "_hook_rule" (TrophyNX 0.38.1+ reads it: either rule unlocks); "_trophyscout_hook" at the top says what was added. Uninstalling
// removes exactly these.
static const char* const kHookSource = "trophyscout-hook";

static std::string matchKey(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') o += static_cast<char>(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += c;
    }
    return o;
}

static json::Value hookRule(const Result& r, const Achievement& a) {
    char addr[64], mask[16];
    std::snprintf(addr, sizeof(addr), "main+%llX", static_cast<unsigned long long>(r.bits + static_cast<u64>(a.value) / 8));
    std::snprintf(mask, sizeof(mask), "0x%X", 1u << (a.value % 8));
    json::Value rule = json::Value::object();
    rule.set("type", json::Value::str("memory"));
    rule.set("value_type", json::Value::str("u8"));
    rule.set("cmp", json::Value::str("&"));
    rule.set("target", json::Value::str(mask));
    json::Value builds = json::Value::object();
    builds.set(r.build_id, json::Value::str(addr));
    rule.set("builds", builds);
    return rule;
}

// Takes the hook's additions out of a list. Returns true if the list was made by the hook alone.
static bool removeHookPart(json::Value& root) {
    bool created = false;
    if (const json::Value* meta = root.get("_trophyscout_hook")) {
        const json::Value* c = meta->get("created_list");
        created = c && c->type == json::Value::Bool && c->b;
    }
    root.erase("_trophyscout_hook");
    if (json::Value* achs = root.get("achievements")) {
        if (achs->isArray()) {
            std::vector<json::Value> keep;
            for (auto& a : achs->items) {
                if (a.text("_source") == kHookSource) continue;
                a.erase("_hook_rule");
                a.erase("_hook_alt_rules");
                if (const json::Value* f = a.get("_hook_filled")) {   // had no rule: back to none
                    if (f->type == json::Value::Bool && f->b) a.erase("rule");
                    a.erase("_hook_filled");
                }
                keep.push_back(a);
            }
            achs->items.swap(keep);
        }
    }
    return created;
}

bool mergeList(const std::string& existing, const Result& r, const std::string& title_id, const std::string& game_name,
               std::string& out, MergeStats& st, std::string& why) {
    st = MergeStats();
    json::Value root;
    bool created = existing.find_first_not_of(" \t\r\n") == std::string::npos;
    if (created) {
        root = json::Value::object();
        root.set("title_id", json::Value::str(title_id));
        root.set("name", json::Value::str(game_name));
    } else {
        if (!json::parse(existing, root, why) || !root.isObject()) {
            why = "the existing TrophyNX list isn't valid JSON (" + (why.empty() ? std::string("not an object") : why) +
                  "): left as it is";
            return false;
        }
        created = removeHookPart(root);   // an earlier install of the hook: replaced, not added twice
    }
    json::Value* achs = root.get("achievements");
    if (!achs) achs = &root.set("achievements", json::Value::array());
    if (!achs->isArray()) {
        why = "the existing TrophyNX list's \"achievements\" isn't a list: left as it is";
        return false;
    }
    st.kept = achs->items.size();

    std::vector<std::string> ids;
    for (const auto& a : achs->items) ids.push_back(a.text("id"));
    std::vector<json::Value> added;
    // By name with a PC list: TrophyNX gets the list's achievements, not every name the hook knows (game literals,
    // ids found in main, C# names: Heavenly Bodies had 158 for 25). A name that matched nothing keeps its bit.
    // Two names for one achievement (complete_sunlight, SteamAchievement.CompleteSunlight): TrophyNX can't read
    // "this bit or that one", so the first name's rule counts (the PC list's ids come first, and every unlock so
    // far came from those); the others go in "_hook_alt_rules", which TrophyNX doesn't read.
    bool only_listed = false;
    if (r.by_name) {
        for (const Achievement& a : r.achievements) only_listed = only_listed || (!a.display.empty() && !a.linked && a.name.rfind("probe_", 0) != 0);
    }
    std::map<std::string, json::Value*> by_display;   // matchKey(display) -> its entry, in the list or added
    std::map<std::string, size_t> added_display;      // matchKey(display) -> index in `added`
    auto addAlt = [&](json::Value& e, const Achievement& a) {
        json::Value* alts = e.get("_hook_alt_rules");
        if (!alts || !alts->isArray()) alts = &e.set("_hook_alt_rules", json::Value::array());
        json::Value alt = hookRule(r, a);
        alt.set("_name", json::Value::str(a.name));
        alts->items.push_back(alt);
        ++st.alt;
    };
    for (const Achievement& a : r.achievements) {
        if (a.name.rfind("probe_", 0) == 0) continue;   // events file lines kept for "check the running game" only
        const std::string pretty = a.display.empty() ? analyzer::prettyAchievementName(a.name) : a.display;
        const std::string slug = analyzer::slugify(a.name);
        const std::string dkey = only_listed && !a.display.empty() ? matchKey(a.display) : std::string();
        if (!dkey.empty()) {
            const auto ad = added_display.find(dkey);
            if (ad != added_display.end()) {
                addAlt(added[ad->second], a);
                continue;
            }
            const auto bd = by_display.find(dkey);
            if (bd != by_display.end()) {
                addAlt(*bd->second, a);
                continue;
            }
        }
        // The same achievement in the list: same id, or same name (lists usually take the PC names), or the list's
        // "steam" API name is the hook's id (lists made from Steam; TrophyNX's layerHookDef matches the same way).
        json::Value* same = nullptr;
        for (auto& e : achs->items) {
            const std::string steam = matchKey(e.text("steam"));
            if (e.text("id") == slug || (!matchKey(e.text("name")).empty() && matchKey(e.text("name")) == matchKey(pretty)) ||
                (!a.display.empty() && matchKey(e.text("id")) == matchKey(a.name)) ||
                (!steam.empty() && steam == matchKey(a.name))) {
                same = &e;
                break;
            }
        }
        if (same) {
            if (!dkey.empty()) by_display[dkey] = same;
            json::Value* rule = same->get("rule");
            if (!rule || !rule->isObject()) {   // no rule TrophyNX can use: the hook's becomes it
                same->set("rule", hookRule(r, a));
                same->set("_hook_filled", json::Value::boolean(true));
                ++st.filled;
            } else {
                same->set("_hook_rule", hookRule(r, a));
                ++st.beside;
            }
            continue;
        }
        if (only_listed && a.display.empty() && !a.linked) {
            ++st.left_out;
            continue;
        }
        std::string id = slug;
        for (int n = 2; std::find(ids.begin(), ids.end(), id) != ids.end(); ++n) id = slug + "_" + std::to_string(n);
        ids.push_back(id);
        json::Value e = json::Value::object();
        e.set("id", json::Value::str(id));
        e.set("name", json::Value::str(pretty));
        e.set("desc", json::Value::str(a.desc));
        e.set("points", json::Value::num(std::to_string(a.points ? a.points : 10)));
        if (a.hidden) e.set("hidden", json::Value::boolean(true));
        e.set("rule", hookRule(r, a));
        e.set("_source", json::Value::str(kHookSource));
        e.set("_enum_value", json::Value::num(std::to_string(a.value)));
        if (!dkey.empty()) added_display[dkey] = added.size();
        added.push_back(e);
        ++st.added;
    }
    for (auto& e : added) achs->items.push_back(e);

    json::Value meta = json::Value::object();
    meta.set("note", json::Value::str("Added by TrophyScout's unlock hook: needs atmosphere/exefs_patches/TrophyScout_" + title_id +
                                      "/" + r.build_id_full + ".ips (same game version) and Atmosphere's cheat service on. "
                                      "Uninstalling the hook removes what has \"_source\": \"" + kHookSource + "\", the "
                                      "\"_hook_rule\" fields and the rules marked \"_hook_filled\", nothing else."));
    meta.set("build", json::Value::str(r.build_id_full));
    meta.set("created_list", json::Value::boolean(created));
    meta.set("enum", json::Value::str(r.enum_name));
    json::Value hooks = json::Value::array();
    for (const auto& h : r.hooks) hooks.items.push_back(json::Value::str(h.method));
    meta.set("hooks", hooks);
    char counter[64];
    std::snprintf(counter, sizeof(counter), "main+%llX", static_cast<unsigned long long>(r.counter));
    meta.set("calls_counter", json::Value::str(std::string(counter) + " (u32: how often the game called a hooked method)"));
    root.set("_trophyscout_hook", meta);
    out = json::write(root);
    return true;
}

bool unmergeList(const std::string& existing, std::string& out, bool& remove_file, std::string& why) {
    remove_file = false;
    json::Value root;
    if (!json::parse(existing, root, why) || !root.isObject()) {
        why = "the TrophyNX list isn't valid JSON: left as it is";
        return false;
    }
    remove_file = removeHookPart(root);
    out = json::write(root);
    return true;
}

std::string trophyList(const Result& r, const std::string& title_id, const std::string& game_name) {
    std::string out, why;
    MergeStats st;
    mergeList("", r, title_id, game_name, out, st, why);
    return out;
}

// An events file with only probe_ lines: nothing for TrophyNX, so its own list for the game stays.
static bool probesOnly(const Result& r) {
    for (const auto& a : r.achievements) {
        if (a.name.rfind("probe_", 0) != 0) return false;
    }
    return true;
}

bool writeFiles(const Result& r, const std::string& dir, const std::string& title_id, const std::string& game_name,
                std::string& why, bool with_readme, bool with_list) {
    const std::string patch_dir = dir + "/atmosphere/exefs_patches/TrophyScout_" + title_id;
    const std::string list_dir = dir + "/switch/TrophyNX/games";
    if (!mkdirs(patch_dir) || !mkdirs(list_dir)) {
        why = "can't create " + dir;
        return false;
    }
    const std::string list = trophyList(r, title_id, game_name);
    std::string readme;
    readme += "Unlock hook for " + game_name + " (" + title_id + "), made by TrophyScout\n\n";
    readme += "Only for this exact version of the game: build " + r.build_id_full + ".\n";
    readme += "After a game update, make it again (the update changes the build).\n\n";
    if (r.record) {
        readme += "RECORDING hook (to find which events an action runs, not to unlock anything): each of the\n";
        readme += std::to_string(r.hooks.size()) + " hooked functions counts its runs in the u8 at main+" + hexOf(r.bits) +
                  " + its index. On the console, in TrophyNX: Scout > Tools >\nCheck the running game takes a snapshot; "
                  "check again after doing nothing for a few seconds, then after the action.\nThe events that ran only "
                  "during the action are listed. Uninstall it when done (Hook tab, Y twice).\n\n";
    }
    readme += "What it does: when the game unlocks an achievement it calls";
    for (const auto& h : r.hooks) readme += "\n  " + h.method;
    readme += r.by_name ? "\nwith the achievement's name. The patch makes that call look the name up in a table of the\n"
                          "achievements' names (from the PC list) and set its bit"
                        : "\nwith the achievement's " + r.enum_name + " value. The patch makes that call first set one bit";
    if (r.by_name) readme += "\n(the hash of the last name seen is at " + hexOf(r.counter + 4) + ": a name not in the list sets no bit)";
    readme += "\n";
    readme += "in main's free memory; TrophyNX's live module reads the bit and unlocks the achievement.\n";
    if (!r.reenabled.empty()) {
        readme += "The Switch version swapped its achievement checks for empty ones; the patch sends those back to the\n"
                  "real checks of the class they replace: " + r.reenabled + "\n";
    }
    if (r.resync.empty()) {
        readme += "Only unlocks from now on are seen, not the ones earned before the patch.\n\n";
    } else {
        readme += "Achievements earned before the patch: the game's own resync, which the Switch version never calls,\n"
                  "is called by the patch once the save has loaded, and resends them through the same calls:\n  " +
                  r.resync + "\n\n";
    }
    readme += "Install: copy the atmosphere and switch folders of this folder to the root of the SD card,\n";
    readme += "make sure Atmosphere's cheats are on (TrophyNX reads memory through them), restart the game.\n";
    readme += "Uninstall: delete sdmc:/atmosphere/exefs_patches/TrophyScout_" + title_id + "\n";
    readme += "The list here is the hook's alone. On the console, installing from the Hook tab adds it to TrophyNX's\n"
              "own list for the game instead (its save rules stay; uninstalling takes out only what the hook added).\n\n";
    readme += "Check: the u32 at " + hexOf(r.counter) + " in main (EdiZon / Breeze) counts the hooked calls.\n\n";
    readme += "How it was found:\n";
    for (const auto& l : r.log) readme += "  " + l + "\n";
    const std::string info = infoText(r);
    // hook.txt only in the package (install() writes to the SD card's root without the README).
    if ((with_readme && !writeFile(dir + "/hook.txt", info.data(), info.size())) ||
        !writeFile(patch_dir + "/" + r.build_id_full + ".ips", r.ips.data(), r.ips.size()) ||
        (with_list && !probesOnly(r) && !writeFile(list_dir + "/" + title_id + ".json", list.data(), list.size())) ||
        (with_readme && !writeFile(dir + "/README.txt", readme.data(), readme.size()))) {
        why = "can't write the hook files in " + dir;
        return false;
    }
    return true;
}

static bool g_direct_report = false;   // off by default: it can freeze the game

void setDirectReport(bool on) { g_direct_report = on; }
bool directReport() { return g_direct_report; }

bool hasReport(const Result& r) {
    for (const auto& l : r.log)
        if (l.rfind("direct report:", 0) == 0) return true;
    return false;
}

std::string infoText(const Result& r) {
    std::string o = "# TrophyScout hook (read by \"check the running game\")\n";
    o += "build " + r.build_id_full + "\n";
    o += "counter " + hexOf(r.counter) + "\n";
    o += "bits " + hexOf(r.bits) + "\n";
    o += std::string("by_name ") + (r.by_name ? "1" : "0") + "\n";
    if (r.record) o += "record 1\n";
    if (!r.record) o += std::string("report ") + (hasReport(r) ? "1" : "0") + "\n";
    if (r.report_status && hasReport(r)) o += "report_status " + hexOf(r.report_status) + "\nreport_latch 1\n";
    if (r.resync_state && !r.resync.empty()) o += "resync " + hexOf(r.resync_state) + " " + r.resync + "\n";
    for (const auto& h : r.hooks) {
        const u32 branch = r.engine == "level5" ? level5::armB(h.address, h.cave)   // 32-bit main: an A32 b
                           : 0x14000000u | (static_cast<u32>((static_cast<s64>(h.cave) - static_cast<s64>(h.address)) / 4) & 0x3FFFFFFu);
        o += "hook " + hexOf(h.address) + " " + hexOf(branch) + " " + h.method + "\n";
    }
    // Per hook, for the next build (hook::retarget): the masked code at its entry, then who it is.
    for (size_t i = 0; i < r.hooks.size() && i < r.signatures.size(); ++i) {
        if (r.signatures[i].empty()) continue;
        o += "sig " + hexOf(r.hooks[i].address) + " " + r.signatures[i] + " " + (r.engine.empty() ? "-" : r.engine) + " " +
             r.hooks[i].method + "\n";
    }
    for (const auto& a : r.achievements) {
        o += "ach " + std::to_string(a.value) + " " + a.name + "\t" + a.display + "\n";
    }
    return o;
}

static bool unhexBytes(const std::string& t, std::vector<u8>& out) {
    out.clear();
    if (t.size() % 2) return false;
    for (size_t i = 0; i < t.size(); i += 2) {
        auto nib = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
        const int h = nib(t[i]), l = nib(t[i + 1]);
        if (h < 0 || l < 0) return false;
        out.push_back(static_cast<u8>(h << 4 | l));
    }
    return true;
}

bool parseInfo(const std::string& text, Info& out, std::string& why) {
    out = Info();
    size_t at = 0;
    while (at < text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(at, nl - at);
        at = nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t sp = line.find(' ');
        const std::string key = line.substr(0, sp), rest = sp == std::string::npos ? std::string() : line.substr(sp + 1);
        if (key == "build") out.build = rest;
        else if (key == "counter") out.counter = std::strtoull(rest.c_str(), nullptr, 0);
        else if (key == "bits") out.bits = std::strtoull(rest.c_str(), nullptr, 0);
        else if (key == "by_name") out.by_name = rest == "1";
        else if (key == "record") out.record = rest == "1";
        else if (key == "report") out.report = rest == "1" ? 1 : 0;
        else if (key == "report_status") out.report_status = std::strtoull(rest.c_str(), nullptr, 0);
        else if (key == "report_latch") out.report_latch = rest == "1";
        else if (key == "resync") {
            char* end = nullptr;
            out.resync_state = std::strtoull(rest.c_str(), &end, 0);
            out.resync = *end == ' ' ? std::string(end + 1) : std::string(end);
        } else if (key == "sig") {
            // sig <address> <bytes hex> <mask hex> <engine> <identity...>
            Info::Sig g;
            size_t p = 0;
            auto word = [&]() {
                const size_t e = rest.find(' ', p);
                std::string w = rest.substr(p, e == std::string::npos ? std::string::npos : e - p);
                p = e == std::string::npos ? rest.size() : e + 1;
                return w;
            };
            g.address = std::strtoull(word().c_str(), nullptr, 0);
            const std::string b = word(), m = word();
            g.engine = word();
            if (g.engine == "-") g.engine.clear();
            g.identity = rest.substr(p);
            if (unhexBytes(b, g.bytes) && unhexBytes(m, g.mask) && g.bytes.size() == g.mask.size()) out.sigs.push_back(g);
        }
        else if (key == "hook") {
            char* end = nullptr;
            const u64 addr = std::strtoull(rest.c_str(), &end, 0);
            const u32 branch = static_cast<u32>(std::strtoul(end, &end, 0));
            out.hooks.emplace_back(addr, branch);
            out.methods.push_back(*end == ' ' ? std::string(end + 1) : std::string(end));
        } else if (key == "ach") {
            const size_t sp2 = rest.find(' ');
            if (sp2 == std::string::npos) continue;
            Achievement a;
            a.value = std::strtoll(rest.substr(0, sp2).c_str(), nullptr, 10);
            const std::string names = rest.substr(sp2 + 1);
            const size_t tab = names.find('\t');
            a.name = names.substr(0, tab);
            if (tab != std::string::npos) a.display = names.substr(tab + 1);
            out.achievements.push_back(a);
        }
    }
    if (out.build.empty() || !out.counter || !out.bits || out.hooks.empty()) {
        why = "hook.txt is incomplete";
        return false;
    }
    return true;
}

static std::string patchPath(const Result& r, const std::string& root, const std::string& title_id) {
    return root + "/atmosphere/exefs_patches/TrophyScout_" + title_id + "/" + r.build_id_full + ".ips";
}

// Where versions before 0.6.0 (named GameUnlockNX) installed the patch.
static std::string legacyDir(const std::string& root, const std::string& title_id) {
    return root + "/atmosphere/exefs_patches/GameUnlockNX_" + title_id;
}

static bool exists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

// A whole TrophyNX list written by versions before 0.15 (it replaced the game's list, kept as .json.bak).
static bool legacyList(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    char buf[1024];
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, fp);
    std::fclose(fp);
    buf[n] = 0;
    return std::strstr(buf, "TrophyScout unlock hook") != nullptr || std::strstr(buf, "GameUnlockNX unlock hook") != nullptr;
}

static bool readText(const std::string& path, std::string& out) {
    out.clear();
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    char buf[16384];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), fp)) > 0;) out.append(buf, n);
    std::fclose(fp);
    return true;
}

// Deletes a patch installed under the old name, so the game isn't patched twice.
static void removeLegacy(const Result& r, const std::string& root, const std::string& title_id) {
    std::remove((legacyDir(root, title_id) + "/" + r.build_id_full + ".ips").c_str());
    rmdir(legacyDir(root, title_id).c_str());   // only if empty
}

// This exact patch (another hook for the same build, e.g. events vs recording, has the same file name).
static bool samePatch(const std::string& path, const std::vector<u8>& ips) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    std::vector<u8> have;
    u8 buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), fp)) > 0;) have.insert(have.end(), buf, buf + n);
    std::fclose(fp);
    return have == ips;
}

bool installed(const Result& r, const std::string& root, const std::string& title_id) {
    return samePatch(patchPath(r, root, title_id), r.ips) ||
           samePatch(legacyDir(root, title_id) + "/" + r.build_id_full + ".ips", r.ips);
}

// The hook's achievements out of TrophyNX's list; what the list had before stays.
static bool takeOutOfList(const std::string& root, const std::string& title_id, std::string& why) {
    const std::string list = root + "/switch/TrophyNX/games/" + title_id + ".json";
    const std::string bak = list + ".bak";
    if (legacyList(list)) {
        std::remove(list.c_str());   // before 0.15 the list was the hook's alone: the original comes back
        if (exists(bak)) std::rename(bak.c_str(), list.c_str());
        return true;
    }
    std::string text;
    if (!exists(list) || !readText(list, text) || text.find("_trophyscout_hook") == std::string::npos) return true;
    std::string out;
    bool remove_file = false;
    if (!unmergeList(text, out, remove_file, why)) return false;
    if (remove_file) {
        std::remove(list.c_str());
    } else if (!writeFile(list, out.data(), out.size())) {
        why = "can't write " + list;
        return false;
    }
    return true;
}

bool install(const Result& r, const std::string& root, const std::string& title_id, const std::string& game_name,
             std::string& why, MergeStats* stats) {
    const std::string list = root + "/switch/TrophyNX/games/" + title_id + ".json";
    const std::string bak = list + ".bak";
    std::string merged;
    MergeStats st;
    if (!probesOnly(r)) {
        // What to add to: the game's list; for a whole list from before 0.15, the original it replaced.
        std::string existing;
        if (exists(list) && legacyList(list)) {
            if (exists(bak)) readText(bak, existing);
        } else if (exists(list)) {
            if (!readText(list, existing)) {
                why = "can't read " + list;
                return false;
            }
            // Safety copy of the list as it was (it may hold an earlier install of the hook: removed on merge).
            if (!writeFile(bak, existing.data(), existing.size())) {
                why = "can't keep a copy of the existing list as " + bak;
                return false;
            }
        }
        if (!mergeList(existing, r, title_id, game_name, merged, st, why)) return false;
    }
    if (!writeFiles(r, root, title_id, game_name, why, false, false)) return false;
    if (!probesOnly(r)) {
        if (!mkdirs(root + "/switch/TrophyNX/games") || !writeFile(list, merged.data(), merged.size())) {
            why = "can't write " + list;
            return false;
        }
    } else if (!takeOutOfList(root, title_id, why)) {
        // A recording hook takes the place of the one that unlocks and counts in the same memory: the old hook's rules
        // would read its counters and unlock for nothing.
        return false;
    }
    if (stats) *stats = st;
    removeLegacy(r, root, title_id);
    return true;
}

bool uninstall(const Result& r, const std::string& root, const std::string& title_id, std::string& why) {
    const std::string patch = patchPath(r, root, title_id);
    if (exists(patch) && std::remove(patch.c_str()) != 0) {
        why = "can't delete " + patch;
        return false;
    }
    rmdir((root + "/atmosphere/exefs_patches/TrophyScout_" + title_id).c_str());   // only if empty
    removeLegacy(r, root, title_id);
    return takeOutOfList(root, title_id, why);
}

} // namespace hook
