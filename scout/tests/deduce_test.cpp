// Names for numbered achievements (source/deduce.cpp): small functions of real AArch64 code around SetProgress(trophyId, progress),
// against Overcooked! 2's Steam texts (its own code isn't in the repository: which number is which here is made up).
#include "deduce.h"

#include <cstdio>
#include <cstring>

static int g_fail = 0;
#define DCHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

namespace {

struct Asm {
    std::vector<u8> mem = std::vector<u8>(0x100, 0);
    std::vector<deduce::Method> methods;
    std::vector<std::string> names;
    u64 at() const { return mem.size(); }
    void w(u32 v) { for (int i = 0; i < 4; ++i) mem.push_back(static_cast<u8>(v >> (8 * i))); }
    u64 fn(const std::string& name) {
        methods.push_back({at(), static_cast<u32>(names.size())});
        names.push_back(name);
        w(0xA9BF7BFD);   // stp x29, x30, [sp, #-16]!
        return at() - 4;
    }
    void ret() { w(0xA8C17BFD); w(0xD65F03C0); }
    void bl(u64 to) { w(0x94000000u | (static_cast<u32>((static_cast<s64>(to) - static_cast<s64>(at())) / 4) & 0x3FFFFFF)); }
    void b(u64 to) { w(0x14000000u | (static_cast<u32>((static_cast<s64>(to) - static_cast<s64>(at())) / 4) & 0x3FFFFFF)); }
    void mov(u32 rd, u32 v) { w(0x52800000u | (v << 5) | rd); }
    void movr(u32 rd, u32 rm) { w(0x2A0003E0u | (rm << 16) | rd); }
    void cmp(u32 rn, u32 v) { w(0x7100001Fu | (v << 10) | (rn << 5)); }
    void skip(u32 words) { w(0x5400000Bu | (words << 5)); }   // b.lt
    u64 leaf(const std::string& name) { const u64 a = fn(name); ret(); return a; }
    std::vector<deduce::Clue> clues(u64 target, u32 reg, std::vector<std::string>& log) const {
        return deduce::findClues(mem, 0x100, mem.size() - 0x100, methods, [&](u32 i) { return names[i]; }, {{target, reg}}, log);
    }
};

std::vector<RefAchievement> list() {
    static const char* const k[][3] = {
        {"Complete the game", "The Unbread", "Complete the main story campaign"}, {"Complete all hidden levels with 3 stars", "The Secret Ingredient", ""},
        {"Deliver X recipes", "A Grand Dining Experience", "Deliver 1000 Meals"}, {"Complete world 4 with 3 stars", "Sous Chef", "Get 3 stars on every level in World 4"},
        {"Win X versus games", "Battered!", "Win 10 games in versus mode"}, {"Unlock all chefs", "Too Many Cooks", "Unlock all the chefs"},
        {"Extinguish a burning kitchen", "If You Can't Stand the Heat", "Extinguish a burning kitchen"}, {"Complete the tutorial level", "And Suet Begins", "Complete the tutorial level"},
        {"Throw X items", "Toss Lightly", "Throw 500 items"}, {"Catch X items", "I Ain't No Butterfingers", "Catch 250 items"},
        {"X food binned", "Bangers And Trash", "Put 99 items in the bin"}, {"Wash X plates", "Dishwasher", "Wash 300 plates"},
        {"Use all emotes", "It's Bean Emotional", "Use every emote"}, {"Go through X portals", "Jelly-Porter", "Go through portals 75 times"},
        {"Chop X ingredients", "Get To The Chopper", "Chop 800 items"}, {"Hit all switches on the world map", "Switch It Up", "Hit all the switches on the world map"}};
    std::vector<RefAchievement> out;
    for (const auto& e : k) {
        RefAchievement r;
        r.id = e[0]; r.name = e[1]; r.desc = e[2];
        out.push_back(r);
    }
    return out;
}

} // namespace

