// Reading main (NSO) into memory, its modules and tables, IPS records and small helpers of every finder.
#include "hook_internal.h"

namespace hook {

constexpr u32 kCaveInstructions = 17;

std::string hexOf(u64 v) {
    char b[24];
    std::snprintf(b, sizeof(b), "0x%llX", static_cast<unsigned long long>(v));
    return b;
}

bool loadImage(const std::string& path, Image& img, std::string& why, bool allow32) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        why = "can't open " + path;
        return false;
    }
    // Header, then one segment at a time: the whole compressed file never sits next to the image (an applet has
    // little memory, and a failed allocation aborts).
    NsoHeader h;
    if (std::fread(&h, sizeof(h), 1, fp) != 1) {
        std::fclose(fp);
        why = "main is too small";
        return false;
    }
    if (std::memcmp(h.magic, "NSO0", 4) != 0) {
        std::fclose(fp);
        why = "main is not an NSO";
        return false;
    }
    std::fseek(fp, 0, SEEK_END);
    const u64 file_size = static_cast<u64>(std::ftell(fp));
    std::memcpy(img.build_id, h.module_id, 32);
    const NsoSegmentHeader* segs[3] = {&h.text, &h.rodata, &h.data};
    const u32 file_sizes[3] = {h.text_file_size, h.rodata_file_size, h.data_file_size};
    img.end = static_cast<u64>(h.data.memory_offset) + h.data.decompressed_size + h.bss_size;
    img.mapped = (img.end + 0xFFF) & ~0xFFFull;
    // Up to the end of .data only: .bss is zeros (rd32 / rd64 read 0 past the end) and can be hundreds of MB.
    img.mem.assign(static_cast<size_t>(static_cast<u64>(h.data.memory_offset) + h.data.decompressed_size), 0);
    for (int i = 0; i < 3; ++i) {
        const NsoSegmentHeader& s = *segs[i];
        const bool lz4 = (h.flags & (1u << i)) != 0;
        if (static_cast<u64>(s.file_offset) + file_sizes[i] > file_size ||
            static_cast<u64>(s.memory_offset) + s.decompressed_size > img.mem.size() ||
            (!lz4 && file_sizes[i] < s.decompressed_size)) {
            std::fclose(fp);
            why = "NSO segment out of range";
            return false;
        }
        u8* dst = &img.mem[s.memory_offset];
        if (std::fseek(fp, static_cast<long>(s.file_offset), SEEK_SET) != 0) {
            std::fclose(fp);
            why = "can't read main";
            return false;
        }
        if (!lz4) {
            if (std::fread(dst, 1, s.decompressed_size, fp) != s.decompressed_size) {
                std::fclose(fp);
                why = "can't read main";
                return false;
            }
            continue;
        }
        std::unique_ptr<u8[]> packed(new (std::nothrow) u8[file_sizes[i] ? file_sizes[i] : 1]);
        if (!packed) {
            std::fclose(fp);
            why = "out of memory";
            return false;
        }
        if (std::fread(packed.get(), 1, file_sizes[i], fp) != file_sizes[i] ||
            !nso::decompressLz4Block(packed.get(), file_sizes[i], dst, s.decompressed_size, why)) {
            std::fclose(fp);
            if (why.empty()) why = "can't read main";
            return false;
        }
    }
    std::fclose(fp);
    img.text_off = h.text.memory_offset;
    img.text_size = h.text.decompressed_size;
    img.ro_off = h.rodata.memory_offset;
    img.ro_size = h.rodata.decompressed_size;
    img.data_off = h.data.memory_offset;
    img.data_size = h.data.decompressed_size;
    img.dynsym = img.ro_off + h.dynsym.offset;
    img.dynsym_size = h.dynsym.size;
    img.dynstr = img.ro_off + h.dynstr.offset;
    img.dynstr_size = h.dynstr.size;

    // MOD0 -> dynamic -> RELA: apply R_AARCH64_RELATIVE so pointers in .data can be followed.
    const u64 mod0 = img.rd32(4);
    if (mod0 + 16 > img.mem.size() || std::memcmp(&img.mem[mod0], "MOD0", 4) != 0) {
        why = "no MOD0 header in main";
        return false;
    }
    const u64 dyn = mod0 + static_cast<s32>(img.rd32(mod0 + 4));
    // The linker's end of .bss: the NSO header rounds bss up to the page, the rest of that page is free.
    const u64 bss_end = mod0 + static_cast<s32>(img.rd32(mod0 + 12));
    if (bss_end > img.data_off && bss_end <= img.mapped) img.end = bss_end;
    // A 32-bit (AArch32) main: its dynamic section holds 8-byte entries (tag, value), so read as 16-byte ones the first
    // tag is DT_NEEDED (1) with the value in its high half (Ni no Kuni: Wrath of the White Witch). The hooks are 64-bit
    // code: say so rather than "no relocations".
    if (dyn + 16 <= img.mem.size() && img.rd32(static_cast<u64>(dyn)) != 0 && img.rd32(static_cast<u64>(dyn)) < 0x40 &&
        img.rd32(static_cast<u64>(dyn) + 4) != 0 && img.rd32(static_cast<u64>(dyn) + 4) < 0x1000000) {
        bool aarch32 = true;
        for (u64 o = dyn; o + 8 <= img.mem.size() && o < dyn + 8 * 64; o += 8) {
            const u32 tag = img.rd32(o);
            if (tag == 0) break;
            if (tag > 0x40 && (tag < 0x60000000u || tag > 0x6fffffffu)) aarch32 = false;
        }
        if (aarch32 && allow32) {   // R_ARM_RELATIVE is REL: the pointers in .data already hold their main offsets
            img.aarch32 = true;
            return true;
        }
        if (aarch32) {
            why = "main is 32-bit ARM code (AArch32): TrophyScout's hooks are 64-bit code, 32-bit games aren't supported yet";
            return false;
        }
    }
    u64 rela = 0, relasz = 0, relaent = 24, relr = 0, relrsz = 0, symtab = 0, strtab = 0, strsz = 0, jmprel = 0, pltrelsz = 0;
    for (u64 o = dyn; o + 16 <= img.mem.size(); o += 16) {
        const u64 tag = img.rd64(o), val = img.rd64(o + 8);
        if (tag == 0) break;
        if (tag == 7) rela = val;
        else if (tag == 8) relasz = val;
        else if (tag == 9) relaent = val;
        else if (tag == 0x24) relr = val;      // DT_RELR (newer SDKs): relative relocations, addend in place
        else if (tag == 0x23) relrsz = val;
        else if (tag == 6) symtab = val;       // DT_SYMTAB / DT_STRTAB / DT_STRSZ: when the NSO header has no extents
        else if (tag == 5) strtab = val;
        else if (tag == 10) strsz = val;
        else if (tag == 0x17) jmprel = val;    // DT_JMPREL / DT_PLTRELSZ: the PLT's GOT slots
        else if (tag == 2) pltrelsz = val;
    }
    if ((img.dynsym_size == 0 || img.dynstr_size == 0) && symtab && strtab > symtab && strtab + strsz <= img.mem.size()) {
        img.dynsym = symtab;
        img.dynsym_size = strtab - symtab;
        img.dynstr = strtab;
        img.dynstr_size = strsz;
    }
    if (relr && relrsz && relr + relrsz <= img.mem.size()) {
        u64 where = 0;
        for (u64 o = relr; o < relr + relrsz; o += 8) {
            const u64 e = img.rd64(o);
            if ((e & 1) == 0) {
                where = e;
                img.relative.emplace_back(where, img.rd64(where));
                where += 8;
            } else {
                for (int i = 0; i < 63; ++i) {
                    if ((e >> (i + 1)) & 1) img.relative.emplace_back(where + i * 8ull, img.rd64(where + i * 8ull));
                }
                where += 63 * 8;
            }
        }
    }
    if ((rela == 0 || relaent != 24 || rela + relasz > img.mem.size()) && img.relative.empty()) {
        why = "no relocations in main";
        return false;
    }
    // Symbol relocations to main's own functions (ABS64, GLOB_DAT, JUMP_SLOT): exported functions are called
    // through the PLT and the GOT even from main itself, so they count as pointers to them.
    auto symbolValue = [&](u64 index) -> u64 {
        const u64 at = img.dynsym + index * 24;
        if (img.dynsym_size == 0 || index * 24 + 24 > img.dynsym_size || at + 24 > img.mem.size()) return 0;
        if (img.rd32(at + 4) >> 16 == 0) return 0;   // st_shndx 0: undefined (another module's)
        return img.rd64(at + 8);
    };
    auto apply = [&](u64 table, u64 size) {
        for (u64 o = table; table && o + 24 <= table + size && o + 24 <= img.mem.size(); o += 24) {
            const u64 slot = img.rd64(o), info = img.rd64(o + 8), addend = img.rd64(o + 16);
            const u32 type = static_cast<u32>(info & 0xFFFFFFFFu);
            if (slot + 8 > img.mem.size()) continue;
            u64 value;
            if (type == 0x403) {
                value = addend;   // RELATIVE
            } else if (type == 0x101 || type == 0x401 || type == 0x402) {
                const u64 sym = symbolValue(info >> 32);
                if (!sym) {
                    const u64 at = img.dynsym + (info >> 32) * 24;
                    if (type != 0x101 && (info >> 32) && (info >> 32) * 24 + 24 <= img.dynsym_size && at + 24 <= img.mem.size() &&
                        img.rd32(at) < img.dynstr_size)
                        img.imports.emplace_back(slot, img.rd32(at));
                    continue;
                }
                value = sym + (type == 0x101 ? addend : 0);
            } else {
                continue;
            }
            std::memcpy(&img.mem[slot], &value, 8);
            img.relative.emplace_back(slot, value);
        }
    };
    apply(rela, relasz);
    if (jmprel && pltrelsz && jmprel + pltrelsz <= img.mem.size()) apply(jmprel, pltrelsz);
    return true;
}

