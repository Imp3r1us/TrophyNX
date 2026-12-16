/// @file inflate.h
/// Raw DEFLATE decoder (after Mark Adler's puff.c), self-contained (no zlib): used by inflateRaw (inflate.cpp) and,
/// directly, by the THEATRHYTHM reader, which inflates into one allocation sized up front (live module memory).
#pragma once
#include "internal.h"

namespace savefmt {

const uint16_t INF_LBASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t INF_LEXT[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t INF_DBASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t INF_DEXT[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
const uint8_t INF_ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

struct Huff { uint16_t count[16]; uint16_t sym[320]; };

/// Output in a malloc'ed buffer: running out of memory (live module heap) is an error, never an abort.
struct Inflater {
    const uint8_t* src; size_t len, pos = 0;
    uint32_t bitbuf = 0; int bitcnt = 0;
    uint8_t* ob = nullptr; size_t on = 0, ocap = 0, maxOut;
    std::string err;
    Inflater(const uint8_t* s, size_t l, size_t m, size_t initial) : src(s), len(l), maxOut(m) {
        ocap = std::min(maxOut, std::max<size_t>(initial, 1024));
        ob = (uint8_t*)malloc(ocap);
        if (!ob) ocap = 0;
    }
    ~Inflater() { free(ob); }
    uint8_t* release() { uint8_t* b = ob; ob = nullptr; return b; }
    bool fail(const char* m) { if (err.empty()) err = std::string("DEFLATE: ") + m; return false; }
    bool bits(int k, int& v) {
        while (bitcnt < k) { if (pos >= len) return fail("unexpected end"); bitbuf |= (uint32_t)src[pos++] << bitcnt; bitcnt += 8; }
        v = (int)(bitbuf & ((1u << k) - 1)); bitbuf >>= k; bitcnt -= k; return true;
    }
    bool put(uint8_t b) {
        if (on == ocap) {
            if (on >= maxOut) return fail("output too large");
            size_t nc = std::min(maxOut, std::max<size_t>(ocap * 2, 1024));
            uint8_t* nb = (uint8_t*)realloc(ob, nc);
            if (!nb) return fail("out of memory");
            ob = nb; ocap = nc;
        }
        ob[on++] = b;
        return true;
    }
    bool build(Huff& h, const uint8_t* lens, int n) {
        uint16_t offs[16] = {0};
        memset(h.count, 0, sizeof h.count);
        for (int s = 0; s < n; s++) h.count[lens[s]]++;
        int left = 1;
        for (int l = 1; l < 16; l++) { left = left * 2 - h.count[l]; if (left < 0) return fail("bad code lengths"); }
        for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h.count[l];
        for (int s = 0; s < n; s++) if (lens[s]) h.sym[offs[lens[s]]++] = (uint16_t)s;
        return true;
    }
    bool decode(const Huff& h, int& sym) {
        int code = 0, first = 0, index = 0, b;
        for (int l = 1; l < 16; l++) {
            if (!bits(1, b)) return false;
            code |= b;
            int c = h.count[l];
            if (code - c < first) { sym = h.sym[index + code - first]; return true; }
            index += c; first = (first + c) << 1; code <<= 1;
        }
        return fail("bad code");
    }
    bool codes(const Huff& lc, const Huff& dc) {
        for (;;) {
            int s, e, d;
            if (!decode(lc, s)) return false;
            if (s < 256) { if (!put((uint8_t)s)) return false; continue; }
            if (s == 256) return true;
            s -= 257;
            if (s >= 29) return fail("bad length code");
            if (!bits(INF_LEXT[s], e)) return false;
            int n = INF_LBASE[s] + e;
            if (!decode(dc, d)) return false;
            if (d >= 30) return fail("bad distance code");
            if (!bits(INF_DEXT[d], e)) return false;
            size_t dist = (size_t)INF_DBASE[d] + e;
            if (dist > on) return fail("distance too far back");
            while (n--) if (!put(ob[on - dist])) return false;
        }
    }
    bool run() {
        Huff fl, fd;
        bool fixedReady = false;
        for (;;) {
            int last, type;
            if (!bits(1, last) || !bits(2, type)) return false;
            if (type == 0) {
                bitbuf = 0; bitcnt = 0;
                if (len - pos < 4) return fail("unexpected end");
                unsigned n = src[pos] | src[pos + 1] << 8, nn = src[pos + 2] | src[pos + 3] << 8;
                pos += 4;
                if (n != (~nn & 0xffff)) return fail("bad stored block");
                if (len - pos < n) return fail("unexpected end");
                for (unsigned i = 0; i < n; i++) if (!put(src[pos++])) return false;
            } else if (type == 1) {
                if (!fixedReady) {
                    uint8_t l[288], dl[30];
                    for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                    for (int i = 0; i < 30; i++) dl[i] = 5;
                    if (!build(fl, l, 288) || !build(fd, dl, 30)) return false;
                    fixedReady = true;
                }
                if (!codes(fl, fd)) return false;
            } else if (type == 2) {
                int nlen, ndist, ncode, v;
                if (!bits(5, nlen) || !bits(5, ndist) || !bits(4, ncode)) return false;
                nlen += 257; ndist += 1; ncode += 4;
                if (nlen > 286 || ndist > 30) return fail("bad counts");
                uint8_t cl[19] = {0}, lens[316] = {0};
                for (int i = 0; i < ncode; i++) { if (!bits(3, v)) return false; cl[INF_ORDER[i]] = (uint8_t)v; }
                Huff ch, lc, dc;
                if (!build(ch, cl, 19)) return false;
                for (int i = 0; i < nlen + ndist;) {
                    int s;
                    if (!decode(ch, s)) return false;
                    if (s < 16) { lens[i++] = (uint8_t)s; continue; }
                    int l = 0, rep;
                    if (s == 16) { if (!i) return fail("repeat without length"); l = lens[i - 1]; if (!bits(2, rep)) return false; rep += 3; }
                    else if (s == 17) { if (!bits(3, rep)) return false; rep += 3; }
                    else { if (!bits(7, rep)) return false; rep += 11; }
                    if (i + rep > nlen + ndist) return fail("too many lengths");
                    while (rep--) lens[i++] = (uint8_t)l;
                }
                if (!lens[256]) return fail("no end-of-block code");
                if (!build(lc, lens, nlen) || !build(dc, lens + nlen, ndist)) return false;
                if (!codes(lc, dc)) return false;
            } else return fail("bad block type");
            if (last) return true;
        }
    }
};

}  // namespace savefmt
