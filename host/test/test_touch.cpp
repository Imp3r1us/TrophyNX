// Touch screen: hit regions (topmost wins, dialogs cover lists), taps vs drags, drag -> rows, scroll windows.
#include "touch.h"
#include <cstdio>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

using namespace touch;

static Hit hit(int x, int y, int w, int h, int kind, int value, int step = 0) {
    Hit r;
    r.x = x; r.y = y; r.w = w; r.h = h; r.kind = kind; r.value = value; r.step = step;
    return r;
}

int main() {
    // ---- hit regions
    std::vector<Hit> hits = {hit(0, 100, 1280, 400, HIT_SCROLL, SCROLL_GRID, 100), hit(10, 100, 400, 90, HIT_GRID, 0),
                             hit(420, 100, 400, 90, HIT_GRID, 1), hit(300, 680, 80, 40, HIT_BUTTON, 2)};
    CHECK(tapTarget(hits, 50, 150) && tapTarget(hits, 50, 150)->value == 0);
    CHECK(tapTarget(hits, 500, 150) && tapTarget(hits, 500, 150)->value == 1);
    CHECK(tapTarget(hits, 415, 150) == nullptr);              // between two cards: the scroll region is not a target
    CHECK(tapTarget(hits, 300, 680) && tapTarget(hits, 300, 680)->kind == HIT_BUTTON);
    CHECK(tapTarget(hits, 380, 680) == nullptr);              // right/bottom edges are outside
    CHECK(scrollTarget(hits, 500, 300) && scrollTarget(hits, 500, 300)->value == SCROLL_GRID);
    CHECK(scrollTarget(hits, 500, 600) == nullptr);
    std::vector<Hit> modal = hits;                            // a dialog drawn over the grid
    modal.push_back(hit(0, 0, 1280, 720, HIT_BLOCK, 0));
    modal.push_back(hit(500, 300, 100, 30, HIT_BUTTON, 1));
    CHECK(tapTarget(modal, 50, 150) && tapTarget(modal, 50, 150)->kind == HIT_BLOCK);
    CHECK(tapTarget(modal, 510, 310) && tapTarget(modal, 510, 310)->value == 1);
    CHECK(scrollTarget(modal, 50, 150) == nullptr);
    CHECK(tapTarget({}, 1, 1) == nullptr);

    // ---- a tap: touch then lift without moving (a few pixels of jitter are fine)
    Gesture g;
    Event e = update(g, true, 60, 150, hits);
    CHECK(!e.tap && !e.scroll && g.active);
    e = update(g, true, 64, 147, hits);
    CHECK(!e.tap && !e.scroll);
    e = update(g, false, 0, 0, hits);
    CHECK(e.tap && e.x == 60 && e.y == 150 && !g.active);
    e = update(g, false, 0, 0, hits);                         // nothing more once lifted
    CHECK(!e.tap && !e.scroll);

    // ---- a drag up over the grid: one row per 100 px once past the slop, and no tap at the end
    g = Gesture();
    update(g, true, 600, 450, hits);
    e = update(g, true, 600, 440, hits);
    CHECK(!e.scroll);                                         // within the slop
    e = update(g, true, 600, 420, hits);                      // drag starts here (y 420)
    CHECK(!e.scroll && g.dragging);
    e = update(g, true, 600, 330, hits);
    CHECK(e.scroll == 0);
    e = update(g, true, 600, 310, hits);                      // 110 px up
    CHECK(e.scroll == 1 && e.scrollList == SCROLL_GRID);
    e = update(g, true, 600, 100, hits);                      // 210 more: two rows, 20 px kept
    CHECK(e.scroll == 2);
    e = update(g, true, 600, 260, hits);                      // back down 160 px: -1 row (20 + 160 = 180 -> one row, 80 kept)
    CHECK(e.scroll == -1);
    e = update(g, false, 0, 0, hits);
    CHECK(!e.tap && !e.scroll);

    // ---- a drag that starts outside any list scrolls nothing, and is no tap either
    g = Gesture();
    update(g, true, 600, 600, hits);
    e = update(g, true, 600, 300, hits);
    CHECK(!e.scroll);
    e = update(g, false, 0, 0, hits);
    CHECK(!e.tap);

    // ---- a sideways swipe over a list is not a tap and scrolls nothing
    g = Gesture();
    update(g, true, 100, 200, hits);
    e = update(g, true, 400, 205, hits);
    CHECK(!e.scroll);
    CHECK(!update(g, false, 0, 0, hits).tap);

    // ---- scroll windows
    int top = 0, cur = 0;
    CHECK(scrollWindow(top, cur, 20, 5, 3) && top == 3 && cur == 3);     // cursor pushed into view
    CHECK(scrollWindow(top, cur, 20, 5, 100) && top == 15 && cur == 15);
    CHECK(!scrollWindow(top, cur, 20, 5, 1));                             // at the end
    cur = 19;
    CHECK(scrollWindow(top, cur, 20, 5, -15) && top == 0 && cur == 4);
    top = 0; cur = 2;
    CHECK(!scrollWindow(top, cur, 3, 5, 1) && top == 0 && cur == 2);       // shorter than the window
    CHECK(!scrollWindow(top, cur, 0, 5, 1));

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("touch: all checks passed\n");
    return 0;
}
