/// @file
/// CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320: the zlib / PNG / Ethernet one). One implementation for the
/// app, the live module and the tests: Breath of the Wild names its save flags by the CRC-32 of the flag name
/// (`crc32str` in achievements.h, the module's flag scanner) and save captures record the CRC-32 of each copied file.
///
/// The table is built at compile time, so it costs 1 KB of read-only data and no start-up work in the live module.
#pragma once
#include <cstddef>
#include <cstdint>

namespace crc32detail {
struct Table {
    uint32_t v[256];
    constexpr Table() : v{} {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            v[n] = c;
        }
    }
};
inline constexpr Table kTable{};
}  // namespace crc32detail

/// Initial register value; a finished CRC is `register ^ kCrc32Init`.
constexpr uint32_t kCrc32Init = 0xFFFFFFFFu;

/// Feeds `n` bytes into a running CRC register (start from kCrc32Init, finish with `^ kCrc32Init`). For data read in
/// pieces, e.g. a file copied block by block.
inline uint32_t crc32Update(uint32_t reg, const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; i++) reg = (reg >> 8) ^ crc32detail::kTable.v[(reg ^ p[i]) & 0xFF];
    return reg;
}

/// CRC-32 of a whole buffer. crc32("123456789", 9) == 0xCBF43926.
inline uint32_t crc32(const void* data, size_t n) { return crc32Update(kCrc32Init, data, n) ^ kCrc32Init; }
