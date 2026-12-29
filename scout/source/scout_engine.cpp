#include "scout_engine.h"

#include "applog.h"
#include "engines.h"
#include "exefs.h"
#include "level5.h"
#include "nca.h"
#include "reflist.h"
#include "truetrophies.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <malloc.h>
#include <memory>

extern "C" char* fake_heap_start;
extern "C" char* fake_heap_end;

namespace scout {
namespace {

// Heap still free: the part malloc hasn't taken from the system yet, plus its free blocks.
u64 freeHeap() {
    const struct mallinfo mi = mallinfo();
    const u64 total = static_cast<u64>(fake_heap_end - fake_heap_start);
    const u64 taken = static_cast<u64>(mi.arena);
    return (total > taken ? total - taken : 0) + static_cast<u64>(mi.fordblks);
}

// No unlock found: a recording hook instead, for any engine with names (Unity methods, Unreal functions, C#
// port methods, native symbols). It unlocks nothing; it shows which functions run when the player earns
// something, for an events file (switch/TrophyScout/events/<TID>.txt: id | function).
// A numbered hook's names from the reference list, when its ids didn't name most of them: Steam's ACHIEVEMENT_00..
// in the enum's order, or a Sony trophy id (TROPHY_n) by the list's number n or by its position in a PSN list.
void nameByNumber(hook::Result& r, const Analysis& a) {
    if (r.by_name || a.reference.empty() || r.achievements.empty()) return;
    std::vector<long long> values;
    size_t named = 0;
    for (const auto& ach : r.achievements) {
        values.push_back(ach.value);
        named += !ach.display.empty();
    }
    if (named * 2 >= values.size()) return;
    const bool sony = reflist::psnNumbers(r.enum_name, a.reference_source);
    std::string how;
    std::vector<int> num(values.size(), -1);
    const bool psn_only = !sony && reflist::fromPsn(a.reference_source);   // its trophy numbers aren't this hook's
    if (!psn_only) num = reflist::forValues(a.reference, values, sony, how);
    if (std::all_of(num.begin(), num.end(), [](int x) { return x < 0; })) num = deduce::names(a.reference, values, r.clues, how);
    size_t got = 0;
    for (size_t k = 0; k < num.size(); ++k) {
        if (num[k] < 0 || !r.achievements[k].display.empty()) continue;
        const RefAchievement& x = a.reference[static_cast<size_t>(num[k])];
        r.achievements[k].display = x.name;
        r.achievements[k].desc = x.desc;
        r.achievements[k].hidden = x.hidden;
        ++got;
    }
    r.log.push_back(got ? "names from the reference list by " + how + ": " + std::to_string(got) + " of " +
                              std::to_string(values.size())
                        : psn_only ? std::string("PlayStation list: its trophy numbers aren't this hook's, so none is named (link them by hand)")
                        : std::string("reference list: its ids aren't numbered like the hook's ") +
                              (sony ? "Sony trophy ids (nor a PSN list of the same count)" : "values, and the code around the unlocks doesn't tell"));
}

// A PlayStation port's trophy names from TrueTrophies, for a hook that no list names: a Sony trophy hook (by
// number), or a hook by the game's own keys when the game also orders them (a GameMaker trophy_init table: the
// order is the PSN one). The list is written as lists/<tid>.txt and used at once (the next analysis reads it too).
bool psnListWanted(const hook::Result& r, const Analysis& a) {
    if (!r.ok || r.achievements.empty()) return false;
    size_t named = 0;
    for (const auto& ach : r.achievements) named += !ach.display.empty();
    if (named * 2 >= r.achievements.size()) return false;
    if (!r.by_name) return r.enum_name.find("Sony") != std::string::npos;
    const auto& order = a.gm_script.order;
    if (order.empty()) return false;
    size_t in_order = 0;   // most names in the game's order: a few others (a PC list's keys) don't stop it
    for (const auto& ach : r.achievements) {
        in_order += std::find(order.begin(), order.end(), ach.name) != order.end();
    }
    return in_order * 2 > r.achievements.size();
}

void psnListFor(hook::Result& r, Analysis& a, const std::string& title, const std::string& tid,
                const std::string& english = std::string()) {
    if (!psnListWanted(r, a)) return;
    truetrophies::Keys keys;
    if (r.by_name) {
        keys.order = a.gm_script.order;
        keys.numbers = a.gm_script.numbers;
        keys.from = a.gm_script.order_from;
    }
    std::string path, summary, why;
    // Numbered: the highest trophy number + 1 (a Level-5 hook checks 1..33, the page has the Platinum 0 too).
    size_t slots = r.achievements.size();
    if (!r.by_name) {
        for (const auto& ach : r.achievements) slots = std::max(slots, static_cast<size_t>(ach.value) + 1);
        if (r.enum_name.find("script command") != std::string::npos) slots = 0;   // range unknown: any list size
    }
    bool got_list = truetrophies::fetchList(title, tid, slots, r.by_name ? &keys : nullptr, path, summary, why);
    if (!got_list && !english.empty() && english != title) {   // the console's language: TrueTrophies names it in English
        std::string why2;
        got_list = truetrophies::fetchList(english, tid, slots, r.by_name ? &keys : nullptr, path, summary, why2);
        why += "; " + why2;
    }
    if (!got_list) {
        r.log.push_back("PlayStation list: " + why);
        applog::write("truetrophies: %s", why.c_str());
        return;
    }
    applog::write("truetrophies: %s -> %s", summary.c_str(), path.c_str());
    reflist::List list;
    if (!reflist::load(path, list, why)) {
        r.log.push_back("PlayStation list: " + summary + ", but it can't be read back: " + why);
        return;
    }
    reflist::apply(list, a, nullptr);
    r.log.push_back("PlayStation list: " + summary +
                    (r.by_name ? " (keys in " + (keys.from.empty() ? std::string("the game's") : keys.from) + "'s order)"
                               : std::string(" (the hook is a Sony trophy hook)")));
    if (!r.by_name) {
        nameByNumber(r, a);
        return;
    }
    size_t got = 0;
    for (auto& ach : r.achievements) {
        for (const auto& x : a.reference) {
            if (x.id != ach.name || !ach.display.empty()) continue;
            ach.display = x.name;
            ach.desc = x.desc;
            ach.hidden = x.hidden;
            ++got;
        }
    }
    r.log.push_back("names from the PlayStation list by key: " + std::to_string(got) + " of " +
                    std::to_string(r.achievements.size()));
}

// No unlock in the engine's own layer: the game may call a platform backend directly (Epic EOS, Xbox,
// GOG Galaxy, Google Play...), which the any-engine finder hooks. Before the recording, which only watches.
void nativeInstead(hook::Result& r, const std::string& main_nso, const std::vector<std::string>& ids) {
    if (r.ok || hook::stopped(r)) return;   // a limit was reached: the next search would reach it too
    hook::Result native = hook::makeNative(main_nso, ids);
    if (!native.ok) {
        r.log.push_back("no platform achievement API either: " + native.why);
        return;
    }
    std::vector<std::string> log = r.log;
    log.push_back("no unlock in the game's own layer (" + r.why + "): a platform achievement API instead");
    log.insert(log.end(), native.log.begin(), native.log.end());
    native.log = log;
    r = native;
}

void recordingInstead(hook::Result& r, const std::string& main_nso, const std::vector<u8>& metadata) {
    if (r.ok || hook::stopped(r)) return;   // a limit was reached: the next search would reach it too
    hook::Result rec = hook::makeRecord(main_nso, metadata);
    if (!rec.ok) {
        r.log.push_back("no recording hook either: " + rec.why);
        return;
    }
    std::vector<std::string> log = r.log;
    log.push_back("no unlock found (" + r.why + "): a recording hook instead, to find the events");
    log.insert(log.end(), rec.log.begin(), rec.log.end());
    rec.log = log;
    r = rec;
}

// Whether the hook step fits: main's image (to the end of .data), its largest compressed segment while it's
// decompressed, the metadata, and as much again for its parsed tables, plus 32 MB for the rest. Logged either
// way. A failed allocation aborts the homebrew (and with it hbloader), so this is checked first.
// How long the hook search may take on the console: the biggest known game takes seconds on a PC.
constexpr double kHookSeconds = 240;

// A file that exists only while the hook search runs. Still there at the next analysis: the app was closed or crashed
// during it, so that search is skipped once, with the reason, instead of ending the same way again.
std::string searchMarker(const std::string& work_dir) { return work_dir + "/hook_search_running.txt"; }

bool hookFits(const std::string& work_nso, FILE* mf, bool applet_mode) {
    NsoHeader h {};
    u64 image = 0, seg = 0, md = 0;
    if (FILE* nf = std::fopen(work_nso.c_str(), "rb")) {
        if (std::fread(&h, sizeof(h), 1, nf) == 1) {
            image = static_cast<u64>(h.data.memory_offset) + h.data.decompressed_size;
            seg = std::max<u64>(h.text_file_size, std::max<u64>(h.rodata_file_size, h.data_file_size));
        }
        std::fclose(nf);
    }
    if (mf && std::fseek(mf, 0, SEEK_END) == 0) {
        md = static_cast<u64>(std::ftell(mf));
        std::fseek(mf, 0, SEEK_SET);
    }
    const u64 need = image + seg + 2 * md + (32ull << 20);
    const u64 free_now = freeHeap();
    applog::write("hook: needs about %llu MB (main %llu, segment %llu, metadata %llu x2, 32 spare), %llu MB free (%s)",
                  static_cast<unsigned long long>(need >> 20), static_cast<unsigned long long>(image >> 20),
                  static_cast<unsigned long long>(seg >> 20), static_cast<unsigned long long>(md >> 20),
                  static_cast<unsigned long long>(free_now >> 20), applet_mode ? "applet" : "application");
    return image != 0 && need <= free_now;
}

} // namespace

bool analyzeGame(const GameTarget& target, const std::vector<std::string>& keywords, bool applet_mode,
                 const ProgressFn& progress, Outcome& out) {
    out = Outcome();   // the previous game's analysis and patch first: this one needs the memory
    const auto report = [&](int stage, const std::string& title, const std::string& detail, double p) {
        if (progress) progress(stage, kStages, title, detail, p);
    };
    const std::string safe_id = selector::sanitizeFileName(target.id);
    const std::string work_dir = std::string(selector::kWorkDir) + "/" + safe_id;
    const std::string work_nso = work_dir + "/main_copy.nso";
    const std::string work_bin = work_dir + "/main_decompressed.bin";
    const std::string draft_id = target.title_id ? selector::titleIdHex(target.title_id) : safe_id;
    out.paths.keyword_txt = std::string(selector::kOutputDir) + "/" + safe_id + "_results.txt";
    out.paths.keyword_json = std::string(selector::kOutputDir) + "/" + safe_id + "_results.json";
    out.paths.analysis_txt = std::string(selector::kOutputDir) + "/" + safe_id + "_analysis.txt";
    out.paths.draft_json = std::string(selector::kDraftsDir) + "/" + draft_id + ".json";
    out.paths.main_copy = work_nso;
    const char* copy_title = target.from_exefs ? "Reading main from the installed game"
                                                      : "Copying main binary to working folder";

    selector::ensureDirectoryRecursive(work_dir);
    applog::write("analyze: %s (%s) from %s", target.display_name.c_str(),
                  target.id.c_str(), target.resolved_main_path.c_str());

    // Stage 1: Copy/unpack main binary to working directory
    std::string copy_err;
    u64 last_ui_bytes = 0;
    report(1, copy_title, work_nso, 0.0);

    bool ok = selector::copyMainBinaryToWork(
        target, work_nso, copy_err,
        [&](u64 done, u64 total) {
            if (done == total || done - last_ui_bytes >= 512 * 1024) {
                last_ui_bytes = done;
                double p = (total > 0) ? static_cast<double>(done) / static_cast<double>(total) : 1.0;
                report(1, copy_title, std::to_string(done / 1024) + " / " + std::to_string(total / 1024) + " KB", p);
            }
        });

    if (!ok) {
        out.error_stage = "Step 1: Unpack / Copy main Binary";
        out.error = copy_err;
        applog::write("error: %s: %s", out.error_stage.c_str(), out.error.c_str());
        return false;
    }

    // Stage 2 & 3: NSO0 Header Validation & LZ4 Segment Decompression
    report(2, "Validating NSO0 header & bounds", work_nso, 0.25);

    out.nso = nso::parseAndDecompressNso(
        work_nso, work_bin,
        [&](size_t seg_idx, size_t seg_count, const std::string& seg_name, double seg_p) {
            double overall = (static_cast<double>(seg_idx) + seg_p) /
                             static_cast<double>(std::max<size_t>(1, seg_count));
            report(3, "Decompressing LZ4 segments -> main_decompressed.bin", "Segment " + seg_name + " (" + std::to_string(seg_idx + 1) + "/" + std::to_string(seg_count) + ")", overall);
        });

    if (!out.nso.success) {
        out.error_stage = "Step 2/3: NSO0 Parsing & LZ4 Decompression";
        out.error = out.nso.error;
        applog::write("error: %s: %s", out.error_stage.c_str(), out.error.c_str());
        return false;
    }

    // Stage 4: Chunked Keyword Scanning (128 KB + overlap)
    u64 last_scan_ui = 0;
    report(4, "Scanning decompressed binary (128 KB chunked + overlap)", "Searching ASCII & UTF-16LE keywords...", 0.0);

    out.scan = scanner::scanBinaryChunked(
        work_bin, out.nso, keywords,
        [&](u64 done, u64 total, size_t matches_found) {
            if (done == total || done - last_scan_ui >= 512 * 1024) {
                last_scan_ui = done;
                double p = (total > 0) ? static_cast<double>(done) / static_cast<double>(total) : 1.0;
                report(4, "Scanning decompressed binary (128 KB chunked + overlap)", std::to_string(done / 1024) + " / " + std::to_string(total / 1024) + " KB | Matches: " + std::to_string(matches_found), p);
            }
        });

    if (!out.scan.success) {
        out.error_stage = "Step 4: Chunked Keyword Scanning";
        out.error = out.scan.error;
        applog::write("error: %s: %s", out.error_stage.c_str(), out.error.c_str());
        return false;
    }

    // PC / PS4 list of the same game (tools/fetch_steam.py, the Y fetch, or pasted), read before the
    // analysis: every string read from main and the game's files is searched for its entries.
    const std::string list_path = std::string(selector::kListsDir) + "/" + draft_id + ".txt";
    reflist::List ref;
    std::string ref_why;
    bool have_ref = reflist::load(list_path, ref, ref_why);
    if (have_ref && ref.source.rfind("Steam", 0) == 0 &&
        std::any_of(ref.entries.begin(), ref.entries.end(), [](const reflist::Entry& e) { return e.desc.empty(); })) {
        // Steam keeps a hidden achievement's description to itself; the PlayStation list has it.
        report(5, "Getting the hidden achievements' descriptions", "PlayStation list from TrueTrophies", 0.0);
        size_t filled = 0;
        std::string why;
        const bool got = truetrophies::fillDescriptions(draft_id, {target.title_name.empty() ? target.display_name : target.title_name,
                                                                   target.english_name, ref.metaValue("title")}, filled, why);
        if (got) have_ref = reflist::load(list_path, ref, ref_why);
        if (got || !why.empty()) applog::write("descriptions: %u from TrueTrophies%s%s", static_cast<unsigned>(filled), why.empty() ? "" : ": ", why.c_str());
    }
    std::unique_ptr<reflist::Finder> ref_finder;
    if (have_ref) ref_finder.reset(new reflist::Finder(ref));
    std::function<void(const std::string&, const std::string&, u64)> observer;
    if (ref_finder) {
        reflist::Finder* fp = ref_finder.get();
        observer = [fp](const std::string& s, const std::string& where, u64 off) { fp->onString(s, where, off); };
    }

    // Stage 5: Analysis for TrophyNX (engine, achievement ids, save hints, keys, symbols)
    out.analysis = analyzer::analyze(
        work_bin, out.nso,
        [&](double p, const std::string& what) {
            report(5, "Analyzing for TrophyNX", what, p);
        }, observer);
    if (!out.analysis.success) {
        out.error_stage = "Step 5: Analysis";
        out.error = out.analysis.error;
        applog::write("error: %s: %s", out.error_stage.c_str(), out.error.c_str());
        return false;
    }

    // Stage 6: The game's own files (romfs), where most engines keep the game's names.
    if (target.title_id != 0) {
        report(6, "Opening the game's files", "mounting, or decrypting the base game with prod.keys", 0.0);
        GameFiles files;
        std::string files_why;
        nca::resetCompressedStats();
        const auto scan_start = std::chrono::steady_clock::now();
        if (exefs::openGameFiles(target.title_id, files, files_why)) {
            engines::scanGameFiles(files, out.analysis, [&](double p, const std::string& what) {
                report(6, "Searching the game's files (" + files.how + ")", what, p);
            }, work_dir);
            const double secs =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - scan_start).count();
            const nca::CompressedStats cs = nca::compressedStats();
            if (cs.blocks) {
                applog::write("romfs: searched in %.0f s; compressed blocks: %llu decompressed (%llu MB read in "
                              "%.1f s, %llu MB out in %.1f s), %llu reads from them",
                              secs, static_cast<unsigned long long>(cs.blocks),
                              static_cast<unsigned long long>(cs.read_bytes >> 20), cs.read_seconds,
                              static_cast<unsigned long long>(cs.out_bytes >> 20), cs.lz4_seconds,
                              static_cast<unsigned long long>(cs.calls));
            } else {
                applog::write("romfs: searched in %.0f s", secs);
            }
        } else {
            out.analysis.game_files_notes.push_back("Couldn't open the game's files: " + files_why);
        }
    } else {
        out.analysis.game_files_notes.push_back("Not an installed game: only main was read.");
    }
    analyzer::guessReader(out.analysis);

