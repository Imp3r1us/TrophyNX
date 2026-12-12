// Unlock sound: see include/sound.h
//
// Played from <data>/cache/sound/<name>.pcm when it exists (written by the app when the popup settings change, or by
// the module the first time a sound plays): the file is streamed through three 16 KB buffers, 48 KB in all, where the
// whole sound used to sit in the heap (a 1.5 s chime: 288 KB, a 3 s custom WAV: 576 KB, plus the WAV file while it
// was decoded). When the file is missing the sound is made in memory as before, played, then written to the cache.
#include "sound.h"
#include "heap.h"
#include "jingle.h"
#include "popup_cache.h"
#include "store.h"
#include <switch.h>
#include <malloc.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>
#include <vector>

static void (*g_log)(const char*, ...) = nullptr;
#define SLOG(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)
void soundSetLog(void (*logFn)(const char*, ...)) { g_log = logFn; }

namespace {
const uint32_t BUILTIN_STAMP = POPUP_SOUND_BUILTIN_STAMP;   // popup_cache.h
const size_t CHUNK = 0x4000;   // streaming: 4096 frames (85 ms) per buffer
const int NBUF = 3;

Thread g_thread;
bool g_running = false;
// whole sound in memory (cache missing)
void* g_buf = nullptr;      // 0x1000-aligned PCM (audout maps it)
size_t g_bufSize = 0, g_dataSize = 0;
std::string g_writeTo;      // cache file to write from g_buf once played
uint32_t g_writeStamp = 0;
// streaming (cache present)
FILE* g_file = nullptr;
size_t g_framesLeft = 0;
void* g_chunks = nullptr;   // NBUF * CHUNK, 0x1000-aligned
AudioOutBuffer g_ob[NBUF];

bool openOutput() {
    Result rc = audoutInitialize();
    if (R_FAILED(rc)) { SLOG("sound: audio output unavailable 0x%X", rc); return false; }
    if (audoutGetSampleRate() != (u32)JINGLE_RATE || audoutGetChannelCount() != 2) {
        SLOG("sound: unexpected output format %u Hz x %u", audoutGetSampleRate(), audoutGetChannelCount());
        audoutExit();
        return false;
    }
    if (R_FAILED(rc = audoutStartAudioOut())) {
        SLOG("sound: start failed 0x%X", rc);
        audoutExit();
        return false;
    }
    return true;
}

void closeOutput() {
    audoutStopAudioOut();
    audoutExit();
}

void play(void*) {
    if (!openOutput()) return;
    AudioOutBuffer ob = {};
    ob.buffer = g_buf;
    ob.buffer_size = g_bufSize;
    ob.data_size = g_dataSize;
    AudioOutBuffer* released = nullptr;
    Result rc = audoutPlayBuffer(&ob, &released);   // appends and waits until played
    if (R_FAILED(rc)) SLOG("sound: play failed 0x%X", rc);
    closeOutput();
}

// Fills buffer i with the next piece of the file and queues it. False at the end of the sound (or on a read error).
bool queueChunk(int i) {
    size_t want = g_framesLeft * 4 < CHUNK ? g_framesLeft * 4 : CHUNK;
    if (!want || !g_file) return false;
    uint8_t* b = (uint8_t*)g_chunks + (size_t)i * CHUNK;
    size_t got = fread(b, 1, want, g_file) & ~(size_t)3;
    if (!got) { g_framesLeft = 0; return false; }
    g_framesLeft -= got / 4;
    g_ob[i] = AudioOutBuffer();
    g_ob[i].buffer = b;
    g_ob[i].buffer_size = CHUNK;
    g_ob[i].data_size = got;
    return R_SUCCEEDED(audoutAppendAudioOutBuffer(&g_ob[i]));
}

void playStream(void*) {
    if (!openOutput()) return;
    int inFlight = 0;
    for (int i = 0; i < NBUF; i++) if (queueChunk(i)) inFlight++;
    while (inFlight > 0) {
        AudioOutBuffer* released = nullptr;
        u32 count = 0;
        Result rc = audoutWaitPlayFinish(&released, &count, 1000000000ULL);   // 1 s: a buffer lasts 85 ms
        if (R_FAILED(rc)) { SLOG("sound: stream stopped 0x%X", rc); break; }
        if (!count || !released) continue;
        inFlight--;
        for (int i = 0; i < NBUF; i++)
            if (released == &g_ob[i] && queueChunk(i)) inFlight++;
    }
    closeOutput();
}

bool allocate(size_t dataBytes, size_t reserve, const char* what) {
    size_t size = (dataBytes + 0xFFF) & ~(size_t)0xFFF;
    if (heapFree() < size + reserve + 64 * 1024) {
        SLOG("sound: %s skipped, %u KB free in the heap", what, (unsigned)(heapFree() >> 10));
        return false;
    }
    g_buf = memalign(0x1000, size);
    if (!g_buf) { SLOG("sound: %s skipped, out of memory", what); return false; }
    memset(g_buf, 0, size);
    g_bufSize = size;
    g_dataSize = dataBytes;
    return true;
}

bool startThread(ThreadFunc fn) {
    // priority 45: just under the popup thread (44), core 3 like the rest of the module
    Result rc = threadCreate(&g_thread, fn, nullptr, nullptr, 0x4000, 45, -2);
    if (R_SUCCEEDED(rc) && R_FAILED(rc = threadStart(&g_thread))) threadClose(&g_thread);
    if (R_FAILED(rc)) {
        SLOG("sound: thread failed 0x%X", rc);
        return false;
    }
    g_running = true;
    return true;
}
}  // namespace

