// See include/popup_cache.h.
#include "popup_cache.h"
#include "jingle.h"
#include "stb_image.h"   // declarations only: the app (render.cpp) and the module (popup.cpp) compile it
#include <vector>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

static const char ICON_MAGIC[4] = {'T', 'N', 'X', 'I'}, SOUND_MAGIC[4] = {'T', 'N', 'X', 'S'};
static const int MAX_SIDE = 1024;

std::string popupIconCachePath(const std::string& dataDir, uint64_t titleId) {
    char b[48];
    snprintf(b, sizeof(b), "/cache/icons/%016llX.rgba", (unsigned long long)titleId);
    return dataDir + b;
}

std::string popupArtCachePath(const std::string& dataDir, uint64_t titleId, const std::string& achId) {
    char b[48];
    snprintf(b, sizeof(b), "/cache/art/%016llX/", (unsigned long long)titleId);
    std::string id;
    for (char c : achId) id += (c == '/' || c == '\\' || c == ':') ? '_' : c;   // an id is a file name here
    return dataDir + b + id + ".rgba";
}

uint32_t popupCacheStamp(uint64_t size, uint64_t mtime) {
    uint64_t h = 1469598103934665603ULL;   // FNV-1a over both
    for (int i = 0; i < 8; i++) { h ^= (size >> (8 * i)) & 0xFF; h *= 1099511628211ULL; }
    for (int i = 0; i < 8; i++) { h ^= (mtime >> (8 * i)) & 0xFF; h *= 1099511628211ULL; }
    return (uint32_t)(h ^ (h >> 32)) | 1;   // never 0: 0 is the stamp of pictures without a source file (icons)
}

static void put32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

void popupCacheMakeParents(const std::string& path) {
    for (size_t i = 1; i < path.size(); i++)
        if (path[i] == '/' && path[i - 1] != ':') mkdir(path.substr(0, i).c_str(), 0777);
}

static bool writeAtomic(const std::string& path, const uint8_t* head, size_t headSize, const void* body, size_t bodySize) {
    popupCacheMakeParents(path);
    const std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(head, 1, headSize, f) == headSize && (bodySize == 0 || fwrite(body, 1, bodySize, f) == bodySize);
    ok = fclose(f) == 0 && ok;
    if (!ok) { remove(tmp.c_str()); return false; }
    remove(path.c_str());
    return rename(tmp.c_str(), path.c_str()) == 0;
}

bool popupCacheRead(const std::string& path, uint32_t stamp, PopupImage& out, int w, int h) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t head[16];
    bool ok = fread(head, 1, 16, f) == 16 && !memcmp(head, ICON_MAGIC, 4) && get32(head + 4) == stamp;
    const uint32_t fw = ok ? get32(head + 8) : 0, fh = ok ? get32(head + 12) : 0;
    ok = ok && fw > 0 && fh > 0 && fw <= MAX_SIDE && fh <= MAX_SIDE && (w <= 0 || (fw == (uint32_t)w && fh == (uint32_t)h));
    if (ok) {
        out.w = (int)fw;
        out.h = (int)fh;
        out.oy = 0;
        out.px.resize((size_t)fw * fh * 4);
        ok = fread(out.px.data(), 1, out.px.size(), f) == out.px.size();
    }
    fclose(f);
    if (!ok) out = PopupImage();
    return ok;
}

bool popupCacheWrite(const std::string& path, uint32_t stamp, const PopupImage& img) {
    if (img.w <= 0 || img.h <= 0 || img.w > MAX_SIDE || img.h > MAX_SIDE || img.px.size() != (size_t)img.w * img.h * 4) return false;
    uint8_t head[16];
    memcpy(head, ICON_MAGIC, 4);
    put32(head + 4, stamp);
    put32(head + 8, (uint32_t)img.w);
    put32(head + 12, (uint32_t)img.h);
    return writeAtomic(path, head, 16, img.px.data(), img.px.size());
}

std::string popupSoundCachePath(const std::string& dataDir, const std::string& name) {
    return dataDir + "/cache/sound/" + name + ".pcm";
}