bool findModule(const Image& img, const std::string& image_name, Module& out) {
    const std::string key = image_name + std::string(1, '\0');
    const u8* begin = img.mem.data() + img.ro_off;
    const u8* end = begin + img.ro_size;
    for (const u8* p = begin; (p = std::search(p, end, key.begin(), key.end())) != end; ++p) {
        if (p == begin || p[-1] != 0) continue;
        const u64 addr = static_cast<u64>(p - img.mem.data());
        for (const auto& r : img.relative) {
            if (r.second != addr || (r.first & 7) != 0) continue;
            const u32 count = img.rd32(r.first + 8);
            const u64 ptrs = img.rd64(r.first + 16);
            if (count == 0 || count > 2000000 || ptrs < img.data_off || ptrs + count * 8ull > img.mem.size()) continue;
            out.pointers = ptrs;
            out.count = count;
            return true;
        }
    }
    return false;
}

// v23 - v24.1: Il2CppCodeRegistration {u32 methodPointersCount; Il2CppMethodPointer* methodPointers; ...}, found by
// its count (at least one more than the largest methodIndex: generic methods come after) followed by a pointer
// to that many code pointers. The smallest such table wins.
bool findGlobalTable(const Image& img, u32 needed, Module& out) {
    if (needed == 0) return false;
    out.count = 0;
    for (const auto& rel : img.relative) {
        const u64 slot = rel.first, ptrs = rel.second;
        if (slot < 8) continue;
        const u64 count = img.rd64(slot - 8);
        if (count < needed || count > needed * 2ull || (out.count && count >= out.count) || ptrs < img.ro_off ||
            ptrs + count * 8 > img.mem.size()) {
            continue;
        }
        size_t code = 0, zero = 0;
        const u32 probe = static_cast<u32>(std::min<u64>(count, 64));
        for (u32 k = 0; k < probe; ++k) {
            const u64 p = img.rd64(ptrs + k * 8ull);
            if (p == 0) ++zero;
            else if (p >= img.text_off && p < img.text_off + img.text_size) ++code;
        }
        if (code + zero == probe && code > probe / 2) {
            out.pointers = ptrs;
            out.count = static_cast<u32>(count);
        }
    }
    return out.count != 0;
}

