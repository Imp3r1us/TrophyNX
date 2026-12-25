#include "deduce.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace deduce {

namespace {

constexpr int kConstantBack = 64;    // instructions back to where the number is set
constexpr int kWindow = 48;          // instructions before an unlock that belong to it
constexpr size_t kMaxSites = 4000;   // calls looked at: more isn't an unlock

struct Code {
    const std::vector<u8>& mem;
    u64 lo, hi;
    u32 at(u64 a) const {
        u32 w = 0;
        if (a + 4 <= mem.size()) std::memcpy(&w, mem.data() + a, 4);
        return w;
    }
};

bool isCall(u32 w) { return (w & 0xFC000000u) == 0x94000000u; }          // bl
bool isJump(u32 w) { return (w & 0xFC000000u) == 0x14000000u; }          // b
bool isAnyCall(u32 w) { return isCall(w) || (w & 0xFFFFFC1Fu) == 0xD63F0000u; }   // bl, blr
bool isEnd(u32 w) { return isJump(w) || (w & 0xFFFFFC1Fu) == 0xD65F0000u || (w & 0xFFFFFC1Fu) == 0xD61F0000u; }   // b, ret, br
u64 targetOf(u64 a, u32 w) { return a + static_cast<u64>(static_cast<s64>(static_cast<s32>(w << 6) >> 6) * 4); }

// mov wD, #imm in any of its forms: movz, movn, orr with wzr (a run of ones, turned, repeated).
bool constantOf(u32 w, long long& v) {
    if ((w & 0x7F800000u) == 0x52800000u) {                                  // movz
        v = static_cast<long long>((w >> 5) & 0xFFFF) << (16 * ((w >> 21) & 3));
        return true;
    }
    if ((w & 0x7F800000u) == 0x12800000u) {                                  // movn
        v = ~(static_cast<long long>((w >> 5) & 0xFFFF) << (16 * ((w >> 21) & 3)));
        return true;
    }
    if ((w & 0xFFC003E0u) == 0x320003E0u) {                                  // orr wD, wzr, #bitmask
        const u32 r = (w >> 16) & 63, s = (w >> 10) & 63;
        u32 size = 32;
        while (size > 2 && (s & size)) size >>= 1;                           // 0xxxxx: 32, 10xxxx: 16, 110xxx: 8...
        const u32 ones = (s & (size - 1)) + 1, turn = r & (size - 1);
        if (ones >= size) return false;
        const u32 mask = size == 32 ? 0xFFFFFFFFu : (1u << size) - 1;
        u32 e = (1u << ones) - 1;
        if (turn) e = ((e >> turn) | (e << (size - turn))) & mask;
        u32 full = 0;
        for (u32 k = 0; k < 32; k += size) full |= e << k;
        v = full;
        return true;
    }
    return false;
}

// Writes `reg`? Only what matters here: integer results, loads, pairs.
bool writes(u32 w, u32 reg) {
    if (isJump(w) || isCall(w)) return false;
    if ((w & 0x7C000000u) == 0x34000000u || (w & 0xFF000000u) == 0x54000000u) return false;   // cbz / tbz, b.cond
    if ((w & 0x0A000000u) == 0x08000000u) {                                                  // loads and stores
        if (w & 0x04000000u) return false;                                                   // of floats
        const bool pair = (w & 0x3A000000u) == 0x28000000u;
        if (pair) return (w & 0x00400000u) && ((w & 31) == reg || ((w >> 10) & 31) == reg);
        const bool load = (w & 0x3B000000u) == 0x18000000u || (w & 0x00C00000u);
        return load && (w & 31) == reg;
    }
    if ((w & 0x0E000000u) == 0x0E000000u) return (w & 0x7F20FC00u) == 0x1E200000u && (w & 31) == reg;   // floats: only fcvt / fmov to w
    return (w & 31) == reg;
}

enum class From { Unknown, Constant, Parameter };

// What x`reg` holds just before `at` in the function that starts at `start`: a constant, or that function's own parameter.
From whereFrom(const Code& c, u64 start, u64 at, u32 reg, long long& value, u32& param, u64& set_at) {
    u64 a = at;
    for (int k = 0; k < kConstantBack && a > start; ++k) {
        a -= 4;
        const u32 w = c.at(a);
        if (isEnd(w)) return From::Unknown;   // this path starts at a label we don't follow
        if (isAnyCall(w)) {
            if (reg < 19 || reg > 28) return From::Unknown;
            continue;
        }
        if (!writes(w, reg)) continue;
        if (constantOf(w, value)) {
            set_at = a;
            return From::Constant;
        }
        if ((w & 0x7FE0FFE0u) == 0x2A0003E0u) {                              // mov wD, wM
            const u32 m = (w >> 16) & 31;
            if (m == 31) {
                value = 0;
                set_at = a;
                return From::Constant;
            }
            reg = m;
            continue;
        }
        return From::Unknown;
    }
    if (a != start || reg > 7) return From::Unknown;
    param = reg;
    return From::Parameter;
}

std::string lower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// Libraries say nothing about the game.
bool library(const std::string& name) {
    static const char* const kNs[] = {"System.", "UnityEngine.", "Unity.", "Mono.", "Microsoft.", "TMPro.", "Steamworks.", "nn."};
    for (const char* n : kNs) {
        if (name.compare(0, std::strlen(n), n) == 0) return true;
    }
    return false;
}

// Words of an identifier or a sentence, lower case, without endings (Washing, washed, plates -> wash, wash, plate).
std::vector<std::string> wordsOf(const std::string& s) {
    static const std::set<std::string> kSkip = {
        "a", "an", "the", "of", "in", "on", "to", "at", "by", "for", "and", "or", "with", "all", "any", "every", "each", "your", "you", "it",
        "is", "are", "be", "from", "into", "get", "set", "x", "ach", "achiev", "achievement", "trophy", "troph", "unlock", "award", "grant",
        "manager", "controller", "system", "game", "on", "update", "start", "awake", "check", "is", "has", "do", "move", "next", "ctor", "invoke",
        "server", "client", "handler", "event", "callback", "count", "progress", "stat", "inc", "add", "increment", "instance", "singleton",
        "current", "state", "data", "info", "d", "b", "c", "id", "value", "new", "time", "times", "than", "more", "one", "up", "out", "that"};
    std::vector<std::string> out;
    std::string w;
    auto flush = [&]() {
        std::string l = lower(w);
        w.clear();
        if (l.size() < 3 || kSkip.count(l)) return;
        for (const char* end : {"ing", "ed", "es", "er", "s"}) {
            const size_t n = std::strlen(end);
            if (l.size() >= n + 3 && l.compare(l.size() - n, n, end) == 0) {
                l.resize(l.size() - n);
                break;
            }
        }
        if (l.size() > 3 && l.back() == 'e') l.pop_back();                                   // plate / plat(es)
        if (l.size() > 3 && l[l.size() - 1] == l[l.size() - 2]) l.pop_back();                // chopp(ed) / chop
        if (!kSkip.count(l)) out.push_back(l);
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(s[i]);
        if (!std::isalpha(ch)) {
            if (ch != '\'') flush();
            continue;
        }
        if (!w.empty() && std::isupper(ch) &&
            (std::islower(static_cast<unsigned char>(w.back())) || (i + 1 < s.size() && std::islower(static_cast<unsigned char>(s[i + 1]))))) flush();
        w.push_back(static_cast<char>(ch));
    }
    flush();
    return out;
}

std::set<long long> numbersOf(const std::string& s) {
    std::set<long long> out;
    for (size_t i = 0; i < s.size();) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) { ++i; continue; }
        long long v = 0;
        for (; i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) ||
                                (s[i] == ',' && i + 3 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])))); ++i) {
            if (s[i] != ',' && v < 1000000000) v = v * 10 + (s[i] - '0');
        }
        if (v >= 10) out.insert(v);
    }
    return out;
}

} // namespace