    // Unreal Engine: the achievement enums and their values, from the reflection data in main.
    if (!applet_mode && std::find(out.analysis.engines.begin(), out.analysis.engines.end(), "Unreal Engine") !=
                             out.analysis.engines.end()) {
        std::string uwhy;
        std::vector<engines::Il2cppEnum> ue;
        for (const auto& e : hook::unrealAchievementEnums(work_nso, uwhy)) {
            engines::Il2cppEnum x;
            x.name = e.name;
            for (const auto& m : e.members) x.members.push_back(EnumMember{m.name, m.value});
            ue.push_back(std::move(x));
        }
        const size_t kept = engines::addAchievementEnums(ue, "main (Unreal reflection data)", out.analysis);
        applog::write("unreal: %zu achievement enum(s)%s%s", kept, uwhy.empty() ? "" : ", ", uwhy.c_str());
        if (kept) {
            out.analysis.notes.push_back("Unreal Engine: " + std::to_string(kept) +
                                          " achievement enum(s) with their values, from main's reflection data.");
        }
    }

    // PC / PS4 list of the same game (tools/fetch_steam.py, or pasted): names the drafts.
    out.analysis.string_observer = nullptr;
    {
        if (have_ref) {
            const size_t n = reflist::apply(ref, out.analysis, ref_finder.get());
            size_t by_text = 0;
            for (const auto& r : out.analysis.reference) by_text += r.how == "text";
            applog::write("reference list %s: %zu of %zu matched (%zu by the key beside their names); "
                          "reverse search: %zu of %zu seen in %zu strings",
                          ref.source.c_str(), n, ref.entries.size(), by_text, ref_finder->entriesSeen(),
                          ref.entries.size(), ref_finder->strings());
            out.analysis.notes.push_back("Reference list " + ref.source + ": " + std::to_string(n) + " of " +
                                          std::to_string(ref.entries.size()) + " matched (Achievements tab), " +
                                          std::to_string(ref_finder->entriesSeen()) +
                                          " seen somewhere in the game's strings (List tab).");
        } else if (ref_why.rfind("no list at", 0) != 0) {
            applog::write("reference list %s: %s", list_path.c_str(), ref_why.c_str());
        } else {
            out.analysis.notes.push_back("No PC / PS4 list: put one in " + list_path +
                                          " (tools/fetch_steam.py) to name the achievements.");
        }
    }

