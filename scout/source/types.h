#pragma once

// libnx integer types on the console; plain typedefs on a PC, so the NSO parser, the scanner and the
// analyzer can be built and tested there (tests/host_test.cpp).
#ifdef __SWITCH__
#include <switch.h>
#else
#include <cstdint>
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t  s32;
typedef int64_t  s64;
typedef u32 Result;   // Atmosphere's cheat service (dmnt.h): a fake one in the tests and the PC build
#define R_SUCCEEDED(rc) ((rc) == 0)
#define R_FAILED(rc) ((rc) != 0)
#endif
