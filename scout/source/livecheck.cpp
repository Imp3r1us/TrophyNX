#include "livecheck.h"

#include "analyzer.h"
#include "game_selector.h"
#include "hook.h"
#include "il2cpp.h"
#include "tnxport.h"
#include "dmnt.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace livecheck {

namespace {

using dmnt::CheatProcessMetadata;
using dmnt::MemInfo;
using dmnt::queryMemory;
using dmnt::readMemory;

std::string fmt(const char* f, unsigned long long a, unsigned long long b = 0) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), f, a, b);
    return buf;
}

u32 le32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<u32>(p[3]) << 24); }

// A Unity game's global-metadata.dat, as il2cpp loaded it: the copy in the RomFS can be the base game's (the
// update's RomFS can't always be read), which doesn't match the update's main. il2cpp::metadataExtent checks
// the header (8-byte entries, 12-byte from v38) and gives the file's size.
bool dumpMetadata(u32 version, const std::string& out_path, std::string& note, bool& none) {
    none = false;
    constexpr size_t kChunk = 0x100000;
    std::vector<u8> buf(kChunk + il2cpp::kMetadataHeaderMax);
    u64 best_at = 0, best_size = 0;
    size_t regions = 0;
    for (u64 addr = 0;;) {
        MemInfo mi = {};
        if (R_FAILED(queryMemory(addr, mi)) || mi.size == 0) break;
        const u64 next = mi.addr + mi.size;
        // Readable data (not code), big enough to hold metadata.
        if ((mi.perm & 1) && !(mi.perm & 4) && mi.type != 0 && mi.size >= 0x100000) {
            ++regions;
            for (u64 at = mi.addr; at < next; at += kChunk) {
                const size_t n = static_cast<size_t>(std::min<u64>(kChunk + il2cpp::kMetadataHeaderMax, next - at));
                if (R_FAILED(readMemory(at, buf.data(), n))) break;
                for (size_t o = 0; o + il2cpp::kMetadataHeaderMax <= n && o < kChunk; o += 8) {
                    if (le32(&buf[o]) != 0xFAB11BAFu) continue;
                    const u64 end = il2cpp::metadataExtent(&buf[o], n - o, version);
                    if (end >= 0x10000 && end > best_size) {
                        best_at = at + o;
                        best_size = end;
                    }
                }
            }
        }
        if (next <= addr) break;
        addr = next;
    }
    if (!best_size) {
        none = true;
        note = fmt("No il2cpp global-metadata.dat found in the game's memory (%llu regions read).", regions, 0);
        return false;
    }
    FILE* fp = std::fopen(out_path.c_str(), "wb");
    if (!fp) {
        note = "Can't write " + out_path;
        return false;
    }
    bool ok = true;
    for (u64 done = 0; done < best_size && ok; done += kChunk) {
        const size_t n = static_cast<size_t>(std::min<u64>(kChunk, best_size - done));
        ok = R_SUCCEEDED(readMemory(best_at + done, buf.data(), n)) && std::fwrite(buf.data(), 1, n, fp) == n;
    }
    std::fclose(fp);
    if (!ok) {
        std::remove(out_path.c_str());
        note = "Couldn't copy global-metadata.dat from the game's memory.";
        return false;
    }
    note = fmt("Took global-metadata.dat from the game's memory (%llu bytes at 0x%llX).", best_size, best_at);
    return true;
}


std::string readText(const std::string& path) {
    std::string s;
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return s;
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof(buf), fp)) > 0;) s.append(buf, n);
    std::fclose(fp);
    return s;
}

bool fileExists(const std::string& path) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (fp) std::fclose(fp);
    return fp != nullptr;
}