std::string popupSoundName(const std::string& sound, int tier, int volume) {
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    if (tier < 0) tier = 0;
    if (tier > 3) tier = 3;
    if (sound == "custom") return "custom-" + std::to_string(volume);
    return std::string(sound == "fanfare" ? "fanfare-" : "chime-") + std::to_string(tier) + "-" + std::to_string(volume);
}

bool popupSoundCacheWrite(const std::string& path, uint32_t stamp, const int16_t* pcm, size_t frames) {
    if (!pcm || frames == 0 || frames > 48000 * 30) return false;
    uint8_t head[16];
    memcpy(head, SOUND_MAGIC, 4);
    put32(head + 4, stamp);
    put32(head + 8, (uint32_t)frames);
    put32(head + 12, 0);
    return writeAtomic(path, head, 16, pcm, frames * 4);
}

FILE* popupSoundCacheOpen(const std::string& path, uint32_t stamp, size_t& frames) {
    frames = 0;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    uint8_t head[16];
    struct stat st;
    bool ok = fread(head, 1, 16, f) == 16 && !memcmp(head, SOUND_MAGIC, 4) && get32(head + 4) == stamp &&
              stat(path.c_str(), &st) == 0 && get32(head + 8) > 0 && (uint64_t)st.st_size >= 16 + (uint64_t)get32(head + 8) * 4;
    if (!ok) { fclose(f); return nullptr; }
    frames = get32(head + 8);
    return f;
}

bool popupPrepareIcon(const std::string& dataDir, uint64_t titleId, const uint8_t* jpeg, size_t size, bool overwrite) {
    if (!jpeg || size == 0) return false;
    const std::string path = popupIconCachePath(dataDir, titleId);
    struct stat st;
    if (!overwrite && stat(path.c_str(), &st) == 0) return true;
    int w, h, n;
    uint8_t* px = stbi_load_from_memory(jpeg, (int)size, &w, &h, &n, 4);
    if (!px) return false;
    PopupImage img;
    popupScaleImage(px, w, h, POPUP_ICON_SIDE, POPUP_ICON_SIDE, img);
    stbi_image_free(px);
    return popupCacheWrite(path, 0, img);
}

bool popupPrepareSounds(const std::string& dataDir, const std::string& sound, int volume) {
    if (sound == "off" || volume <= 0) return true;
    if (sound == "custom") {
        const std::string wav = dataDir + "/sounds/unlock.wav";
        struct stat st;
        if (stat(wav.c_str(), &st) != 0) return popupPrepareSounds(dataDir, "chime", volume);   // what the module plays then
        const uint32_t stamp = popupCacheStamp((uint64_t)st.st_size, (uint64_t)st.st_mtime);
        const std::string path = popupSoundCachePath(dataDir, popupSoundName("custom", 0, volume));
        size_t frames = 0;
        if (FILE* f = popupSoundCacheOpen(path, stamp, frames)) { fclose(f); return true; }
        std::vector<uint8_t> data((size_t)st.st_size);
        FILE* f = fopen(wav.c_str(), "rb");
        bool ok = f && fread(data.data(), 1, data.size(), f) == data.size();
        if (f) fclose(f);
        std::vector<int16_t> pcm;
        std::string err;
        if (!ok || !wavDecode(data.data(), data.size(), volume, (size_t)(JINGLE_MAX_SECONDS * JINGLE_RATE), pcm, err)) return false;
        return popupSoundCacheWrite(path, stamp, pcm.data(), pcm.size() / 2);
    }
    const int style = jingleStyleOf(sound);
    bool all = true;
    for (int tier = 0; tier < 4; tier++) {
        const std::string path = popupSoundCachePath(dataDir, popupSoundName(style == JINGLE_FANFARE ? "fanfare" : "chime", tier, volume));
        size_t frames = 0;
        if (FILE* f = popupSoundCacheOpen(path, POPUP_SOUND_BUILTIN_STAMP, frames)) { fclose(f); continue; }
        std::vector<int16_t> pcm(jingleFrames(style, tier) * 2);
        jingleSynth(style, tier, volume, pcm.data());
        all = popupSoundCacheWrite(path, POPUP_SOUND_BUILTIN_STAMP, pcm.data(), pcm.size() / 2) && all;
    }
    return all;
}