std::string lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return s;
}

bool contains(const std::string& s, const char* n) { return s.find(n) != std::string::npos; }
bool endsWith(const std::string& s, const char* n) {
    const size_t k = std::strlen(n);
    return s.size() >= k && s.compare(s.size() - k, k, n) == 0;
}

// A method that unlocks: Unlock / Award / Trigger / Grant... and not a getter, setter or UI.
// A parameter that holds an achievement's number: trophyId, achievementID, id, index, achievement.
bool idLikeParam(const std::string& name) {
    const std::string l = lower(name);
    return l == "id" || l == "index" || l == "idx" || l == "num" || endsWith(l, "id") || endsWith(l, "index") ||
           endsWith(l, "idx") || analyzer::achievementWord(l);
}

// A class of another platform's backend (SteamAchievements, PS4TrophyManager, XboxLiveAchievements...): usually dead
// code on Switch, but some ports run it with a Switch stub underneath (see `make`).
bool otherPlatform(const std::string& type) {
    const std::string t = lower(type);
    static const char* const kOther[] = {"steam", "xbox", "gdk", "ps3", "ps4", "ps5", "vita", "playstation", "psn", "gog",
                                         "galaxy", "epic", "eos", "origin", "stadia", "uwp", "winplatform", "windows",
                                         "orbis", "prospero", "sony", "scenp"};   // PS4 / PS5 SDK names (sceNpTrophy...)
    for (const char* p : kOther) {
        if (contains(t, p)) return true;
    }
    return false;
}