// Recording hooks: u8 run counters. Each check keeps the last two snapshots (on the SD card, for this game
// process); the events that ran since the last check but not in the interval before are the candidates.
void recordCheck(const std::string& root, u64 base, u64 pid, const std::string& tid, const hook::Info& info, Report& out) {
    std::vector<std::string>& L = out.lines;
    out.state = State::Recording;
    const size_t n = info.hooks.size();
    size_t active = 0;
    for (size_t i = 0; i < n; ++i) {
        u32 word = 0;
        active += R_SUCCEEDED(readMemory(base + info.hooks[i].first, &word, sizeof(word))) && word == info.hooks[i].second;
    }
    L.push_back(fmt("Recording: %llu of %llu functions patched in the running game", active, n));
    if (active == 0) {
        out.state = State::NotApplied;
        return;
    }
    std::vector<u8> cur(n, 0);
    for (size_t at = 0; at < n; at += 0x800) {
        readMemory(base + info.bits + at, cur.data() + at, std::min<size_t>(0x800, n - at));
    }
    // Snapshot file: "TSR1", pid, n, has_a, a[n], b[n].
    const std::string path = root + "/switch/TrophyScout/hooks/" + tid + "/record.snap";
    std::vector<u8> a, b;
    bool has_a = false;
    if (FILE* fp = std::fopen(path.c_str(), "rb")) {
        char magic[4] = {};
        u64 old_pid = 0;
        u32 old_n = 0;
        u8 ha = 0;
        if (std::fread(magic, 1, 4, fp) == 4 && std::memcmp(magic, "TSR1", 4) == 0 && std::fread(&old_pid, 8, 1, fp) == 1 &&
            std::fread(&old_n, 4, 1, fp) == 1 && std::fread(&ha, 1, 1, fp) == 1 && old_pid == pid && old_n == n) {
            a.resize(n);
            b.resize(n);
            if (std::fread(a.data(), 1, n, fp) == n && std::fread(b.data(), 1, n, fp) == n) {
                has_a = ha != 0;
            } else {
                b.clear();
            }
        }
        std::fclose(fp);
    }
    out.step = b.empty() ? 1 : has_a ? 3 : 2;
    if (!b.empty()) {
        std::vector<std::pair<int, size_t>> fresh;   // runs (mod 256), hook index
        size_t ran = 0, noisy = 0;
        for (size_t i = 0; i < n; ++i) {
            const int d2 = static_cast<u8>(cur[i] - b[i]);
            if (!d2) continue;
            ++ran;
            if (has_a && static_cast<u8>(b[i] - a[i])) {
                ++noisy;   // ran in the interval before too: runs all the time
                continue;
            }
            fresh.emplace_back(d2, i);
        }
        std::sort(fresh.begin(), fresh.end());
        if (has_a) {
            L.push_back(fmt("Since the last check %llu functions ran; %llu also ran in the interval before (left out).",
                            ran, noisy));
        } else {
            L.push_back(fmt("Since the last check %llu functions ran, the ones that run all the time included.", ran));
        }
        for (size_t k = 0; k < fresh.size() && k < 400; ++k) {   // fewest runs first
            const size_t at = fresh[k].second;
            out.ran.push_back({info.methods[at], fresh[k].first, info.hooks[at].first});
        }
        if (fresh.size() > 400) L.push_back(fmt("%llu more aren't listed.", fresh.size() - 400));
    }
    // Keep the last two snapshots.
    if (FILE* fp = std::fopen(path.c_str(), "wb")) {
        const u32 n32 = static_cast<u32>(n);
        const u8 ha = b.empty() ? 0 : 1;
        std::fwrite("TSR1", 1, 4, fp);
        std::fwrite(&pid, 8, 1, fp);
        std::fwrite(&n32, 4, 1, fp);
        std::fwrite(&ha, 1, 1, fp);
        const std::vector<u8>& older = b.empty() ? cur : b;
        std::fwrite(older.data(), 1, n, fp);
        std::fwrite(cur.data(), 1, n, fp);
        std::fclose(fp);
    } else {
        L.push_back("(couldn't save the snapshot in " + path + ")");
    }
}

// Marks what is new. hooks/<tid>/seen.txt: the game's process, then "- id" (known before the last change) and "+ id" (new
// then). A check that finds nothing more changes nothing, so opening the page twice doesn't lose the marks.
void markFresh(const std::string& path, u64 pid, std::vector<Seen>& seen) {
    const std::string head = std::to_string(pid);
    std::vector<std::string> before, all;
    bool known = false;
    const std::string text = readText(path);
    for (size_t at = 0, line = 0; at < text.size(); ++line) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        const std::string s = text.substr(at, nl - at);
        at = nl + 1;
        if (line == 0) {
            if (s != head) break;   // the game was started again
            known = true;
        } else if (s.size() > 2) {
            all.push_back(s.substr(2));
            if (s[0] == '-') before.push_back(s.substr(2));
        }
    }
    auto in = [](const std::vector<std::string>& v, const std::string& id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    bool more = false;
    for (const Seen& x : seen) more = more || !in(all, x.id);
    if (more) before = all;
    for (Seen& x : seen) x.fresh = known && !in(before, x.id);
    if (!known || more) {
        if (FILE* fp = std::fopen(path.c_str(), "wb")) {
            std::fprintf(fp, "%s\n", head.c_str());
            for (const Seen& x : seen) std::fprintf(fp, "%c %s\n", x.fresh ? '+' : '-', x.id.c_str());
            std::fclose(fp);
        }
    }
    std::stable_sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) {
        return a.fresh != b.fresh ? a.fresh : a.name.empty() && !b.name.empty();
    });
}

} // namespace