std::vector<Clue> findClues(const std::vector<u8>& mem, u64 text_off, u64 text_size, std::vector<Method> methods,
                            const NameOf& nameOf, const std::vector<std::pair<u64, u32>>& targets, std::vector<std::string>& log) {
    std::vector<Clue> out;
    if (targets.empty() || methods.empty()) return out;
    const Code c{mem, text_off, std::min<u64>(text_off + text_size, mem.size() & ~3ull)};
    std::stable_sort(methods.begin(), methods.end(), [](const Method& a, const Method& b) { return a.at < b.at; });
    // The function an address is in / starts. Code that several methods share (the linker folds equal bodies) has no name.
    auto owner = [&](u64 a) -> const Method* {
        auto it = std::upper_bound(methods.begin(), methods.end(), a, [](u64 x, const Method& m) { return x < m.at; });
        return it == methods.begin() ? nullptr : &*std::prev(it);
    };
    auto nameAt = [&](u64 start) -> std::string {
        auto it = std::lower_bound(methods.begin(), methods.end(), start, [](const Method& m, u64 x) { return m.at < x; });
        if (it == methods.end() || it->at != start) return "";
        const auto next = std::next(it);
        if (next != methods.end() && next->at == start) return "";
        const std::string name = nameOf(it->index);
        return library(name) ? "" : name;
    };

    std::map<u64, u32> all;                                // the hooked methods and those that hand a number on to them
    std::vector<std::pair<u64, u32>> level(targets);
    size_t sites = 0, unknown = 0;
    std::map<u64, std::pair<long long, u64>> unlocks;      // call -> {number, where it is set}
    for (int depth = 0; depth < 3 && !level.empty(); ++depth) {
        std::map<u64, u32> now;
        for (const auto& t : level) {
            if (all.emplace(t).second) now.insert(t);
        }
        level.clear();
        if (now.empty()) break;
        for (u64 a = c.lo; a + 4 <= c.hi; a += 4) {
            const u32 w = c.at(a);
            if (!isCall(w) && !isJump(w)) continue;
            const auto it = now.find(targetOf(a, w));
            if (it == now.end()) continue;
            const Method* in = owner(a);
            if (!in || in->at == it->first || ++sites > kMaxSites) continue;
            long long v = 0;
            u32 param = 0;
            u64 set_at = 0;
            const From from = whereFrom(c, in->at, a, it->second, v, param, set_at);
            if (from == From::Constant) unlocks[a] = {v, set_at};
            else if (from == From::Parameter) level.emplace_back(in->at, param);
            else ++unknown;
        }
    }

    for (const auto& u : unlocks) {
        Clue clue;
        clue.value = u.second.first;
        const Method* in = owner(u.first);
        const std::string where = nameAt(in->at);
        if (!where.empty()) clue.texts.push_back(where);
        u64 a = u.first;
        for (int k = 0; k < kWindow && a > in->at; ++k) {
            a -= 4;
            const u32 w = c.at(a);
            if (a != u.first && (unlocks.count(a) || isEnd(w))) break;     // the one before
            if (isCall(w)) {
                const u64 t = targetOf(a, w);
                const std::string n = all.count(t) ? "" : nameAt(t);
                if (!n.empty()) clue.texts.push_back(n);
            }
            long long v = -1;
            if ((w & 0x7F80001Fu) == 0x7100001Fu) v = (w >> 10) & 0xFFF;     // cmp w, #imm
            else if (a != u.second.second) constantOf(w, v);
            if (v >= 10 && v <= 10000000) {
                clue.numbers.push_back(v);
                if ((w & 0x7F80001Fu) == 0x7100001Fu) clue.numbers.push_back(v + 1);   // "> 299"
            }
        }
        out.push_back(clue);
    }
    log.push_back("clues: " + std::to_string(sites) + " call(s) with a number, " + std::to_string(out.size()) + " with a constant one, " +
                  std::to_string(unknown) + " unclear, " + std::to_string(all.size() - std::min(all.size(), targets.size())) + " function(s) in between");
    return out;
}