int main() {
    const std::vector<RefAchievement> ref = list();
    std::vector<long long> values;
    for (int i = 0; i < 64; ++i) values.push_back(i);
    std::string how;
    std::vector<std::string> log;

    // One place each: a class that says it, a counter's getter and its limit, a function that only hands the number on.
    // Number = position + `shift` (the shuffled one: no order).
    auto game = [&](int shift, const std::vector<int>& moved) {
        Asm a;
        auto num = [&](int entry) { return static_cast<u32>((moved.empty() ? entry : moved[static_cast<size_t>(entry)]) + shift); };
        const u64 set = a.leaf("Team17.AchievementManager.SetProgress");
        const u64 give = a.fn("AchievementManager.Give");                        // (this, id)
        a.movr(19, 1); a.bl(a.leaf("Foo.Bar") /* placed inside: only its address matters */);
        (void)give;
        const u64 give2 = a.fn("AchievementManager.GiveNow");
        a.movr(1, 1); a.bl(set); a.ret();
        const u64 plates = a.leaf("GameStats.get_PlatesWashed"), thrown = a.leaf("GameStats.get_ItemsThrown"), noise = a.leaf("UnityEngine.Debug.Log");
        a.fn("ServerWashingStation.UpdateSynchronising"); a.bl(plates); a.cmp(0, 299); a.skip(3); a.mov(1, num(11)); a.bl(set); a.ret();
        a.fn("PlayerThrow.OnThrow"); a.bl(thrown); a.cmp(0, 500); a.skip(3); a.mov(1, num(8)); a.bl(noise); a.mov(1, num(8)); a.bl(give2); a.ret();
        a.fn("FireExtinguisher.Extinguish"); a.mov(1, num(6)); a.b(set);
        a.fn("TeleportalPortal.Enter"); a.cmp(0, 75); a.mov(1, num(13)); a.bl(set); a.ret();
        a.fn("Emotes.EmoteWheel.Play"); a.mov(1, num(12)); a.bl(give2); a.ret();
        a.fn("LoaderThing.Go"); a.w(0xB9401001); a.bl(set); a.ret();             // ldr w1, [x0, #16]: not a constant
        return a;
    };
    {
        const Asm a = game(1, {});
        const u64 set = a.methods[0].at;
        const std::vector<deduce::Clue> c = a.clues(set, 1, log);
        DCHECK(c.size() == 5);
        bool wash = false;
        for (const auto& x : c) wash = wash || (x.value == 12 && x.texts.size() == 2 && x.texts[1] == "GameStats.get_PlatesWashed" && x.numbers.size() == 2 && x.numbers[1] == 300);
        DCHECK(wash);
        const std::vector<int> n = deduce::names(ref, values, c, how);
        DCHECK(how.find("order") != std::string::npos);
        DCHECK(n[0] == -1 && n[1] == 0 && n[8] == 7 && n[16] == 15 && n[17] == -1);   // the tutorial, never seen in the code, too
    }
    {   // the game's numbers follow no order: only what the code itself tells, nothing else
        std::vector<int> moved = {5, 9, 1, 14, 2, 12, 3, 10, 0, 15, 4, 8, 7, 11, 6, 13};
        const Asm a = game(0, moved);
        const std::vector<int> n = deduce::names(ref, values, a.clues(a.methods[0].at, 1, log), how);
        DCHECK(how.find("order") == std::string::npos);
        DCHECK(n[8] == 11 && n[0] == 8);
        size_t wrong = 0, named = 0;
        for (size_t k = 0; k < 16; ++k) {
            if (n[k] < 0) continue;
            ++named;
            wrong += moved[static_cast<size_t>(n[k])] != static_cast<int>(k);
        }
        DCHECK(wrong == 0 && named >= 2 && named <= 5);
    }
    {   // one method that checks everything, with no getter between: its words are around every number, so they tell nothing
        Asm a;
        const u64 set = a.leaf("Achievements.SetProgress");
        a.fn("PlateWashingAndThrowManager.CheckAll");
        for (u32 k = 0; k < 16; ++k) { a.mov(1, k); a.bl(set); }
        a.ret();
        const auto c = a.clues(set, 1, log);
        DCHECK(c.size() == 16);
        for (int x : deduce::names(ref, values, c, how)) DCHECK(x == -1);
        DCHECK(how.empty());
    }
    {   // numbers the list has no room for: this isn't its order
        Asm a = game(1, {});
        a.fn("Other.Thing"); a.mov(1, 60); a.bl(a.methods[0].at); a.ret();
        const std::vector<int> n = deduce::names(ref, values, a.clues(a.methods[0].at, 1, log), how);
        DCHECK(how.find("order") == std::string::npos && n[8] == -1);
    }
    {   // constants as compilers write them, and a call in between that loses a scratch register
        Asm a;
        const u64 set = a.leaf("Achievements.Set"), other = a.leaf("Kitchen.Burn");
        a.fn("One.A"); a.w(0x320003E1); a.bl(set); a.ret();                      // orr w1, wzr, #1
        a.fn("One.B"); a.w(0x32000BE1); a.bl(set); a.ret();                      // orr w1, wzr, #7
        a.fn("One.C"); a.w(0x321F0BE1); a.bl(set); a.ret();                      // orr w1, wzr, #0xE
        a.fn("One.D"); a.w(0x2A1F03E1); a.bl(set); a.ret();                      // mov w1, wzr
        a.fn("One.E"); a.mov(20, 5); a.bl(other); a.movr(1, 20); a.bl(set); a.ret();
        a.fn("One.F"); a.mov(1, 6); a.bl(other); a.bl(set); a.ret();
        std::vector<long long> v;
        for (const auto& x : a.clues(set, 1, log)) v.push_back(x.value);
        DCHECK((v == std::vector<long long>{1, 7, 14, 0, 5}));
    }
    {
        const deduce::Order o = deduce::orderOf({{3, 2}, {8, 7}, {5, 5}});
        DCHECK(o.shift == 1 && o.agree == 2 && o.against == 1);
        DCHECK(deduce::orderOf({}).shift == 0);
    }
    std::printf(g_fail ? "%d FAILURE(S)\n" : "deduce: ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}