Report run(const std::string& root) {
    Report t;
    auto& L = t.lines;
    CheatProcessMetadata meta = {};
    switch (dmnt::open(meta)) {
        case dmnt::Open::Ok: break;
        case dmnt::Open::NoService: t.state = State::NoService; return t;
        case dmnt::Open::NoGame: t.state = State::NoGame; return t;
        case dmnt::Open::NoMetadata: t.state = State::NoDetails; return t;
    }
    const std::string tid = selector::titleIdHex(meta.title_id);
    std::string build;
    for (int i = 0; i < 32; ++i) {
        char b[3];
        std::snprintf(b, sizeof(b), "%02X", meta.main_nso_build_id[i]);
        build += b;
    }
    t.tid = meta.title_id;
    t.build = build.substr(0, 16);
    L.push_back("Build " + t.build + fmt(", main at 0x%llX, process %llu", meta.main_nso.base, meta.process_id));

    // Unity: the metadata that matches the running main, from memory (once per build).
    const std::string work = root + "/switch/TrophyScout/work/" + tid;
    std::string romfs_md(8, '\0');
    if (FILE* fp = std::fopen((work + "/global-metadata.dat").c_str(), "rb")) {
        romfs_md.resize(std::fread(&romfs_md[0], 1, 8, fp));
        std::fclose(fp);
    } else {
        romfs_md.clear();
    }
    // The marker (build, " none" when the game has no metadata); 0.14.1 wrote a wrong .txt one: not read.
    const std::string mem_md = work + "/global-metadata.mem.dat", mem_txt = work + "/global-metadata.mem.build";
    // Known Unity (the RomFS copy): its version. Otherwise any version, looked for once per build (a game that
    // isn't Unity has none: the marker says so and the next checks skip the search).
    const bool unity = romfs_md.size() == 8 && le32(reinterpret_cast<const u8*>(romfs_md.data())) == 0xFAB11BAFu;
    // Searched again unless the marker names this exact build (in full: a game update changes it).
    std::string marker = readText(mem_txt);
    if (marker.size() >= 5 && marker.compare(marker.size() - 5, 5, " none") == 0) marker.resize(marker.size() - 5);
    if (marker != build) {
        std::string note;
        selector::ensureDirectoryRecursive(work);
        bool none = false;
        const bool got = dumpMetadata(unity ? le32(reinterpret_cast<const u8*>(romfs_md.data()) + 4) : 0, mem_md, note, none);
        if (got || none) {   // not after a read or write error: the next check tries again
            if (FILE* fp = std::fopen(mem_txt.c_str(), "wb")) {
                std::fputs((build + (got ? "" : " none")).c_str(), fp);
                std::fclose(fp);
            }
        }
        L.push_back(note);
        t.new_metadata = got;
    }

    const std::string info_path = root + "/switch/TrophyScout/hooks/" + tid + "/hook.txt";
    hook::Info info;
    std::string why;
    if (!hook::parseInfo(readText(info_path), info, why)) {
        t.state = State::NoHook;
        dmnt::close();
        return t;
    }
    if (build.compare(0, info.build.size(), info.build) != 0) {
        t.state = State::OtherBuild;
        L.push_back("The hook was made for build " + info.build.substr(0, 16) + ".");
        dmnt::close();
        return t;
    }
    const std::string patches = root + "/atmosphere/exefs_patches/";
    // Versions before 0.6.0 (GameUnlockNX) installed it under their own name.
    const bool installed = fileExists(patches + "TrophyScout_" + tid + "/" + info.build + ".ips") ||
                           fileExists(patches + "GameUnlockNX_" + tid + "/" + info.build + ".ips");
    if (!installed) L.push_back("The patch isn't on the SD card.");
    if (info.record) {
        recordCheck(root, meta.main_nso.base, meta.process_id, tid, info, t);
        if (t.state == State::NotApplied && !installed) t.state = State::NotInstalled;
        dmnt::close();
        return t;
    }
    size_t active = 0;
    for (size_t i = 0; i < info.hooks.size(); ++i) {
        u32 word = 0;
        const bool ok = R_SUCCEEDED(readMemory(meta.main_nso.base + info.hooks[i].first, &word, sizeof(word)));
        const bool patched = ok && word == info.hooks[i].second;
        active += patched;
        L.push_back(std::string(patched ? "  patched     " : ok ? "  NOT patched " : "  unreadable  ") +
                    info.methods[i]);
    }
    u32 calls = 0, last_hash = 0;
    readMemory(meta.main_nso.base + info.counter, &calls, sizeof(calls));
    const bool has_hash = info.by_name && info.bits >= info.counter + 8;   // left out when memory was tight
    if (has_hash) readMemory(meta.main_nso.base + info.counter + 4, &last_hash, sizeof(last_hash));
    L.push_back(fmt("Hooked methods ran %llu time(s) since the game started.", calls));
    s64 top = 0;
    for (const auto& a : info.achievements) top = std::max(top, a.value);
    std::vector<u8> bits(static_cast<size_t>(top / 8 + 1), 0);
    readMemory(meta.main_nso.base + info.bits, bits.data(), bits.size());
    if (has_hash && calls) {
        std::string last = fmt("0x%08llX (not in the list)", last_hash);
        for (const auto& a : info.achievements) {
            if (hook::stringHash(a.name) == last_hash || hook::bytesHash(a.name) == last_hash) last = a.name;
        }
        L.push_back("Last name passed: " + last);
    }
    size_t on = 0, probes = 0, probes_ran = 0;
    std::vector<std::string> got, ran;
    for (size_t i = 0; i < info.achievements.size(); ++i) {
        const auto& a = info.achievements[i];
        const bool probe = a.name.rfind("probe_", 0) == 0;   // events files: a guess, not an achievement
        probes += probe;
        if (a.value < 0 || (bits[static_cast<size_t>(a.value / 8)] >> (a.value % 8) & 1) == 0) continue;
        if (probe) {
            ++probes_ran;
            const std::string fn = i < info.methods.size() ? info.methods[i] : a.name;
            ran.push_back("  ran: " + fn + "  (" + a.name.substr(6) + (a.display.empty() ? "" : ": " + a.display) + ")");
            continue;
        }
        ++on;
        t.seen.push_back({analyzer::slugify(a.name), a.display, false});
        got.push_back("  [x] " + (a.display.empty() ? a.name : a.display + "  (" + a.name + ")"));
    }
    if (probes < info.achievements.size()) {
        L.push_back(fmt("Recorded since the game started: %llu of %llu achievements", on, info.achievements.size() - probes));
        for (const auto& g : got) L.push_back(g);
    }
    if (probes) {
        L.push_back(fmt("Probes (events, not unlocks) that ran: %llu of %llu", probes_ran, probes));
        for (const auto& g : ran) L.push_back(g);
    }
    if (active) markFresh(root + "/switch/TrophyScout/hooks/" + tid + "/seen.txt", meta.process_id, t.seen);
    t.calls = calls;
    t.recorded = static_cast<int>(on);
    t.total = static_cast<int>(info.achievements.size() - probes);
    t.state = active == 0 ? (installed ? State::NotApplied : State::NotInstalled) : calls == 0 ? State::Waiting
              : on || probes_ran ? State::Works : State::NoMatch;
    Result port_rc = 0;
    const tnxport::State port = tnxport::probe(&port_rc);
    L.push_back(tnxport::line(port, port_rc, info.report != 0));   // -1: an older hook.txt, may have it
    if (info.report_status) {   // what the game got from the kernel when the hook reported (0.16.5+)
        u32 st[4] = {};
        readMemory(meta.main_nso.base + info.report_status, st, info.report_latch ? 16 : 12);
        if (st[0] == 0) {
            L.push_back("Direct report: not tried yet (it runs when a new achievement is recorded).");
        } else {
            char b[128];
            std::snprintf(b, sizeof(b), "Direct report: tried %u time(s); last connection 0x%X, last send 0x%X (0 = ok).",
                          st[0], st[1], st[2]);
            L.push_back(b);
            if (st[1] == 0xE401) L.push_back("  0xE401: TrophyNX's port wasn't there (live module not running).");
            else if (st[1] == 0x10801)   // svc LimitReached: the game's resource limit has no session left
                L.push_back("  0x10801: the game has no connection left to open (its system limit). TrophyNX still unlocks "
                            "these from the game's memory, a few seconds later.");
            else if (st[1]) L.push_back("  The game couldn't connect to TrophyNX's port: send this line with the logs.");
            if (st[3] == 0x10801)
                L.push_back("  Latched: no more connections tried until the game restarts (the bits are still set).");
        }
    }
    if (info.resync_state) {   // the game's own resync, called by the hook (0.16.7+): runs, running, calls started
        u32 rs[3] = {};
        readMemory(meta.main_nso.base + info.resync_state, rs, sizeof(rs));
        const u32 returned = rs[2] - (rs[1] ? 1 : 0);
        char b[160];
        std::snprintf(b, sizeof(b), "Resync (%s): %u call(s) started, %u returned.", info.resync.substr(0, 60).c_str(), rs[2], returned);
        L.push_back(b);
        if (rs[1]) {
            L.push_back("  WARNING: a resync call hasn't returned. If this stays after checking again, it threw or hung: "
                        "the hook won't call it again this run. If the game crashed or froze after loading, the resync is "
                        "the first suspect: uninstall the hook and report it.");
        }
    }
    dmnt::close();
    return t;
}

} // namespace livecheck
