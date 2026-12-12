// See blocklinear.h.
#include "blocklinear.h"
#include <cstring>

// Inside a GOB, a byte at (x, y) (x < 64, y < 8) is at 16 * i + (x & 15), where the 16-byte unit i swizzles the
// bits of x and y: i = y0 | x4 << 1 | y1 << 2 | y2 << 3 | x5 << 4 (the inverse of libnx's _convertGobTo16Bx2).
static inline uint32_t unitOf(uint32_t x, uint32_t y) {
    return (y & 1) | ((x >> 4) & 1) << 1 | ((y >> 1) & 1) << 2 | ((y >> 2) & 1) << 3 | ((x >> 5) & 1) << 4;
}

void blWriteRow(uint8_t* fb, uint32_t stride, uint32_t y, const uint8_t* row) {
    const uint32_t blockRows = 8u << BL_BLOCK_HEIGHT_LOG2, gobsPerBlock = 1u << BL_BLOCK_HEIGHT_LOG2;
    const uint32_t widthBlocks = stride >> 6;
    const uint32_t blockY = y / blockRows, gobY = (y % blockRows) >> 3, yIn = y & 7;
    uint8_t* blockRow = fb + (size_t)blockY * widthBlocks * gobsPerBlock * 512 + (size_t)gobY * 512;
    for (uint32_t bx = 0; bx < widthBlocks; bx++) {
        uint8_t* gob = blockRow + (size_t)bx * gobsPerBlock * 512;
        const uint8_t* src = row + bx * 64;
        for (uint32_t c = 0; c < 4; c++) memcpy(gob + 16 * unitOf(c * 16, yIn), src + c * 16, 16);
    }
}