    // Unlock hook (exefs patch + TrophyNX memory list): Unity il2cpp from main + global-metadata.dat,
    // Unreal Engine from the reflection data in main.
    out.hook = hook::Result();
    out.hook_tried = false;
    out.hook_why.clear();
    out.package.clear();
    out.tid = draft_id;
    {
        // Unity: the metadata taken from the running game's memory (the - check) matches the update's
        // main; the RomFS copy can be the base game's.
        // Only for this exact build: the marker the - check wrote must name main's build id in full.
        FILE* mf = nullptr;
        std::string md_cache_note;   // a memory copy from another build, left out
        if (target.title_id) {
            std::string main_build, marker;
            NsoHeader nh {};
            if (FILE* nf = std::fopen(work_nso.c_str(), "rb")) {
                if (std::fread(&nh, sizeof(nh), 1, nf) == 1) {
                    char b[3];
                    for (u8 x : nh.module_id) {
                        std::snprintf(b, sizeof(b), "%02X", x);
                        main_build += b;
                    }
                }
                std::fclose(nf);
            }
            if (FILE* bf = std::fopen((work_dir + "/global-metadata.mem.build").c_str(), "rb")) {
                char b[160] = {};
                marker.assign(b, std::fread(b, 1, sizeof(b) - 1, bf));
                std::fclose(bf);
            }
            const std::string mem = work_dir + "/global-metadata.mem.dat";
            const bool same = !main_build.empty() && marker == main_build;   // " none" or another build: no
            if (same) mf = std::fopen(mem.c_str(), "rb");
            if (mf) {
                applog::write("hook: using global-metadata.dat taken from the game's memory (build %s)",
                              main_build.substr(0, 16).c_str());
            } else if (FILE* old = std::fopen(mem.c_str(), "rb")) {
                std::fclose(old);
                applog::write("hook: global-metadata.mem.dat is from another build (marker %s, main %s): not used",
                              marker.empty() ? "none" : marker.substr(0, 16).c_str(), main_build.substr(0, 16).c_str());
                md_cache_note = "memory copy is from " +
                                (marker.empty() ? std::string("an unknown build (no marker)")
                                                : "build " + marker.substr(0, 16)) +
                                ", main is " + main_build.substr(0, 16) +
                                ": not used (check the running game again)";
            }
        }
        if (!mf && target.title_id) mf = std::fopen((work_dir + "/global-metadata.dat").c_str(), "rb");
        const bool unreal = std::find(out.analysis.engines.begin(), out.analysis.engines.end(),
                                      "Unreal Engine") != out.analysis.engines.end();
        // GameMaker: hooks on the game's own events, from an events file (id | gml function).
        std::string events_text;
        if (FILE* ef = std::fopen((std::string(selector::kEventsDir) + "/" + draft_id + ".txt").c_str(), "rb")) {
            char eb[4096];
            for (size_t n; (n = std::fread(eb, 1, sizeof(eb), ef)) > 0;) events_text.append(eb, n);
            std::fclose(ef);
        }
        std::vector<hook::EventSpec> events;
        std::string events_why;
        const bool gamemaker = std::find(out.analysis.engines.begin(), out.analysis.engines.end(),
                                         "GameMaker") != out.analysis.engines.end();
        // GameMaker without an events file, or one that starts with "record": the recording hook.
        bool record = gamemaker && events_text.empty();
        {
            size_t b = 0;
            while (b < events_text.size()) {
                size_t e = events_text.find('\n', b);
                if (e == std::string::npos) e = events_text.size();
                std::string line = events_text.substr(b, e - b);
                b = e + 1;
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                record = record || line == "record";
                break;
            }
        }
        if (!record && !events_text.empty() && !hook::parseEvents(events_text, events, events_why)) {
            applog::write("hook: events file: %s", events_why.c_str());
        }
        const std::string marker = searchMarker(work_dir);
        std::string last_time;
        if (FILE* f = std::fopen(marker.c_str(), "rb")) {
            char b[160];
            last_time.assign(b, std::fread(b, 1, sizeof(b), f));
            std::fclose(f);
            std::remove(marker.c_str());   // the next analysis searches again
            if (last_time.empty()) last_time = "unknown";
        }
        const u64 free_mb = freeHeap() >> 20;
        if (target.title_id && last_time.empty()) {
            if (FILE* f = std::fopen(marker.c_str(), "wb")) {
                std::fprintf(f, "%llu MB free, %s", static_cast<unsigned long long>(free_mb), applet_mode ? "opened from the album" : "opened from a game");
                std::fclose(f);
            }
        }
        hook::setLimits(hook::Limits{[] { return freeHeap(); }, kHookSeconds});
        if (!target.title_id) {
            if (mf) std::fclose(mf);
            out.hook_why = "not an installed game";
        } else if (!last_time.empty()) {
            if (mf) std::fclose(mf);
            out.hook_why = "skipped this time: the last search on this game never finished";
            applog::write("hook: %s (%s)", out.hook_why.c_str(), last_time.c_str());
            hook::addCheck(out.hook, "why it didn't work", false,
                           "last time, TrophyNX closed or crashed while searching this game (" + last_time + "), so the search was skipped to avoid it happening again");
            hook::addCheck(out.hook, "what you can do", false,
                           "analyze it once more to try again, with TrophyNX started from a game (hold R while opening it) for more memory. If it stops again, "
                           "ask for this game on GitHub");
        } else if (record || !events.empty() || (!mf && !unreal)) {   // only main: fine in applet mode too
            const bool native = !record && events.empty();   // not Unity, Unreal or GameMaker
            // Unity events name methods (Class.Method), and Unity recording picks methods: the
            // metadata, read at its exact size.
            std::vector<u8> event_metadata;
            if (mf && (!events.empty() || (record && !gamemaker)) && std::fseek(mf, 0, SEEK_END) == 0) {
                const long size = std::ftell(mf);
                if (size > 0 && static_cast<unsigned long long>(size) < freeHeap() / 2) {
                    event_metadata.resize(static_cast<size_t>(size));
                    std::fseek(mf, 0, SEEK_SET);
                    if (std::fread(event_metadata.data(), 1, event_metadata.size(), mf) != event_metadata.size()) {
                        event_metadata.clear();
                    }
                }
            }
            if (mf) std::fclose(mf);
            report(6, native ? "Looking for an unlock hook" : record ? "Making a recording hook" : "Hooking the events file's events", "GameMaker scripts and events, free space in main", 0.5);
            if (native) {
                // Any engine: exported symbols that unlock, or the PC list's ids passed as strings.
                std::vector<std::string> ids;
                for (const auto& x : out.analysis.reference) {
                    if (!x.id.empty()) ids.push_back(x.id);
                }
                for (const auto& x : out.analysis.achievement_ids) ids.push_back(x.text);
                // A 32-bit Level-5 main with built-in trophy rules: the PlayStation conditions put back.
                out.hook = level5::builtinRules(draft_id).empty() ? hook::makeNative(work_nso, ids)
                                                                   : hook::makeLevel5(work_nso, draft_id);
                if (!events_why.empty()) out.hook.log.push_back("events file: " + events_why);
                const std::string never = scriptscan::neverUnlocks(out.analysis.scripts);
                if (out.hook.ok && !never.empty()) hook::refuse(out.hook, never);
                else recordingInstead(out.hook, work_nso, std::vector<u8>());
            } else if (record) {
                // The game's own achievement script by name (PC list ids, then ids found in the game),
                // else the recording hook. A file that says "record" always records.
                std::vector<std::string> ids;
                for (const auto& x : out.analysis.reference) {
                    if (!x.id.empty()) ids.push_back(x.id);
                }
                for (const auto& x : out.analysis.achievement_ids) ids.push_back(x.text);
                out.hook = events_text.empty() ? hook::makeGameMaker(work_nso, ids, &out.analysis.gm_script)
                                                    : hook::makeRecord(work_nso, event_metadata);
            } else {
                out.hook = hook::makeEvents(work_nso, events, event_metadata);
            }
            out.hook_tried = true;
            // Names from the PC list: the line's id, without probe_ and a _2.. suffix.
            for (auto& ach : out.hook.achievements) {
                std::string id = ach.name;
                if (id.rfind("probe_", 0) == 0) id = id.substr(6);
                for (int pass = 0; pass < 2; ++pass) {
                    for (const auto& x : out.analysis.reference) {
                        if (x.id == id && ach.display.empty()) {
                            ach.display = x.name;
                            ach.desc = x.desc;
                            ach.hidden = x.hidden;
                        }
                    }
                    const size_t us = id.rfind('_');
                    if (us == std::string::npos || us + 1 >= id.size() ||
                        id.find_first_not_of("0123456789", us + 1) != std::string::npos) break;
                    id = id.substr(0, us);
                }
            }
            nameByNumber(out.hook, out.analysis);
            if (psnListWanted(out.hook, out.analysis)) {
                report(6, "Getting the trophy names", "PlayStation list from TrueTrophies", 0.9);
                psnListFor(out.hook, out.analysis,
                           target.title_name.empty() ? target.display_name : target.title_name,
                           draft_id, target.english_name);
            }
            if (!out.analysis.reference.empty() && !out.hook.achievements.empty()) {
                size_t named = 0;
                for (const auto& a : out.hook.achievements) named += !a.display.empty();
                hook::addCheck(out.hook, "PC list", named > 0,
                               "matched " + std::to_string(named) + "/" + std::to_string(out.analysis.reference.size()) +
                                   " PC / PS4 ids (" + std::to_string(out.hook.achievements.size()) + " hooked)");
            }
            if (!md_cache_note.empty() && !out.hook.ok) hook::addCheck(out.hook, "metadata cache", false, md_cache_note);
            hook::summarize(out.hook);
            std::vector<u8>().swap(event_metadata);
            hook::verify(work_nso, out.hook);
            hook::explain(out.hook);
            applog::writeLines("hook: ", out.hook.log);
            if (out.hook.ok) {
                out.game = target.title_name.empty() ? target.display_name : target.title_name;
                out.package = std::string(selector::kHooksDir) + "/" + draft_id;
                std::string werr;
                if (!hook::writeFiles(out.hook, out.package, draft_id, out.game, werr)) {
                    applog::write("hook: %s", werr.c_str());
                    out.package = "(not written: " + werr + ")";
                }
                applog::write("hook: ready, %zu event(s), package %s", out.hook.hooks.size(), out.package.c_str());
            } else {
                applog::write("hook: none: %s", out.hook.why.c_str());
            }
        } else if (!hookFits(work_nso, mf, applet_mode)) {
            if (mf) std::fclose(mf);
            out.hook_why = applet_mode
                           ? "not enough memory for this game's main in the album: start the homebrew from a game (hold R)"
                           : "not enough memory for this game's main";
            hook::Result none;
            none.why = std::string(hook::kNoMemory) + " to search this game's code";
            hook::explain(none);
            out.hook.checks = none.checks;
        } else {
            report(6, "Looking for an unlock hook", "achievement enum, unlocking methods, free space in main", 0.5);
            // One allocation of the file's size (growing by doubling would need up to twice as much).
            std::vector<u8> metadata;
            if (mf) {
                std::fseek(mf, 0, SEEK_END);
                const long msize = std::ftell(mf);
                std::fseek(mf, 0, SEEK_SET);
                if (msize > 0) {
                    metadata.resize(static_cast<size_t>(msize));
                    metadata.resize(std::fread(metadata.data(), 1, metadata.size(), mf));
                }
                std::fclose(mf);   // none: Unreal
            }
            // Names for games that unlock by name: the PC list's ids first, then ids found in the game.
            std::vector<std::string> ids;
            for (const auto& r : out.analysis.reference) {
                if (!r.id.empty()) ids.push_back(r.id);
            }
            const size_t list_ids = ids.size();   // numbered hooks size from these alone
            for (const auto& s : out.analysis.achievement_ids) ids.push_back(s.text);
            // Unreal with readable scripts (It Takes Two): the names they unlock are the game's own, the others aren't.
            const bool script_names = unreal && !out.analysis.scripts.ids.empty();
            out.hook = script_names ? hook::make(work_nso, metadata, out.analysis.scripts.ids, 0)
                                    : hook::make(work_nso, metadata, ids, list_ids);
            out.hook_tried = true;
            nativeInstead(out.hook, work_nso, ids);
            recordingInstead(out.hook, work_nso, metadata);
            for (auto& ach : out.hook.achievements) {
                const RefAchievement* r = nullptr;
                for (const auto& x : out.analysis.reference) {
                    if (out.hook.by_name && x.id == ach.name) r = &x;
                }
                if (!r) r = analyzer::referenceFor(out.analysis, ach.name);
                if (r) {
                    ach.display = r->name;
                    ach.desc = r->desc;
                    ach.hidden = r->hidden;
                }
            }
            nameByNumber(out.hook, out.analysis);
            if (!out.analysis.reference.empty() && !out.hook.achievements.empty()) {
                size_t named = 0;
                for (const auto& a : out.hook.achievements) named += !a.display.empty();
                hook::addCheck(out.hook, "PC list", named > 0,
                               "matched " + std::to_string(named) + "/" + std::to_string(out.analysis.reference.size()) +
                                   " PC / PS4 ids (" + std::to_string(out.hook.achievements.size()) + " hooked)");
            }
            if (!md_cache_note.empty() && !out.hook.ok) hook::addCheck(out.hook, "metadata cache", false, md_cache_note);
            hook::summarize(out.hook);
            std::vector<u8>().swap(metadata);   // room for main again: the patch is checked against it
            hook::verify(work_nso, out.hook);
            hook::explain(out.hook);
            applog::writeLines("hook: ", out.hook.log);
            if (out.hook.ok) {
                out.game = target.title_name.empty() ? target.display_name : target.title_name;
                out.package = std::string(selector::kHooksDir) + "/" + draft_id;
                std::string werr;
                if (!hook::writeFiles(out.hook, out.package, draft_id, out.game, werr)) {
                    applog::write("hook: %s", werr.c_str());
                    out.package = "(not written: " + werr + ")";
                }
                applog::write("hook: ready, %zu method(s), %zu achievements, package %s",
                              out.hook.hooks.size(), out.hook.achievements.size(), out.package.c_str());
            } else {
                applog::write("hook: none: %s", out.hook.why.c_str());
            }
        }
        std::remove(marker.c_str());
    }

