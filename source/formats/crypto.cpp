// TrophyNX save readers: SHA-1, PBKDF2-HMAC-SHA1 and AES-128 decryption (THEATRHYTHM, Easy Save 3, AES-ECB saves).
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// Mirror of parseMsgpack / inflateRawSync / sha1 / aes128CbcDecrypt / parseTheatrhythm in tools/savelab/formats.js.
// Self-contained (no zlib / mbedtls): the same file is built into the app, the live module and the host tests.
namespace {

// ---- SHA-1, HMAC, PBKDF2 (one 20-byte block)
struct Sha1 {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t buf[64];
    size_t n = 0;
    uint64_t total = 0;
    static uint32_t rol(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
    void block(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                       : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
            uint32_t t = rol(a, 5) + f + e + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    void update(const uint8_t* p, size_t len) {
        total += len;
        while (len) {
            size_t k = std::min(len, (size_t)64 - n);
            memcpy(buf + n, p, k);
            n += k; p += k; len -= k;
            if (n == 64) { block(buf); n = 0; }
        }
    }
    void final(uint8_t out[20]) {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80, zero = 0;
        update(&pad, 1);
        while (n != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(len, 8);
        for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
    }
};

}  // namespace

namespace savefmt {

// The inner/outer HMAC states are computed once: 2 SHA-1 blocks per iteration (the password search runs
// thousands of these on the console).
void pbkdf2Sha1(const std::string& pw, const uint8_t* salt, size_t slen, int iter, uint8_t* out, size_t dkLen) {
    uint8_t k[64] = {0}, hk[20];
    const uint8_t* key = (const uint8_t*)pw.data();
    size_t klen = pw.size();
    if (klen > 64) { Sha1 s; s.update(key, klen); s.final(hk); key = hk; klen = 20; }
    memcpy(k, key, klen);
    uint8_t ip[64], op[64];
    for (int i = 0; i < 64; i++) { ip[i] = k[i] ^ 0x36; op[i] = k[i] ^ 0x5c; }
    Sha1 ictx, octx;
    ictx.update(ip, 64);
    octx.update(op, 64);
    auto hmac = [&](const uint8_t* msg, size_t mlen, uint8_t res[20]) {
        uint8_t inner[20];
        Sha1 a = ictx; a.update(msg, mlen); a.final(inner);
        Sha1 b = octx; b.update(inner, 20); b.final(res);
    };
    std::vector<uint8_t> s(salt, salt + slen);
    s.insert(s.end(), {0, 0, 0, 1});
    uint8_t u[20], t[20];
    hmac(s.data(), s.size(), u);
    memcpy(t, u, 20);
    for (int i = 1; i < iter; i++) {
        uint8_t v[20];
        hmac(u, 20, v);
        memcpy(u, v, 20);
        for (int j = 0; j < 20; j++) t[j] ^= u[j];
    }
    memcpy(out, t, std::min<size_t>(dkLen, 20));
}

// ---- AES-128 decryption (CBC)
const AesTables& aesTables() { static AesTables t; return t; }

void aes128CbcDecrypt(const uint8_t key[16], const uint8_t iv[16], const uint8_t* in, size_t len, uint8_t* out) {
    const AesTables& T = aesTables();
    uint8_t rk[176];
    memcpy(rk, key, 16);
    uint8_t rcon = 1;
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 16 == 0) {
            uint8_t t0 = t[0];
            t[0] = T.sbox[t[1]] ^ rcon; t[1] = T.sbox[t[2]]; t[2] = T.sbox[t[3]]; t[3] = T.sbox[t0];
            rcon = AesTables::xt(rcon);
        }
        for (int j = 0; j < 4; j++) rk[i + j] = rk[i - 16 + j] ^ t[j];
    }
    uint8_t s[16], u[16];
    for (size_t off = 0; off + 16 <= len; off += 16) {
        for (int i = 0; i < 16; i++) s[i] = in[off + i] ^ rk[160 + i];
        for (int r = 9; r >= 0; r--) {
            for (int c = 0; c < 4; c++) for (int w = 0; w < 4; w++) u[w + 4 * c] = T.inv[s[w + 4 * ((c - w + 4) % 4)]];
            for (int i = 0; i < 16; i++) u[i] ^= rk[r * 16 + i];
            if (r) for (int c = 0; c < 4; c++) {
                uint8_t a0 = u[4 * c], a1 = u[4 * c + 1], a2 = u[4 * c + 2], a3 = u[4 * c + 3];
                s[4 * c] = T.m14[a0] ^ T.m11[a1] ^ T.m13[a2] ^ T.m9[a3];
                s[4 * c + 1] = T.m9[a0] ^ T.m14[a1] ^ T.m11[a2] ^ T.m13[a3];
                s[4 * c + 2] = T.m13[a0] ^ T.m9[a1] ^ T.m14[a2] ^ T.m11[a3];
                s[4 * c + 3] = T.m11[a0] ^ T.m13[a1] ^ T.m9[a2] ^ T.m14[a3];
            } else memcpy(s, u, 16);
        }
        const uint8_t* prev = off ? in + off - 16 : iv;
        for (int i = 0; i < 16; i++) out[off + i] = s[i] ^ prev[i];
    }
}

}  // namespace savefmt
