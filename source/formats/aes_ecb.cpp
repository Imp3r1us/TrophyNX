// TrophyNX save readers: AES-ECB wrapped saves ("decrypt": "aes-ecb").
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== AES-ECB wrapped saves ("decrypt": "aes-ecb")
// Mirror of aesEcbDecrypt / aesSaveUnwrap / aesSaveKeyOk / nsoSegments / aesSaveFindKey in tools/savelab/formats.js.
// The whole file is AES-ECB (key of 16, 24 or 32 bytes); after the first `skip` bytes comes the plain save. For Unreal
// games that is a GVAS file, or (headerless) just its property list, for which a GVAS header is made up so the gvas
// reader takes it. The key is a plain string of the game's own code (exefs "main"): aesSaveFindKeyIn looks for it there.
namespace {
struct AesEcbKey { uint8_t rk[240]; int rounds = 0; };

bool aesEcbSetup(const uint8_t* key, size_t kl, AesEcbKey& k) {
    if (kl != 16 && kl != 24 && kl != 32) return false;
    const AesTables& T = aesTables();
    const int nk = (int)(kl / 4), total = 4 * (nk + 7);
    k.rounds = nk + 6;
    memcpy(k.rk, key, kl);
    uint8_t rcon = 1;
    for (int i = nk; i < total; i++) {
        uint8_t t[4];
        memcpy(t, k.rk + 4 * (i - 1), 4);
        if (i % nk == 0) {
            uint8_t t0 = t[0];
            t[0] = T.sbox[t[1]] ^ rcon; t[1] = T.sbox[t[2]]; t[2] = T.sbox[t[3]]; t[3] = T.sbox[t0];
            rcon = AesTables::xt(rcon);
        } else if (nk > 6 && i % nk == 4) {
            for (int j = 0; j < 4; j++) t[j] = T.sbox[t[j]];
        }
        for (int j = 0; j < 4; j++) k.rk[4 * i + j] = k.rk[4 * (i - nk) + j] ^ t[j];
    }
    return true;
}

void aesEcbBlock(const AesEcbKey& k, const uint8_t* in, uint8_t* out) {
    const AesTables& T = aesTables();
    uint8_t s[16], u[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ k.rk[k.rounds * 16 + i];
    for (int r = k.rounds - 1; r >= 0; r--) {
        for (int c = 0; c < 4; c++) for (int w = 0; w < 4; w++) u[w + 4 * c] = T.inv[s[w + 4 * ((c - w + 4) % 4)]];
        for (int i = 0; i < 16; i++) u[i] ^= k.rk[r * 16 + i];
        if (r) for (int c = 0; c < 4; c++) {
            uint8_t a0 = u[4 * c], a1 = u[4 * c + 1], a2 = u[4 * c + 2], a3 = u[4 * c + 3];
            s[4 * c] = T.m14[a0] ^ T.m11[a1] ^ T.m13[a2] ^ T.m9[a3];
            s[4 * c + 1] = T.m9[a0] ^ T.m14[a1] ^ T.m11[a2] ^ T.m13[a3];
            s[4 * c + 2] = T.m13[a0] ^ T.m9[a1] ^ T.m14[a2] ^ T.m11[a3];
            s[4 * c + 3] = T.m11[a0] ^ T.m13[a1] ^ T.m9[a2] ^ T.m14[a3];
        } else memcpy(s, u, 16);
    }
    memcpy(out, s, 16);
}

// `p` = the decrypted bytes from the end of the header: "GVAS", or (headerless) an FString property name.
bool aesSavePlainOk(const uint8_t* p, size_t n, bool headerless) {
    if (n < 32) return false;
    if (!headerless) return memcmp(p, "GVAS", 4) == 0;
    int32_t len;
    memcpy(&len, p, 4);
    if (len < 2 || len > 200) return false;
    for (int i = 0; i < len - 1 && i < 28; i++) if (p[4 + i] < 0x20 || p[4 + i] > 0x7e) return false;
    return len - 1 > 27 || p[4 + len - 1] == 0;
}

// One candidate key against a save: decrypts only the blocks right after the header.
bool aesSaveKeyOkK(const AesEcbKey& k, const uint8_t* save, size_t size, size_t skip, bool headerless) {
    const size_t b0 = skip / 16, end = std::min<size_t>(size, (b0 + 4) * 16);
    if (end < b0 * 16 || end - b0 * 16 < 32 + (skip & 15)) return false;
    uint8_t plain[64];
    const size_t blocks = (end - b0 * 16) / 16;
    for (size_t b = 0; b < blocks; b++) aesEcbBlock(k, save + (b0 + b) * 16, plain + b * 16);
    return aesSavePlainOk(plain + (skip & 15), blocks * 16 - (skip & 15), headerless);
}

// Candidates: runs of printable ASCII of at least 16 characters, their first 32 / 24 / 16 characters as the key.
bool aesFindKeyInSegment(const uint8_t* seg, size_t n, const uint8_t* save, size_t saveSize, size_t skip, bool headerless, std::string& key) {
    auto pr = [](uint8_t c) { return c >= 0x20 && c <= 0x7e; };
    auto tryKey = [&](const uint8_t* k, size_t kl) {
        AesEcbKey ek;
        if (!aesEcbSetup(k, kl, ek) || !aesSaveKeyOkK(ek, save, saveSize, skip, headerless)) return false;
        key.assign((const char*)k, kl);
        return true;
    };
    for (size_t i = 0; i < n;) {
        if (!pr(seg[i])) { i++; continue; }
        size_t j = i;
        while (j < n && pr(seg[j])) j++;
        const size_t len = j - i;
        if ((len >= 32 && tryKey(seg + i, 32)) || (len >= 24 && tryKey(seg + i, 24)) || (len >= 16 && tryKey(seg + i, 16))) return true;
        i = j;
    }
    return false;
}
}  // namespace

bool aesEcbDecrypt(const uint8_t* key, size_t keyLen, const uint8_t* in, size_t len, uint8_t* out) {
    AesEcbKey k;
    if (!aesEcbSetup(key, keyLen, k)) return false;
    size_t off = 0;
    for (; off + 16 <= len; off += 16) aesEcbBlock(k, in + off, out + off);
    if (off < len && out != in) memcpy(out + off, in + off, len - off);   // a partial last block stays as it is
    return true;
}

bool aesSaveKeyOk(const uint8_t* save, size_t size, const std::string& key, size_t skip, bool headerless) {
    AesEcbKey k;
    return aesEcbSetup((const uint8_t*)key.data(), key.size(), k) && aesSaveKeyOkK(k, save, size, skip, headerless);
}

bool aesSaveUnwrap(std::vector<uint8_t>& data, const std::string& key, size_t skip, bool headerless, std::string& error) {
    if (data.size() <= skip) { error = "file too short"; return false; }
    if (!aesEcbDecrypt((const uint8_t*)key.data(), key.size(), data.data(), data.size(), data.data())) {
        error = "AES key must be 16, 24 or 32 bytes";
        return false;
    }
    if (!aesSavePlainOk(data.data() + skip, data.size() - skip, headerless)) { error = "the key does not decrypt this save"; return false; }
    data.erase(data.begin(), data.begin() + skip);
    if (headerless) {   // GVAS header (UE 4.27) in front of the bare property list
        std::vector<uint8_t> h = {'G', 'V', 'A', 'S', 2, 0, 0, 0, 0x0a, 0x02, 0, 0, 4, 0, 27, 0, 0, 0, 0, 0, 0, 0};
        const char* branch = "++UE4+Release-4.27";
        int32_t bl = (int32_t)strlen(branch) + 1;
        h.insert(h.end(), (uint8_t*)&bl, (uint8_t*)&bl + 4);
        h.insert(h.end(), branch, branch + bl);
        const uint8_t cv[8] = {3, 0, 0, 0, 0, 0, 0, 0};   // custom versions: format 3, none
        h.insert(h.end(), cv, cv + 8);
        const uint8_t cls[9] = {5, 0, 0, 0, 'N', 'o', 'n', 'e', 0};
        h.insert(h.end(), cls, cls + 9);
        data.insert(data.begin(), h.begin(), h.end());
    }
    return true;
}

// The key is searched in the rodata and data segments of the game's NSO ("main"), LZ4-compressed on the console.
bool aesSaveFindKeyIn(const ByteReader& main, uint64_t size, const uint8_t* save, size_t saveSize, size_t skip, bool headerless, std::string& key) {
    uint8_t h[0x100];
    if (size < sizeof(h) || !main(0, h, sizeof(h)) || memcmp(h, "NSO0", 4) != 0) return false;
    uint32_t flags;
    memcpy(&flags, h + 0xc, 4);
    for (int i = 1; i < 3; i++) {   // rodata, data (not the code)
        uint32_t off, memSize, csz;
        memcpy(&off, h + 0x10 + i * 16, 4);
        memcpy(&memSize, h + 0x18 + i * 16, 4);
        memcpy(&csz, h + 0x60 + i * 4, 4);
        if ((uint64_t)off + csz > size || memSize > (96u << 20) || csz == 0) continue;
        std::vector<uint8_t> raw(csz), seg;
        if (!main(off, raw.data(), csz)) continue;
        if (flags & (1u << i)) {
            if (!lz4BlockDecompress(raw.data(), raw.size(), seg, memSize)) continue;
        } else seg.swap(raw);
        std::vector<uint8_t>().swap(raw);
        if (aesFindKeyInSegment(seg.data(), seg.size(), save, saveSize, skip, headerless, key)) return true;
    }
    return false;
}