bool unlockingName(const std::string& method, const std::string& type, std::string& reason) {
    const std::string l = lower(method), t = lower(type);
    if (method.find('<') != std::string::npos) {
        reason = "compiler-generated";
        return false;
    }
    // SetAchievement("ACH_X") is how Steam-style ports unlock; other Set... methods are setters.
    const bool set_ach = l.rfind("setachiev", 0) == 0 || l.rfind("settroph", 0) == 0;
    const char* verbs[] = {"unlock", "award", "trigger", "grant", "give", "complete", "earn", "report", "push", "post",
                           "submit"};
    bool verb = set_ach;
    for (const char* v : verbs) verb |= contains(l, v);
    if (!verb) {
        reason = "name doesn't unlock";
        return false;
    }
    const char* not_prefix[] = {"get", "is", "has", "can", "show", "display", "load", "save", "try", "find", "was"};
    for (const char* p : not_prefix) {
        if (l.rfind(p, 0) == 0) {
            reason = std::string("starts with ") + p;
            return false;
        }
    }
    if (!set_ach && l.rfind("set", 0) == 0) {
        reason = "a setter";
        return false;
    }
    // queries, resets and progress, wherever the word is: AchievementWasAwarded, DebugResetAchievement...
    const char* not_words[] = {"reset", "clear", "debug", "exist", "was", "check", "remove", "revoke", "progress",
                               "query", "cheat", "test", "delete", "erase", "ifachiev"};
    for (const char* w : not_words) {
        if (contains(l, w)) {
            reason = std::string("not an unlock (") + w + ")";
            return false;
        }
    }
    for (size_t at = l.find("lock"); at != std::string::npos; at = l.find("lock", at + 1)) {
        if (at < 2 || l.compare(at - 2, 2, "un") != 0) {
            reason = "locks";
            return false;
        }
    }
    const char* ui[] = {"notification", "popup", "icon", "sprite", "ui.", "widget", "toast", "banner"};
    for (const char* u : ui) {
        if (contains(l, u) || contains(t, u)) {
            reason = "UI";
            return false;
        }
    }
    if (otherPlatform(t)) {
        reason = "other platform's code";
        return false;
    }
    return true;
}

void put32(std::vector<u8>& v, u32 x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<u8>(x >> (8 * i)));
}

void ipsRecord(std::vector<u8>& ips, u64 addr, const std::vector<u8>& data) {
    const u64 off = addr + 0x100;   // IPS offsets for NSOs count the 0x100-byte header
    ips.push_back(static_cast<u8>(off >> 24));
    ips.push_back(static_cast<u8>(off >> 16));
    ips.push_back(static_cast<u8>(off >> 8));
    ips.push_back(static_cast<u8>(off));
    ips.push_back(static_cast<u8>(data.size() >> 8));
    ips.push_back(static_cast<u8>(data.size()));
    ips.insert(ips.end(), data.begin(), data.end());
}

bool mkdirs(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (!cur.empty() && cur.back() != ':') {
                if (mkdir(cur.c_str(), 0777) != 0 && errno != EEXIST) return false;
            }
        }
        if (i < path.size()) cur.push_back(path[i]);
    }
    return true;
}

bool writeFile(const std::string& path, const void* data, size_t n) {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    const bool ok = std::fwrite(data, 1, n, fp) == n;
    return std::fclose(fp) == 0 && ok;
}

bool identChar(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

// The NUL-terminated string at `at` if it's printable and shorter than `max`, else "".
std::string cstrAt(const Image& img, u64 at, size_t max) {
    std::string s;
    for (u64 o = at; o < img.mem.size() && s.size() < max; ++o) {
        const char c = static_cast<char>(img.mem[o]);
        if (c == 0) return s;
        if (c < 0x20 || c > 0x7E) return std::string();
        s += c;
    }
    return std::string();
}

// An exec thunk execFoo(UObject* Context, FFrame& Stack, void* Result) reads Stack (x1) at once; the
// Z_Construct_UFunction_Foo stubs that UHT's name tables also point to (and that a {name, pointer} scan can pair
// with the next name) never do.
bool readsX1(const Image& img, u64 code) {
    for (int k = 0; k < 24; ++k) {
        const u32 w = img.rd32(code + 4ull * k);
        if ((w & 0xFFFFFFE0u) == 0xAA0103E0u) return true;                                     // mov xD, x1
        if ((w & 0x3B000000u) == 0x39000000u && ((w >> 5) & 31) == 1) return true;            // ldr/str [x1, #]
        if ((w & 0x3B200C00u) == 0x38000000u && ((w >> 5) & 31) == 1) return true;            // ldur/stur [x1, #]
        if ((w & 0x7FC00000u) == 0x29400000u && ((w >> 5) & 31) == 1) return true;            // ldp [x1, #]
        if ((w & 0x7FC00000u) == 0x29400000u && ((w >> 5) & 31) == 1) return true;
        if ((w & 31) == 1 && ((w & 0x9F000000u) == 0x90000000u || (w & 0x7F800000u) == 0x52800000u ||
                              (w & 0xFF000000u) == 0x91000000u)) return false;                // x1 set first
        if (w == 0xD65F03C0u || (w & 0xFC000000u) == 0x94000000u) return false;              // ret / bl
    }
    return false;
}

} // namespace hook
