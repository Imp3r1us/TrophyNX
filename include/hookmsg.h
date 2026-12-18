/// @file hookmsg.h
/// The message a TrophyScout unlock hook sends to the live module's "tnx:hook" port (sysmodule/include/hookport.h),
/// read from the IPC buffer. Pure code: shared by the module and the host tests. TrophyScout is optional: without it
/// nothing ever arrives, and anything that isn't this exact message is ignored.
///   word 0  4 (request)           word 1  >= 6 data words | special header (bit 31)
///   word 2  1 (send PID)          words 3-4  PID (written by the kernel)
///   data    'TNXH' (0x48584E54), 1, build ID bytes 0-7 (2 words), main offset of the bit's byte, mask (not 0)
#pragma once
#include <cstdint>
#include <cstring>

namespace hookmsg {

constexpr uint32_t kMagic = 0x48584E54;   // 'TNXH'

struct Report {
    uint64_t pid = 0;
    uint8_t build[8] = {};
    uint32_t offset = 0;
    uint32_t mask = 0;
};

/// w: the IPC buffer (at least 11 words readable). false: not a hook report (the module still answers it).
inline bool parse(const uint32_t* w, Report& out) {
    const uint32_t words = w[1] & 0x3FF;
    if ((w[0] & 0xFFFF) != 4 || !(w[1] & 0x80000000u) || !(w[2] & 1) || words < 6) return false;
    const uint32_t* d = w + 5;   // after the special header and the PID
    if (d[0] != kMagic || d[1] != 1 || d[5] == 0) return false;
    out.pid = (uint64_t)w[3] | ((uint64_t)w[4] << 32);
    std::memcpy(out.build, &d[2], 8);
    out.offset = d[4];
    out.mask = d[5];
    return true;
}

}  // namespace hookmsg
