// Touch screen gestures and hit regions (touch.h). Portable: host/test/test_touch.cpp.
#include "touch.h"
#include <algorithm>
#include <cstdlib>

namespace touch {

const Hit* tapTarget(const std::vector<Hit>& hits, int x, int y) {
    for (size_t i = hits.size(); i-- > 0;)
        if (hits[i].kind != HIT_SCROLL && hits[i].contains(x, y)) return &hits[i];
    return nullptr;
}

const Hit* scrollTarget(const std::vector<Hit>& hits, int x, int y) {
    for (size_t i = hits.size(); i-- > 0;) {
        if (hits[i].kind == HIT_SCROLL && hits[i].contains(x, y)) return &hits[i];
        if (hits[i].kind == HIT_BLOCK && hits[i].contains(x, y)) return nullptr;   // a dialog covers the list
    }
    return nullptr;
}

Event update(Gesture& g, bool touching, int x, int y, const std::vector<Hit>& hits) {
    Event ev;
    if (touching && !g.active) {   // finger down
        g = Gesture();
        g.active = true;
        g.startX = g.lastX = x;
        g.startY = g.lastY = y;
        if (const Hit* s = scrollTarget(hits, x, y)) { g.list = s->value; g.step = std::max(1, s->step); }
        return ev;
    }
    if (touching) {                // finger moving
        if (!g.dragging && (abs(x - g.startX) > TAP_SLOP || abs(y - g.startY) > TAP_SLOP)) {
            g.dragging = true;
            g.acc = 0;   // rows count from where the drag starts, not from the first touch
            g.lastY = y;
        }
        if (g.dragging && g.list >= 0) {
            g.acc += g.lastY - y;
            while (g.acc >= g.step) { ev.scroll++; g.acc -= g.step; }
            while (g.acc <= -g.step) { ev.scroll--; g.acc += g.step; }
            if (ev.scroll) ev.scrollList = g.list;
        }
        g.lastX = x;
        g.lastY = y;
        return ev;
    }
    if (g.active) {                // finger lifted
        if (!g.dragging) { ev.tap = true; ev.x = g.startX; ev.y = g.startY; }
        g = Gesture();
    }
    return ev;
}

bool scrollWindow(int& top, int& cur, int count, int visible, int delta) {
    if (count <= 0) return false;
    int oldTop = top, oldCur = cur;
    top = std::max(0, std::min(top + delta, std::max(0, count - visible)));
    cur = std::max(top, std::min(cur, std::min(count - 1, top + visible - 1)));
    return top != oldTop || cur != oldCur;
}

}  // namespace touch
