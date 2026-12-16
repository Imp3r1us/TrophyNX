// include/crc32.h: known CRC-32 values, pieces == whole, and the BotW flag hashes the app and the live module look for.
#include "achievements.h"
#include "crc32.h"
#include <cstdio>
#include <cstring>
#include <string>

static int fails = 0;
static void ok(bool c, const char* what) { printf("%s  %s\n", c ? "ok  " : "FAIL", what); if (!c) fails++; }

// Bit-by-bit reference, as the three copies were written before crc32.h.
static uint32_t slow(const std::string& s) {
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char ch : s) { c ^= ch; for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1); }
    return c ^ 0xFFFFFFFFu;
}

int main() {
    ok(crc32("123456789", 9) == 0xCBF43926u, "check value of \"123456789\"");
    ok(crc32("", 0) == 0, "empty input");
    ok(crc32("a", 1) == 0xE8B7BE43u, "\"a\"");
    const std::string flags[] = {"IsGet_Obj_DRStone_Get", "HiddenKorok_Number", "Clear_Dungeon000", "Rupee"};
    for (const auto& f : flags) ok(crc32str(f) == slow(f), ("crc32str == bitwise reference: " + f).c_str());
    std::string big;
    for (int i = 0; i < 100000; i++) big += (char)(i * 31 + 7);
    uint32_t reg = kCrc32Init;
    for (size_t at = 0; at < big.size(); at += 4093) reg = crc32Update(reg, big.data() + at, std::min<size_t>(4093, big.size() - at));
    ok((reg ^ kCrc32Init) == crc32(big.data(), big.size()), "CRC in pieces == CRC of the whole");
    ok(crc32(big.data(), big.size()) == slow(big), "100 KB == bitwise reference");
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails ? 1 : 0;
}
