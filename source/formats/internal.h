/// @file internal.h
/// Internals shared by the save readers (source/save_formats.cpp and source/formats/*.cpp): not part of the public
/// API (include/save_formats.h). Everything lives in namespace savefmt; each reader file says
/// "using namespace savefmt" and keeps the rest of its code in an anonymous namespace.
#pragma once
#include "save_formats.h"
#include "tree_paths.h"
#include "cJSON.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include "gamefile.h"

namespace savefmt {

const size_t MAX_STR = 1u << 20;

/// Bounds-checked little-endian reader over a buffer or, for the live module, a window over a file.
struct Reader {
    const uint8_t* b;
    size_t n, o = 0;
    bool bad = false;
    std::string err;
    Reader(const uint8_t* d, size_t s) : b(d), n(s) {}
    /// Streaming (live module, small heap): the file is read through `src` in a sliding window; `b` is rebased so that
    /// b[o] works for any absolute offset inside the window. need(k) makes sure [o, o + k) is in it, so the readers
    /// work unchanged on a file of any size (`o` may jump anywhere: a skipped property is just a seek).
    const std::function<bool(uint64_t, void*, size_t)>* src = nullptr;
    std::vector<uint8_t> win;
    size_t winStart = 0, winLen = 0, winMin = 65536;
    void fail(const std::string& e) { if (!bad) { bad = true; err = e; } }
    bool refill(size_t k) {
        size_t want = std::max<size_t>(k, winMin);
        if (want > n - o) want = n - o;
        if (win.capacity() > 262144 && want <= winMin) std::vector<uint8_t>().swap(win);   // a long string once: give it back
        win.resize(want);
        if (!(*src)(o, win.data(), want)) { fail("read error"); return false; }
        winStart = o;
        winLen = want;
        b = (const uint8_t*)((uintptr_t)win.data() - winStart);
        return true;
    }
    bool need(size_t k) {
        if (bad) return false;
        if (k > n - o) { char m[64]; snprintf(m, sizeof m, "unexpected end of file at 0x%zX", o); fail(m); return false; }
        if (src && (o < winStart || o + k > winStart + winLen)) return refill(k);
        return true;
    }
    void skip(size_t k) { if (need(k)) o += k; }
    template <class T> T get() { T v{}; if (need(sizeof v)) { memcpy(&v, b + o, sizeof v); o += sizeof v; } return v; }
    uint8_t u8() { return get<uint8_t>(); }
    int8_t i8() { return get<int8_t>(); }
    uint16_t u16() { return get<uint16_t>(); }
    int16_t i16() { return get<int16_t>(); }
    uint32_t u32() { return get<uint32_t>(); }
    int32_t i32() { return get<int32_t>(); }
    double i64() { return (double)get<int64_t>(); }
    double u64() { return (double)get<uint64_t>(); }
    double f32() { double v = get<float>(); return std::isfinite(v) ? fixed6(v) : NAN; }
    /// Same value as JavaScript's +v.toFixed(6): exact decimal expansion, rounded half away from zero.
    static double fixed6(double v) {
        if (std::fabs(v) >= 1e21) return v;
        char t[400];
        snprintf(t, sizeof t, "%.200f", std::fabs(v));   // exact for any float
        std::string s(t);
        size_t dot = s.find('.');
        std::string digits = s.substr(0, dot) + s.substr(dot + 1, 6);
        if (s[dot + 7] >= '5') {
            int i = (int)digits.size() - 1;
            for (; i >= 0; i--) { if (digits[i] == '9') digits[i] = '0'; else { digits[i]++; break; } }
            if (i < 0) digits = "1" + digits;
        }
        std::string out = digits.substr(0, digits.size() - 6) + "." + digits.substr(digits.size() - 6);
        double r = strtod(out.c_str(), nullptr);
        return v < 0 ? -r : r;
    }
    double f64() { return get<double>(); }
};

/// Every place of a tree kept (no rule paths: the whole tree is built).
inline PathSet fullPathSet() { PathSet p; p.full = true; return p; }

// ---- defined in source/save_formats.cpp
/// Non-finite numbers become null (same as the Save Lab).
cJSON* num(double v);
void putUtf8(std::string& s, uint32_t cp);
/// Decodes our own (valid) UTF-8 back to code points.
std::vector<uint32_t> codepoints(const std::string& s);
std::string hex8(uint32_t v);

// ---- gvas.cpp
std::string cutNul(std::string s);   ///< cut at the first NUL

// ---- odin.cpp (Odin data also comes inside .NET byte[] values: nrbf.cpp)
cJSON* odinTree(const uint8_t* data, size_t size, std::string& error);
cJSON* odinTreePruned(const uint8_t* data, size_t size, std::string& error, const PathTrie& trie, const PathSet& at,
                      size_t memoryBudget);

// ---- deltarune.cpp
int hexDigit(char c);   ///< -1: not a hex digit

// ---- crypto.cpp
void pbkdf2Sha1(const std::string& pw, const uint8_t* salt, size_t slen, int iter, uint8_t* out, size_t dkLen);
/// AES lookup tables (S-box, inverse, MixColumns products), computed once.
struct AesTables {
    uint8_t sbox[256], inv[256], m9[256], m11[256], m13[256], m14[256];
    static uint8_t xt(uint8_t a) { return (uint8_t)((a << 1) ^ (a & 0x80 ? 0x1b : 0)); }
    static uint8_t mul(uint8_t a, uint8_t b) { uint8_t r = 0; while (b) { if (b & 1) r ^= a; a = xt(a); b >>= 1; } return r; }
    AesTables() {
        for (int i = 0; i < 256; i++) {
            uint8_t x = 0;
            if (i) for (int j = 1; j < 256; j++) if (mul((uint8_t)i, (uint8_t)j) == 1) { x = (uint8_t)j; break; }
            uint8_t y = x;
            for (int k = 0; k < 4; k++) { x = (uint8_t)((x << 1) | (x >> 7)); y ^= x; }
            sbox[i] = y ^ 0x63;
        }
        for (int i = 0; i < 256; i++) {
            inv[sbox[i]] = (uint8_t)i;
            m9[i] = mul((uint8_t)i, 9); m11[i] = mul((uint8_t)i, 11); m13[i] = mul((uint8_t)i, 13); m14[i] = mul((uint8_t)i, 14);
        }
    }
};
const AesTables& aesTables();
void aes128CbcDecrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* in, size_t len, uint8_t* out);

// ---- theatrhythm.cpp
void jsKeyOrder(cJSON* obj);   ///< object keys in JavaScript order: integer-like keys first, ascending
ByteReader memoryReader(const uint8_t* d, size_t n);   ///< a ByteReader over a buffer

// ---- rpgmaker.cpp
int lzB64(char c);   ///< base64 digit value, 64 for "=", -1 otherwise

}  // namespace savefmt
