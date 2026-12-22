// Checks of a finished patch, signatures that find a function again in the next version, facts about functions.
#include "hook_internal.h"

namespace hook {

// ---- structural check of a finished patch, and code facts for ranking ------------------------------------------
static bool isB(u32 w) { return (w & 0xFC000000u) == 0x14000000u; }
static bool isBl(u32 w) { return (w & 0xFC000000u) == 0x94000000u; }
static u64 branchTarget(u32 w, u64 at) { return static_cast<u64>(static_cast<s64>(at) + branchOffset(w)); }
static bool isRet(u32 w) { return (w & 0xFFFFFC1Fu) == 0xD65F0000u; }
static bool isBr(u32 w) { return (w & 0xFFFFFC1Fu) == 0xD61F0000u; }

// ---- update-resilient signatures (hook.txt "sig" lines) and retargeting ----------------------------------------
u32 signatureMask(u32 w, u32 page_regs) {
    if ((w & 0x1F000000u) == 0x10000000u) return 0x9F00001Fu;                     // adr / adrp: immlo, immhi
    if ((w & 0x7C000000u) == 0x14000000u) return 0xFC000000u;                     // b / bl: imm26
    if ((w & 0xFF000010u) == 0x54000000u) return 0xFF00001Fu;                     // b.cond: imm19
    if ((w & 0x7E000000u) == 0x34000000u) return 0xFF00001Fu;                     // cbz / cbnz: imm19
    if ((w & 0x7E000000u) == 0x36000000u) return 0xFFF8001Fu;                     // tbz / tbnz: imm14
    if ((w & 0x3B000000u) == 0x18000000u) return 0xFF00001Fu;                     // ldr (literal), prfm: imm19
    const u32 rn = (w >> 5) & 31;
    const bool paged = rn != 31 && (page_regs >> rn & 1);
    if (paged && (w & 0x7F800000u) == 0x11000000u) return 0xFFC003FFu;            // add wD/xD, xPage, #:lo12:
    if (paged && (w & 0x3B000000u) == 0x39000000u) return 0xFFC003FFu;            // ldr / str [xPage, #:lo12:]
    return 0xFFFFFFFFu;
}

bool signatureAt(const std::vector<u8>& mem, u64 at, u64 text_lo, u64 text_hi, std::vector<u8>& bytes, std::vector<u8>& mask) {
    bytes.clear();
    mask.clear();
    if (at < text_lo || at + 4 > text_hi || at % 4) return false;
    u32 page_regs = 0;   // registers an adrp in the window set: their :lo12: users move with the data
    for (u32 k = 0; k < kSignatureWords && at + 4ull * k + 4 <= text_hi && at + 4ull * k + 4 <= mem.size(); ++k) {
        u32 w;
        std::memcpy(&w, &mem[at + 4ull * k], 4);
        const u32 m = signatureMask(w, page_regs);
        if ((w & 0x9F000000u) == 0x90000000u) page_regs |= 1u << (w & 31);
        for (int b = 0; b < 4; ++b) {
            bytes.push_back(static_cast<u8>((w & m) >> (8 * b)));
            mask.push_back(static_cast<u8>(m >> (8 * b)));
        }
    }
    return bytes.size() >= 16;
}

static std::string hexBytes(const std::vector<u8>& v) {
    static const char* d = "0123456789ABCDEF";
    std::string o;
    for (u8 b : v) o += d[b >> 4], o += d[b & 15];
    return o;
}

static void signHooks(const std::vector<u8>& mem, u64 text_lo, u64 text_hi, Result& r) {
    r.signatures.clear();
    if (r.record) return;   // recording hooks: thousands, and a diagnostic, not a target to carry over
    for (const auto& h : r.hooks) {
        std::vector<u8> b, m;
        r.signatures.push_back(signatureAt(mem, h.address, text_lo, text_hi, b, m) ? hexBytes(b) + " " + hexBytes(m) : std::string());
    }
}

std::vector<Retarget> retargetImage(const std::vector<u8>& mem, u64 text_off, u64 text_size, const Info& old) {
    std::vector<Retarget> out;
    const u64 lo = text_off, hi = std::min<u64>(text_off + text_size, mem.size());
    for (const auto& s : old.sigs) {
        Retarget t;
        t.old_address = s.address;
        t.engine = s.engine;
        t.identity = s.identity;
        const size_t n = std::min(s.bytes.size(), s.mask.size()) / 4;
        if (n < 4) {
            t.status = "no signature";
            out.push_back(t);
            continue;
        }
        std::vector<u32> want(n), mask(n);
        for (size_t k = 0; k < n; ++k) {
            std::memcpy(&want[k], &s.bytes[4 * k], 4);
            std::memcpy(&mask[k], &s.mask[4 * k], 4);
        }
        for (u64 a = lo; a + 4 * n <= hi; a += 4) {
            u32 w;
            std::memcpy(&w, &mem[a], 4);
            if ((w & mask[0]) != want[0]) continue;
            size_t k = 1;
            for (; k < n; ++k) {
                std::memcpy(&w, &mem[a + 4 * k], 4);
                if ((w & mask[k]) != want[k]) break;
            }
            if (k < n) continue;
            ++t.matches;
            if (t.found.size() < 8) t.found.push_back(a);
        }
        t.status = t.matches == 0 ? "missing" : t.matches > 1 ? "ambiguous" : t.found[0] == s.address ? "same" : "moved";
        out.push_back(t);
    }
    return out;
}

bool retarget(const std::string& new_main_nso, const Info& old, std::vector<Retarget>& out, std::string& why) {
    out.clear();
    if (old.sigs.empty()) {
        why = "the old hook.txt has no signatures (written before 0.16.7, or a recording hook): make the hook again";
        return false;
    }
    Image img;
    if (!loadImage(new_main_nso, img, why)) return false;
    out = retargetImage(img.mem, img.text_off, img.text_size, old);
    return true;
}

std::string retargetLine(const Retarget& t) {
    std::string o = t.status + " " + hexOf(t.old_address);
    if (t.status == "same" || t.status == "moved") o += " -> " + hexOf(t.found[0]);
    if (t.status == "ambiguous") {
        o += " -> " + std::to_string(t.matches) + " matches:";
        for (u64 a : t.found) o += " " + hexOf(a);
        if (t.matches > t.found.size()) o += " ...";
        o += " (not guessed)";
    }
    if (t.status == "missing") o += " -> no match in the new main (the function changed: not guessed)";
    if (!t.identity.empty()) o += "  " + (t.engine.empty() ? std::string() : t.engine + " ") + t.identity;
    return o;
}

bool verifyImage(const std::vector<u8>& mem, u64 text_off, u64 text_size, u64 ro_off, u64 end, u64 mapped, Result& r,
                 std::vector<std::string>& problems) {
    problems.clear();
    if (!r.ok || r.hooks.empty()) return true;
    const u64 code_lo = text_off, code_hi = ro_off > text_off + text_size ? ro_off : text_off + text_size;
    auto rd = [&](const std::vector<u8>& m, u64 at) -> u32 {
        if (at + 4 > m.size()) return 0;
        u32 v;
        std::memcpy(&v, &m[at], 4);
        return v;
    };
    // 1. The IPS32 file: "IPS32", records {u32 BE offset (NSO header included), u16 BE size, bytes}, "EEOF".
    const std::vector<u8>& ips = r.ips;
    if (ips.size() < 9 || std::memcmp(ips.data(), "IPS32", 5) != 0) {
        problems.push_back("not an IPS32 patch");
        return false;
    }
    struct Rec {
        u64 at;
        std::vector<u8> bytes;
    };
    std::vector<Rec> recs;
    size_t p = 5;
    bool eof = false;
    while (p + 4 <= ips.size()) {
        if (std::memcmp(&ips[p], "EEOF", 4) == 0 && p + 4 == ips.size()) {
            eof = true;
            break;
        }
        if (p + 6 > ips.size()) break;
        const u64 off = (static_cast<u64>(ips[p]) << 24) | (static_cast<u64>(ips[p + 1]) << 16) |
                        (static_cast<u64>(ips[p + 2]) << 8) | ips[p + 3];
        const size_t n = (static_cast<size_t>(ips[p + 4]) << 8) | ips[p + 5];
        p += 6;
        if (n == 0 || p + n > ips.size() || off < 0x100) {
            problems.push_back("malformed IPS record at byte " + std::to_string(p - 6));
            return false;
        }
        recs.push_back({off - 0x100, std::vector<u8>(ips.begin() + static_cast<long>(p), ips.begin() + static_cast<long>(p + n))});
        p += n;
    }
    if (!eof) {
        problems.push_back("IPS patch has no EEOF end marker");
        return false;
    }
    // 2. Every record in the code segment; overlapping records must agree.
    std::vector<u8> patched(mem.begin(), mem.begin() + static_cast<long>(std::min<u64>(mem.size(), code_hi)));
    if (patched.size() < code_hi) patched.resize(code_hi, 0);
    std::vector<std::pair<u64, u64>> spans;
    for (const Rec& x : recs) {
        if (x.at < code_lo || x.at + x.bytes.size() > code_hi) {
            problems.push_back("record at " + hexOf(x.at) + " (" + std::to_string(x.bytes.size()) + " bytes) is outside main's code (" +
                               hexOf(code_lo) + "-" + hexOf(code_hi) + ")");
            continue;
        }
        if (x.at % 4) problems.push_back("record at " + hexOf(x.at) + " is not instruction-aligned");
        for (const auto& s : spans) {
            if (x.at < s.second && s.first < x.at + x.bytes.size()) {
                const u64 lo = std::max(x.at, s.first), hi = std::min<u64>(x.at + x.bytes.size(), s.second);
                if (std::memcmp(&patched[lo], &x.bytes[lo - x.at], hi - lo) != 0) {
                    problems.push_back("records at " + hexOf(s.first) + " and " + hexOf(x.at) + " overlap with different bytes");
                }
            }
        }
        spans.emplace_back(x.at, x.at + x.bytes.size());
        std::memcpy(&patched[x.at], x.bytes.data(), x.bytes.size());
    }
    // Every patched unconditional branch / call lands in code.
    for (const Rec& x : recs) {
        for (size_t k = 0; k + 4 <= x.bytes.size(); k += 4) {
            const u64 at = x.at + k;
            const u32 w = rd(patched, at);
            if ((isB(w) || isBl(w)) && x.bytes.size() == 4) {
                const u64 t = branchTarget(w, at);
                if (t < code_lo || t >= code_hi) problems.push_back("patched branch at " + hexOf(at) + " leaves main's code (" + hexOf(t) + ")");
            }
        }
    }
    // 3. Each hook: same build (the moved instruction is still there), entry = b to its cave, cave leads back.
    std::set<u64> sites;
    for (const Target& t : r.hooks) {
        const std::string who = t.method + " at " + hexOf(t.address);
        if (!sites.insert(t.address).second) problems.push_back(who + ": hooked twice");
        if (t.address < text_off || t.address + 4 > text_off + text_size) {
            problems.push_back(who + ": not in .text");
            continue;
        }
        if (rd(mem, t.address) != t.first_instruction) {
            problems.push_back(who + ": main has " + hexOf(rd(mem, t.address)) + " there, the hook moved " + hexOf(t.first_instruction) +
                               " (another build?)");
        }
        const u32 entry = rd(patched, t.address);
        if (!isB(entry)) {
            problems.push_back(who + ": its entry is not patched into a branch");
            continue;
        }
        const u64 cave = branchTarget(entry, t.address);
        if (t.cave && cave != t.cave) problems.push_back(who + ": branches to " + hexOf(cave) + ", its cave is " + hexOf(t.cave));
        bool covered = false;
        for (const auto& s : spans) covered = covered || (cave >= s.first && cave < s.second);
        if (!covered) {
            problems.push_back(who + ": its cave at " + hexOf(cave) + " is not written by the patch");
            continue;
        }
        // The way back: a b to the next instruction; or, for a moved ret / b / br, that control flow in the cave.
        const u32 f = t.first_instruction;
        bool back = false;
        for (u64 a = cave; a + 4 <= code_hi && a < cave + 4 * 512 && !back; a += 4) {
            const u32 w = rd(patched, a);
            if (isB(w) && branchTarget(w, a) == t.address + 4) back = true;
            else if (isRet(f) && isRet(w)) back = true;
            else if (isB(f) && isB(w) && branchTarget(w, a) == branchTarget(f, t.address)) back = true;
            else if (isBr(f) && w == f) back = true;
        }
        if (!back) problems.push_back(who + ": no way back from its cave to " + hexOf(t.address + 4));
        // Inside a function: the cave keeps the live registers (sub sp first, add sp right before the moved one).
        if (t.mid) {
            bool restored = false;
            for (u64 a = cave + 4; a + 8 <= code_hi && a < cave + 4 * 512 && !restored; a += 4) {
                restored = rd(patched, a) == 0x910183FFu && rd(patched, a + 4) == f;
            }
            if (pcRelative(f) || rd(patched, cave) != 0xD10183FFu || !restored) {
                problems.push_back(who + ": hooked inside a function, but its cave doesn't keep x8-x17 and the flags around it");
            }
        }
    }
    // 4. Memory: counter and bits in the free bytes after .bss, up to the page end.
    u64 nbits = 0;
    if (r.record) {
        nbits = r.hooks.size() * 8;
    } else {
        for (size_t i = 0; i < r.achievements.size(); ++i) {
            const u64 v = r.by_name ? i : static_cast<u64>(std::max<s64>(0, r.achievements[i].value));
            nbits = std::max(nbits, v + 1);
        }
    }
    if (r.counter && (r.counter < end || r.counter + 4 > mapped)) {
        problems.push_back("counter at " + hexOf(r.counter) + " is outside the free bytes after .bss (" + hexOf(end) + "-" + hexOf(mapped) + ")");
    }
    if (r.bits < end || r.bits + (nbits + 7) / 8 > mapped) {
        problems.push_back("bits at " + hexOf(r.bits) + " (" + std::to_string((nbits + 7) / 8) + " bytes) are outside the free bytes after .bss (" +
                           hexOf(end) + "-" + hexOf(mapped) + ")");
    }
    if (r.report_status && (r.report_status < end || r.report_status + 16 > mapped)) {
        problems.push_back("direct report status at " + hexOf(r.report_status) + " is outside the free bytes after .bss");
    }
    if (r.resync_state && (r.resync_state < end || r.resync_state + 16 > mapped ||
                           (r.report_status && r.resync_state < r.report_status + 16 && r.report_status < r.resync_state + 16))) {
        problems.push_back("resync state at " + hexOf(r.resync_state) + " is outside the free bytes after .bss or overlaps the report's status");
    }
    if (problems.empty()) signHooks(mem, text_off, text_off + text_size, r);
    return problems.empty();
}

bool verify(const std::string& main_nso, Result& r) {
    if (!r.ok || r.hooks.empty()) return true;
    Image img;
    std::string why;
    std::vector<std::string> problems;
    if (!loadImage(main_nso, img, why, r.engine == "level5")) {
        problems.push_back("main: " + why);
    } else if (img.aarch32) {
        if (r.engine == "level5") verifyLevel5(img, r, problems);
        else problems.push_back("a 64-bit patch for a 32-bit main");
    } else {
        verifyImage(img.mem, img.text_off, img.text_size, img.ro_off, img.end, img.mapped, r, problems);
    }
    std::string detail;
    for (size_t i = 0; i < problems.size() && i < 3; ++i) detail += (i ? "; " : "") + problems[i];
    if (problems.size() > 3) detail += "; " + std::to_string(problems.size() - 3) + " more";
    if (problems.empty()) {
        if (!r.resync.empty()) {
            addCheck(r, "resync", true,
                     "calls " + r.resync + " on its 16th, 256th, 4096th... run. If the game crashes or freezes soon after "
                     "loading, suspect the resync first: uninstall the hook and report it (the check shows calls started "
                     "vs. returned)");
        }
        addCheck(r, "patch structure", true,
                 std::to_string(r.hooks.size()) + " hook(s): entries, caves, way back, bounds and memory checked against build " +
                     r.build_id.substr(0, 16));
        return true;
    }
    addCheck(r, "patch structure", false, detail);
    for (const auto& x : problems) r.log.push_back("patch check: " + x);
    r.ok = false;
    r.why = "the patch failed its structural check (" + problems[0] + "): not offered for install";
    return false;
}

bool codeFacts(const std::string& main_nso, const std::vector<u64>& addresses, std::vector<CodeFacts>& out, std::string& why) {
    out.clear();
    Image img;
    if (!loadImage(main_nso, img, why)) return false;
    const u64 lo = img.text_off, hi = img.text_off + img.text_size;
    std::map<u64, size_t> want;
    for (size_t i = 0; i < addresses.size(); ++i) {
        CodeFacts f;
        f.address = addresses[i];
        f.in_text = f.address >= lo && f.address + 4 <= hi;
        out.push_back(f);
        if (f.in_text) want.emplace(f.address, i);
    }
    if (want.empty()) return true;
    // Incoming: one pass over .text (b / bl) and the relocated pointers.
    for (u64 a = lo; a + 4 <= hi; a += 4) {
        const u32 w = img.rd32(a);
        if (!isB(w) && !isBl(w)) continue;
        const auto it = want.find(branchTarget(w, a));
        if (it == want.end()) continue;
        CodeFacts& f = out[it->second];
        if (isB(w)) {
            ++f.tail_calls;
            continue;
        }
        ++f.direct_calls;
        const u32 n = img.rd32(a + 4);
        const bool cb = ((n & 0x7E000000u) == 0x34000000u || (n & 0x7E000000u) == 0x36000000u) && (n & 31) == 0;   // cbz/cbnz/tbz/tbnz x0
        const bool cmp = (n & 0x1Fu) == 31 && ((n >> 5) & 31) == 0 &&
                         ((n & 0x7F000000u) == 0x71000000u || (n & 0x7F000000u) == 0x72000000u || (n & 0x7F200000u) == 0x6A000000u);   // cmp/tst w0
        f.tested_after += cb || cmp;
    }
    for (const auto& rel : img.relative) {
        const auto it = want.find(rel.second);
        if (it != want.end() && rel.first >= img.data_off) ++out[it->second].pointers;
    }
    // The body: up to the first ret.
    for (auto& f : out) {
        if (!f.in_text) continue;
        f.first = img.rd32(f.address);
        f.tail = isB(f.first);
        const u32 second = img.rd32(f.address + 4);
        f.stub = isRet(f.first) || ((f.first & 0x7F800000u) == 0x52800000u && (f.first & 31) == 0 && isRet(second));   // movz w0/x0, #imm; ret
        for (u64 a = f.address; a + 4 <= hi && f.length < 4096; a += 4) {
            const u32 w = img.rd32(a);
            ++f.length;
            if (isBl(w)) ++f.calls_out;
            if (isRet(w)) break;
        }
    }
    return true;
}

} // namespace hook
