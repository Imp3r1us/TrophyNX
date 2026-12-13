// Host test for the popup cache (include/popup_cache.h): pictures and sounds the app prepares for the live module.
// g++ -std=gnu++17 -Iinclude host/test/test_popup_cache.cpp source/popup_cache.cpp source/jingle.cpp -DPOPUP_DRAW_STB_IMPL source/popup_draw.cpp \
//     -o /tmp/test_popup_cache && /tmp/test_popup_cache
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "jingle.h"
#include "popup_cache.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>

static std::vector<uint8_t> readAll(const std::string& p) {
    std::vector<uint8_t> d;
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return d;
    fseek(f, 0, SEEK_END); d.resize(ftell(f)); fseek(f, 0, SEEK_SET);
    if (fread(d.data(), 1, d.size(), f) != d.size()) d.clear();
    fclose(f);
    return d;
}

int main() {
    char tmpl[] = "/tmp/popup_cache_XXXXXX";
    const std::string dir = mkdtemp(tmpl);

    // pictures: round trip, stamps, sizes, damaged files
    PopupImage img;
    img.w = 3; img.h = 2;
    img.px = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
    const std::string p = popupArtCachePath(dir, 0x0100ABCD00000000ULL, "a/b:c");
    assert(p == dir + "/cache/art/0100ABCD00000000/a_b_c.rgba");
    const uint32_t stamp = popupCacheStamp(1234, 5678);
    assert(stamp != 0 && stamp != popupCacheStamp(1234, 5679) && stamp != popupCacheStamp(1235, 5678));
    assert(popupCacheWrite(p, stamp, img));
    PopupImage back;
    assert(popupCacheRead(p, stamp, back) && back.w == 3 && back.h == 2 && back.px == img.px);
    assert(popupCacheRead(p, stamp, back, 3, 2));
    assert(!popupCacheRead(p, stamp, back, 99, 99) && back.w == 0);   // wrong size
    assert(!popupCacheRead(p, stamp + 1, back));                        // stale
    assert(!popupCacheRead(p + "x", stamp, back));                      // missing
    {   // cut short
        std::vector<uint8_t> d = readAll(p);
        FILE* f = fopen(p.c_str(), "wb");
        fwrite(d.data(), 1, d.size() - 1, f);
        fclose(f);
        assert(!popupCacheRead(p, stamp, back));
    }
    PopupImage bad;
    bad.w = 2; bad.h = 2;
    assert(!popupCacheWrite(p, stamp, bad));   // pixels missing

    // the game icon from a JPEG (the app's own icon stands in for a game's)
    std::vector<uint8_t> jpeg = readAll("icon.jpg");
    if (!jpeg.empty()) {
        assert(popupPrepareIcon(dir, 0x01007EF00011E000ULL, jpeg.data(), jpeg.size()));
        PopupImage icon;
        assert(popupCacheRead(popupIconCachePath(dir, 0x01007EF00011E000ULL), 0, icon, POPUP_ICON_SIDE, POPUP_ICON_SIDE));
        struct stat st;
        stat(popupIconCachePath(dir, 0x01007EF00011E000ULL).c_str(), &st);
        assert(st.st_size == 16 + POPUP_ICON_SIDE * POPUP_ICON_SIDE * 4);
        printf("icon cache: %lld bytes\n", (long long)st.st_size);
    } else printf("icon.jpg not found (run from the repo root): icon decode skipped\n");
    assert(!popupPrepareIcon(dir, 1, (const uint8_t*)"nope", 4));

    // sounds: names, the four tiers, same samples as the synthesizer, streaming header
    assert(popupSoundName("fanfare", 2, 70) == "fanfare-2-70" && popupSoundName("chime", 9, 150) == "chime-3-100");
    assert(popupSoundName("custom", 1, 50) == "custom-50" && popupSoundName("whatever", 0, 10) == "chime-0-10");
    assert(popupPrepareSounds(dir, "fanfare", 60));
    for (int tier = 0; tier < 4; tier++) {
        size_t frames = 0;
        FILE* f = popupSoundCacheOpen(popupSoundCachePath(dir, popupSoundName("fanfare", tier, 60)), POPUP_SOUND_BUILTIN_STAMP, frames);
        assert(f && frames == jingleFrames(JINGLE_FANFARE, tier));
        std::vector<int16_t> got(frames * 2), want(frames * 2);
        assert(fread(got.data(), 4, frames, f) == frames);
        fclose(f);
        jingleSynth(JINGLE_FANFARE, tier, 60, want.data());
        assert(got == want);
        assert(!popupSoundCacheOpen(popupSoundCachePath(dir, popupSoundName("fanfare", tier, 60)), POPUP_SOUND_BUILTIN_STAMP + 1, frames));
    }
    // custom without a WAV: the chime is prepared (what the module plays then); with one: decoded and stamped
    assert(popupPrepareSounds(dir, "custom", 80));
    size_t frames = 0;
    FILE* f = popupSoundCacheOpen(popupSoundCachePath(dir, "chime-0-80"), POPUP_SOUND_BUILTIN_STAMP, frames);
    assert(f);
    fclose(f);
    {
        mkdir((dir + "/sounds").c_str(), 0777);
        std::vector<uint8_t> wav(44 + 8000 * 2, 0);   // 1 s mono 16-bit 8 kHz
        memcpy(&wav[0], "RIFF", 4); memcpy(&wav[8], "WAVEfmt ", 8);
        wav[16] = 16; wav[20] = 1; wav[22] = 1; wav[24] = 0x40; wav[25] = 0x1F; wav[32] = 2; wav[34] = 16;
        memcpy(&wav[36], "data", 4); wav[40] = 0x80; wav[41] = 0x3E;
        for (int i = 0; i < 8000; i++) { int16_t v = (int16_t)((i % 40) * 800 - 16000); memcpy(&wav[44 + 2 * i], &v, 2); }
        FILE* w = fopen((dir + "/sounds/unlock.wav").c_str(), "wb");
        fwrite(wav.data(), 1, wav.size(), w);
        fclose(w);
        struct stat st;
        stat((dir + "/sounds/unlock.wav").c_str(), &st);
        assert(popupPrepareSounds(dir, "custom", 80));
        f = popupSoundCacheOpen(popupSoundCachePath(dir, "custom-80"), popupCacheStamp(st.st_size, st.st_mtime), frames);
        assert(f && frames == 48000);
        fclose(f);
    }
    printf("ok\n");
    return 0;
}