void soundJoin() {
    if (g_running) {
        threadWaitForExit(&g_thread);
        threadClose(&g_thread);
        g_running = false;
    }
    if (g_buf && !g_writeTo.empty()) {   // made in memory: next time it is streamed from the SD card
        if (popupSoundCacheWrite(g_writeTo, g_writeStamp, (const int16_t*)g_buf, g_dataSize / 4))
            SLOG("sound: cached %s", g_writeTo.c_str());
    }
    g_writeTo.clear();
    free(g_buf);
    g_buf = nullptr;
    g_bufSize = g_dataSize = 0;
    if (g_file) { fclose(g_file); g_file = nullptr; }
    free(g_chunks);
    g_chunks = nullptr;
    g_framesLeft = 0;
}

bool soundStart(const std::string& sound, int volume, int tier, size_t reserve) {
    soundJoin();
    if (sound == "off" || volume <= 0) return false;
    const std::string wavPath = dataDir() + "/sounds/unlock.wav";
    struct stat wst;
    const bool custom = sound == "custom" && stat(wavPath.c_str(), &wst) == 0;
    if (sound == "custom" && !custom) SLOG("sound: %s not found, playing the chime", wavPath.c_str());
    const std::string name = popupSoundName(custom ? "custom" : sound == "fanfare" ? "fanfare" : "chime", tier, volume);
    const uint32_t stamp = custom ? popupCacheStamp((uint64_t)wst.st_size, (uint64_t)wst.st_mtime) : BUILTIN_STAMP;
    const std::string cache = popupSoundCachePath(dataDir(), name);

    // 1) streamed from the cache
    size_t frames = 0;
    g_file = popupSoundCacheOpen(cache, stamp, frames);
    if (g_file) {
        setvbuf(g_file, nullptr, _IONBF, 0);   // whole 16 KB reads: no stdio buffer on top
        g_chunks = memalign(0x1000, NBUF * CHUNK);
        if (g_chunks) {
            g_framesLeft = frames;
            if (startThread(playStream)) return true;
        } else SLOG("sound: no memory for the stream buffers");
        soundJoin();
        return false;
    }

    // 2) made in memory, written to the cache afterwards
    bool ready = false;
    if (custom) {
        const size_t maxFrames = (size_t)(JINGLE_MAX_SECONDS * JINGLE_RATE);
        if ((size_t)wst.st_size > 4 * 1024 * 1024 || heapFree() < (size_t)wst.st_size + maxFrames * 4 + reserve + 128 * 1024)
            SLOG("sound: %s too big for the heap (%u KB), playing the chime", wavPath.c_str(), (unsigned)(wst.st_size >> 10));
        else {
            std::vector<uint8_t> file((size_t)wst.st_size);
            FILE* f = fopen(wavPath.c_str(), "rb");
            size_t got = f ? fread(file.data(), 1, file.size(), f) : 0;
            if (f) fclose(f);
            std::vector<int16_t> pcm;
            std::string err;
            if (got != file.size() || !wavDecode(file.data(), file.size(), volume, maxFrames, pcm, err))
                SLOG("sound: %s: %s, playing the chime", wavPath.c_str(), err.empty() ? "read error" : err.c_str());
            else {
                std::vector<uint8_t>().swap(file);   // free the file before the aligned copy
                if (allocate(pcm.size() * 2, reserve, "custom sound")) {
                    memcpy(g_buf, pcm.data(), pcm.size() * 2);
                    ready = true;
                    g_writeTo = cache;
                    g_writeStamp = stamp;
                }
            }
        }
    }
    if (!ready) {
        const int style = jingleStyleOf(sound);   // "custom" that failed -> the chime
        size_t n = jingleFrames(style, tier);
        if (!allocate(n * 4, reserve, style == JINGLE_FANFARE ? "fanfare" : "chime")) return false;
        jingleSynth(style, tier, volume, (int16_t*)g_buf);
        g_writeTo = popupSoundCachePath(dataDir(), popupSoundName(style == JINGLE_FANFARE ? "fanfare" : "chime", tier, volume));
        g_writeStamp = BUILTIN_STAMP;
    }
    if (!startThread(play)) {
        g_writeTo.clear();
        soundJoin();
        return false;
    }
    return true;
}