Order orderOf(const std::vector<std::pair<long long, int>>& known) {
    std::map<long long, size_t> votes;
    for (const auto& k : known) ++votes[k.first - k.second];
    Order o;
    for (const auto& v : votes) {
        if (v.second > o.agree) o.shift = v.first, o.agree = v.second;
    }
    o.against = known.size() - o.agree;
    return o;
}

std::vector<int> names(const std::vector<RefAchievement>& ref, const std::vector<long long>& values,
                       const std::vector<Clue>& clues, std::string& how) {
    how.clear();
    std::vector<int> out(values.size(), -1);
    const size_t n = ref.size();
    if (n < 4 || clues.empty()) return out;
    // What each entry says, and how rare each word is: "wash" in one entry tells more than "level" in twenty.
    std::vector<std::set<std::string>> words(n);
    std::vector<std::set<long long>> nums(n);
    std::map<std::string, size_t> word_df;
    std::map<long long, size_t> num_df;
    for (size_t i = 0; i < n; ++i) {
        for (const std::string* s : {&ref[i].id, &ref[i].name, &ref[i].desc}) {
            for (const auto& w : wordsOf(*s)) words[i].insert(w);
        }
        nums[i] = numbersOf(ref[i].desc);
        for (const auto& w : words[i]) ++word_df[w];
        for (long long v : nums[i]) ++num_df[v];
    }
    auto weight = [&](size_t df) { return std::log((1.0 + static_cast<double>(n)) / static_cast<double>(df)); };
    // What the code says about each number. A word around many different numbers (the class all unlocks are in) says nothing.
    std::map<long long, std::set<std::string>> said;
    std::map<long long, std::set<long long>> said_nums;
    for (const Clue& k : clues) {
        auto& w = said[k.value];
        for (const auto& t : k.texts) {
            for (const auto& x : wordsOf(t)) w.insert(x);
        }
        said_nums[k.value].insert(k.numbers.begin(), k.numbers.end());
    }
    std::map<std::string, size_t> around;
    std::map<long long, size_t> around_nums;
    for (const auto& s : said) {
        for (const auto& w : s.second) ++around[w];
    }
    for (const auto& s : said_nums) {
        for (long long v : s.second) ++around_nums[v];
    }
    const size_t common = std::max<size_t>(3, said.size() / 4);

    // Each number's best entry, when it is far better than the second.
    struct Vote { long long value; int entry; size_t signs; };
    std::vector<Vote> votes;
    for (const auto& s : said) {
        double best = 0, second = 0;
        int at = -1;
        size_t signs = 0;
        for (size_t i = 0; i < n; ++i) {
            double score = 0;
            size_t hit = 0;
            for (const auto& w : s.second) {
                if (around[w] > common || !words[i].count(w)) continue;
                score += weight(word_df[w]);
                ++hit;
            }
            for (long long v : said_nums[s.first]) {
                if (around_nums[v] > common || !nums[i].count(v)) continue;
                score += weight(num_df[v]);
                ++hit;
            }
            if (score > best) {
                second = best;
                best = score;
                at = static_cast<int>(i);
                signs = hit;
            } else {
                second = std::max(second, score);
            }
        }
        if (at >= 0 && best >= 0.6 * weight(1) && best >= 1.5 * second) votes.push_back({s.first, at, signs});
    }
    if (votes.empty()) return out;

    // The order: most votes on one shift, 4 at least, and no more than one in five elsewhere.
    std::vector<std::pair<long long, int>> known;
    for (const Vote& v : votes) known.emplace_back(v.value, v.entry);
    const Order o = orderOf(known);
    bool inside = true;   // every number the code passes has an entry there
    for (const auto& s : said) inside = inside && s.first >= o.shift && s.first < o.shift + static_cast<long long>(n);
    if (o.agree >= 4 && o.against * 4 <= o.agree && inside) {
        std::set<long long> odd;   // a vote elsewhere: neither its number nor its entry is sure
        for (const Vote& v : votes) {
            if (v.value - v.entry == o.shift) continue;
            odd.insert(v.value);
            odd.insert(v.entry + o.shift);
        }
        for (size_t k = 0; k < values.size(); ++k) {
            const long long i = values[k] - o.shift;
            if (i >= 0 && i < static_cast<long long>(n) && !odd.count(values[k])) out[k] = static_cast<int>(i);
        }
        how = "the list's order, which the code around " + std::to_string(o.agree) + " unlocks confirms" +
              (o.against ? " (" + std::to_string(o.against) + " don't: left out)" : "");
        return out;
    }
    // One by one: two signs at least, and the entry fits no other number.
    std::map<int, size_t> given;
    for (const Vote& v : votes) ++given[v.entry];
    size_t got = 0;
    for (const Vote& v : votes) {
        if (v.signs < 2 || given[v.entry] != 1) continue;
        for (size_t k = 0; k < values.size(); ++k) {
            if (values[k] == v.value) out[k] = v.entry, ++got;
        }
    }
    if (got) how = "the code around the unlocks";
    return out;
}

} // namespace deduce