    // Stage 7: Reports + TrophyNX draft list
    report(7, "Writing reports and the TrophyNX draft", out.paths.draft_json, 0.5);
    std::string report_err;
    const std::string game_name = target.title_name.empty() ? target.display_name
                                                                   : target.title_name;
    if (!scanner::writeReports(target, out.nso, out.scan,
                               out.paths.keyword_txt, out.paths.keyword_json, report_err) ||
        !analyzer::writeReport(out.paths.analysis_txt, game_name, target.id,
                               out.nso, out.analysis, report_err) ||
        !analyzer::writeTrophyDraft(out.paths.draft_json, draft_id, game_name,
                                    out.analysis, report_err)) {
        out.error_stage = "Step 7: Write reports";
        out.error = report_err;
        applog::write("error: %s: %s", out.error_stage.c_str(), out.error.c_str());
        return false;
    }

    // The hook's verdict and checks, at the end of the analysis report.
    if (out.hook_tried || !out.hook_why.empty()) {
        if (FILE* rf = std::fopen(out.paths.analysis_txt.c_str(), "ab")) {
            std::fprintf(rf, "\n== Unlock hook ==\n%s\n",
                         out.hook.ok ? ("made: " + out.hook.enum_name).c_str()
                                      : ("none: " + (out.hook.why.empty() ? out.hook_why : out.hook.why)).c_str());
            for (const auto& c : out.hook.checks) {
                std::fprintf(rf, "  %-6s %s: %s\n", c.ok ? "ok" : "FAIL", c.name.c_str(), c.detail.c_str());
            }
            std::fclose(rf);
        }
    }

    // The decompressed copy can be 100+ MB: drop it. main_copy.nso stays, for Ghidra / PC tools.
    std::remove(work_bin.c_str());

    applog::write("done: %zu ids, %zu save hints, %zu keys, %zu symbols; draft %s",
                  out.analysis.achievement_ids.size(), out.analysis.save_hints.size(),
                  out.analysis.key_candidates.size(), out.analysis.symbols.size(),
                  out.paths.draft_json.c_str());
    return true;
}

} // namespace scout
