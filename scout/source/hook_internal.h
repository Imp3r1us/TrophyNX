#pragma once

// Shared by the hook*.cpp files only: the image of main, relocations, cave helpers. The engine's interface is hook.h.
#include "hook.h"
#include "analyzer.h"
#include "json.h"
#include "level5.h"
#include "nso.h"
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <unordered_set>
#include <unordered_map>
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace hook {

s64 branchOffset(u32 w);

constexpr u64 kCaveStride = 80;          // up to 19 instructions, 16-aligned
constexpr size_t kMaxHooks = 4;
// Unity: the game's own layer and the console's can both be candidates (SUPERHOT: Achievement.Report reaches
// SystemAchievement.Report only when the console's table has the id), so a few more hooks; they drop again when
// the names don't fit after .text.
constexpr size_t kMaxIl2cppHooks = 6;
constexpr u32 kMaxValue = 4094;          // the range check is a 12-bit compare

struct Image {
    std::vector<u8> mem;
    u64 text_off = 0, text_size = 0, ro_off = 0, ro_size = 0, data_off = 0, data_size = 0, end = 0, mapped = 0;
    u64 dynsym = 0, dynsym_size = 0, dynstr = 0, dynstr_size = 0;   // in main (exported symbols, when kept)
    u8 build_id[32] = {};
    std::vector<std::pair<u64, u64>> relative;   // slot -> target (R_AARCH64_RELATIVE)
    std::vector<std::pair<u64, u64>> imports;    // GOT slot -> name (offset in dynstr) of a function in another module
    bool aarch32 = false;                        // a 32-bit main (loadImage with allow32): no relocations applied

    u32 rd32(u64 at) const {
        if (at + 4 > mem.size()) return 0;
        u32 v;
        std::memcpy(&v, &mem[at], 4);
        return v;
    }
    u64 rd64(u64 at) const {
        if (at + 8 > mem.size()) return 0;
        u64 v;
        std::memcpy(&v, &mem[at], 8);
        return v;
    }
};

// Il2CppCodeGenModule of an image: {const char* moduleName; u32 methodPointerCount; Il2CppMethodPointer* methodPointers}.
struct Module {
    u64 pointers = 0;
    u32 count = 0;
};

struct UeEnum {
    std::string name;
    std::vector<il2cpp::EnumMember> members;
};

struct UeFunction {
    std::string name;
    u64 thunk = 0;
};

// Sorted (slot, target) relocations, for lookups.
struct Relocs {
    std::vector<std::pair<u64, u64>> v;
    explicit Relocs(const Image& img) : v(img.relative) { std::sort(v.begin(), v.end()); }
    u64 at(u64 slot) const {   // 0 when not relocated
        auto it = std::lower_bound(v.begin(), v.end(), std::pair<u64, u64>(slot, 0));
        return it != v.end() && it->first == slot ? it->second : 0;
    }
};

struct RamPlan {
    u64 counter = 0, bits = 0;
    bool hash = false;
    u64 room_bits = 0;
    std::string note;
};

// A YYC game's scripts and object events are C++ functions, listed in main by name ({"gml_Object_obj_cat_Step_0",
// code} pairs). Ports often drop the achievement calls, but the events that earned them are still there: an events
// file maps achievement ids to such functions, and each hook sets its own bit when its function runs. Recording
// hooks most of them with one 8-bit run counter each, to find which ones an action runs.

struct GmFunc {
    std::string name;
    u64 code = 0;
};

struct Region {
    u64 lo = 0, hi = 0;   // where cave code may go
    u64 dead = 0;         // a dead script's entry (becomes a bare ret), 0 after .text
};

// A debug / cheat / editor / test function that may give its bytes to hook code: its name, and how many pointers
// may refer to it (a Unity method's table entry: 1; native code: 0, a vtable entry would mean hidden calls).
struct SpareName {
    std::string name;
    size_t pointers = 0;
};

// ---- hook_image.cpp
std::string hexOf(u64 v);
bool loadImage(const std::string& path, Image& img, std::string& why, bool allow32 = false);
bool findModule(const Image& img, const std::string& image_name, Module& out);
bool findGlobalTable(const Image& img, u32 needed, Module& out);
std::string lower(std::string s);
bool contains(const std::string& s, const char* n);
bool endsWith(const std::string& s, const char* n);
bool idLikeParam(const std::string& name);
bool otherPlatform(const std::string& type);
bool unlockingName(const std::string& method, const std::string& type, std::string& reason);
void put32(std::vector<u8>& v, u32 x);
void ipsRecord(std::vector<u8>& ips, u64 addr, const std::vector<u8>& data);
bool mkdirs(const std::string& path);
bool writeFile(const std::string& path, const void* data, size_t n);
bool identChar(char c);
std::string cstrAt(const Image& img, u64 at, size_t max);
bool readsX1(const Image& img, u64 code);

// ---- hook_caves.cpp
u32 branchTo(u64 from, u64 to, u32 op);
u32 adrpTo(u64 from, u64 target, u32 rd);
s64 signExtend(u64 v, u32 bits);
u64 condTarget(u32 i, u64 from);
bool ramCheck(Result& r, u64 mapped, u64 nbits, bool by_name);
RamPlan planRam(u64 bss_end, u64 mapped, bool by_name, u64 nbits);
std::vector<Region> codeRegions(const Image& img, const std::vector<GmFunc>& table, u64 need, std::vector<std::string>& log,
                                const std::map<u64, SpareName>* names = nullptr);
bool buildId(const Image& img, Result& r);

// ---- hook_unreal.cpp
void unrealReflection(const Image& img, std::vector<UeEnum>& enums, std::vector<UeFunction>& functions);
std::string ueEnumParam(const Image& img, const Relocs& rel, const std::string& name, const std::string& enum_name);
std::vector<UeEnum> ueAchievementEnums(const std::vector<UeEnum>& enums, std::vector<std::string>& log);
u64 thunkTarget(const Image& img, u64 thunk, u32& reg);
u64 ueNameBlocks(const Image& img, std::vector<std::string>& log);
u64 thunkFinalCall(const Image& img, u64 thunk);
std::vector<Target> ueRangeSites(const Image& img, const std::string& enum_name, s64 max_value,
                                        std::vector<std::string>& log);

// ---- hook_gamemaker.cpp
std::vector<GmFunc> gmTable(const Image& img);

// ---- hook_events.cpp
u64 unityCodeOf(const Image& img, const il2cpp::Metadata& md, const il2cpp::MethodDef& m, std::string& reason);
bool spareRoom(const Image& img, const std::vector<u8>& metadata, u64 need, u64& lo, u64& hi, u64& dead,
                      std::vector<std::string>& log);

// ---- hook_native.cpp
std::map<u64, std::string> managedMethodNames(const Image& img);

// ---- hook_level5.cpp
void verifyLevel5(const Image& img, const Result& r, std::vector<std::string>& problems);

// Puts each hook's cave in the regions (in order) and writes the IPS: entry branch + cave, dead entries as ret.
// code(i, cave, report) gives hook i's cave code. Hooks that don't fit are dropped (fit tells how many did).
// reports: first with the direct report (reportCode at the first region's start), kept only when every hook the
// plain caves fit still fits.
template <typename CodeOf>
bool placeHooks(Result& r, std::vector<Target>& targets, const std::vector<Region>& regions, CodeOf code, size_t& fit,
                bool reports = true) {
    const size_t hooks_before = r.hooks.size();
    auto place = [&](u64 report) {
        const char magic[] = "IPS32";
        r.ips.assign(magic, magic + 5);
        r.hooks.resize(hooks_before);
        for (const Region& g : regions) {
            if (!g.dead) continue;
            std::vector<u8> ret;
            put32(ret, 0xD65F03C0u);
            ipsRecord(r.ips, g.dead, ret);
        }
        size_t region = 0;
        u64 next = regions.empty() ? 0 : regions[0].lo;
        if (report) {
            if (regions.empty() || regions[0].lo + kReportSize > regions[0].hi) return static_cast<size_t>(0);
            std::vector<u8> bytes;
            for (u32 w : reportCode(report, r.build_id)) put32(bytes, w);
            ipsRecord(r.ips, report, bytes);
            next += kReportSize;
        }
        size_t n = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
            Target& t = targets[i];
            std::vector<u32> c = code(i, next, report);
            while (region < regions.size() && next + c.size() * 4 > regions[region].hi) {
                if (++region < regions.size()) next = regions[region].lo;
                c = code(i, next, report);
            }
            if (region >= regions.size()) break;
            t.cave = next;
            next += c.size() * 4;
            std::vector<u8> bytes;
            for (u32 w : c) put32(bytes, w);
            ipsRecord(r.ips, t.cave, bytes);
            std::vector<u8> branch;
            put32(branch, 0x14000000u | (static_cast<u32>((static_cast<s64>(t.cave) - static_cast<s64>(t.address)) / 4) & 0x3FFFFFFu));
            ipsRecord(r.ips, t.address, branch);
            r.hooks.push_back(t);
            ++n;
        }
        const char eof[] = "EEOF";
        r.ips.insert(r.ips.end(), eof, eof + 4);
        return n;
    };
    fit = place(0);
    if (reports && directReport() && fit && r.build_id.size() >= 16 && !regions.empty()) {
        const std::vector<u8> plain_ips = r.ips;
        const std::vector<Target> plain_hooks = r.hooks, plain_targets = targets;
        if (place(regions[0].lo) >= fit) {
            r.log.push_back("direct report: routine at " + hexOf(regions[0].lo) + " (TrophyNX's tnx:hook port; the bits stay)");
        } else {
            r.ips = plain_ips;
            r.hooks = plain_hooks;
            targets = plain_targets;
        }
    }
    return fit > 0;
}

} // namespace hook
