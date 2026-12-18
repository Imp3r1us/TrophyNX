// "tnx:hook": direct reports from TrophyScout's unlock hooks (hookport.h). One thread waits on the port and its
// sessions; each valid message goes into a small queue that the main loop empties once a second.
#include "hookport.h"

#include <cstring>

namespace hookport {

namespace {

constexpr const char* kPortName = "tnx:hook";
constexpr s32 kMaxSessions = 8;
constexpr u32 kMagic = 0x48584E54;   // 'TNXH'
constexpr size_t kQueue = 16;
constexpr size_t kStack = 0x2000;

void (*g_log)(const char*, ...) = nullptr;
Thread g_thread;
Handle g_port = INVALID_HANDLE;
Mutex g_mtx;
Report g_queue[kQueue];
size_t g_head = 0, g_count = 0;
u32 g_dropped = 0;

void push(const Report& r) {
    mutexLock(&g_mtx);
    if (g_count == kQueue) {
        g_dropped++;   // the oldest is kept: the main loop takes them in order
    } else {
        g_queue[(g_head + g_count) % kQueue] = r;
        g_count++;
    }
    mutexUnlock(&g_mtx);
}

// The request in the TLS buffer -> a report. false: not ours (ignored, still answered).
bool parse(Report& out) {
    const u32* w = (const u32*)armGetTls();
    const u32 words = w[1] & 0x3FF;
    if ((w[0] & 0xFFFF) != 4 || !(w[1] & 0x80000000u) || !(w[2] & 1) || words < 6) return false;
    const u32* d = w + 5;   // after the special header and the PID
    if (d[0] != kMagic || d[1] != 1) return false;
    out.pid = (u64)w[3] | ((u64)w[4] << 32);
    std::memcpy(out.build, &d[2], 8);
    out.offset = d[4];
    out.mask = d[5];
    return out.mask != 0;
}

void replyEmpty() {
    u32* w = (u32*)armGetTls();
    w[0] = 0;   // nothing in the reply: the game doesn't read it
    w[1] = 0;
}

void serve(void*) {
    Handle handles[1 + kMaxSessions];
    s32 count = 1;
    handles[0] = g_port;
    Handle reply = INVALID_HANDLE;
    while (true) {
        s32 idx = -1;
        Result rc = svcReplyAndReceive(&idx, handles, count, reply, UINT64_MAX);
        reply = INVALID_HANDLE;
        if (R_FAILED(rc)) {
            // A session closed (the hook closes its own after each report) or the reply's target went away.
            if (idx > 0 && idx < count) {
                svcCloseHandle(handles[idx]);
                handles[idx] = handles[--count];
            } else {
                svcSleepThread(10000000ULL);   // never spin on an unexpected error
            }
            continue;
        }
        if (idx == 0) {
            Handle s;
            if (R_SUCCEEDED(svcAcceptSession(&s, g_port))) {
                if (count < 1 + kMaxSessions) handles[count++] = s;
                else svcCloseHandle(s);
            }
            continue;
        }
        if (idx < 0 || idx >= count) continue;
        Report r;
        if (parse(r)) push(r);
        replyEmpty();
        reply = handles[idx];
    }
}

}  // namespace

bool start(void (*log)(const char*, ...)) {
    g_log = log;
    mutexInit(&g_mtx);
    Result rc = svcManageNamedPort(&g_port, kPortName, kMaxSessions);
    if (R_FAILED(rc)) {
        if (g_log) g_log("hook port: %s not created (0x%X): hooks report through memory only", kPortName, rc);
        return false;
    }
    // priority 48: just above the main loop (49), always waiting on the port
    rc = threadCreate(&g_thread, serve, nullptr, nullptr, kStack, 48, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&g_thread);
    if (R_FAILED(rc)) {
        if (g_log) g_log("hook port: thread start failed 0x%X", rc);
        svcManageNamedPort(&g_port, kPortName, 0);   // removes the port
        return false;
    }
    if (g_log) g_log("hook port: %s ready (TrophyScout hooks report here)", kPortName);
    return true;
}

size_t drain(Report* out, size_t max) {
    mutexLock(&g_mtx);
    size_t n = 0;
    while (g_count && n < max) {
        out[n++] = g_queue[g_head];
        g_head = (g_head + 1) % kQueue;
        g_count--;
    }
    const u32 dropped = g_dropped;
    g_dropped = 0;
    mutexUnlock(&g_mtx);
    if (dropped && g_log) g_log("hook port: %u reports dropped (queue full)", dropped);
    return n;
}

}  // namespace hookport
