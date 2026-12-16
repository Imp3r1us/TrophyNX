/// @file blocklinear.h
/// Writing straight into a display buffer in the GPU's block-linear layout (the layout libnx's framebuffer uses:
/// 16Bx2 GOBs of 64 bytes x 8 rows, blocks of 16 GOBs). libnx can instead hand out a plain "linear" buffer and
/// convert it every frame (framebufferMakeLinear), but that buffer is as big as the frame itself: the popup writes
/// its rows here directly and saves it. Portable: tested on PC against libnx's own converter.
#pragma once
#include <cstddef>
#include <cstdint>

/// Block height libnx's framebufferCreate uses (log2 of GOBs per block).
static const uint32_t BL_BLOCK_HEIGHT_LOG2 = 4;

/// Copies one row of `stride` bytes (a multiple of 64: the framebuffer's stride) to row y of the block-linear
/// buffer fb.
void blWriteRow(uint8_t* fb, uint32_t stride, uint32_t y, const uint8_t* row);
