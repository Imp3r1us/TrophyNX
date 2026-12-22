/// @file touch.h
/// Touch screen: the places a finger can tap on the last frame drawn (hit regions) and the gesture tracker that turns
/// the raw touch state of each frame into taps and scroll steps. Nothing in here touches Switch services: the main
/// loop gives the touch state (plat::touch) and acts on the result, so the logic is covered by host/test/test_touch.cpp.
#pragma once
#include <cstdint>
#include <vector>

namespace touch {

/// What a region does when tapped (kind) and which item it is (value).
enum Kind {
    HIT_BUTTON,    ///< a button hint or chip: value = plat::Button mask pressed by the tap
    HIT_GRID,      ///< library card: value = position in UI::order
    HIT_ACH,       ///< achievement row: value = position in UI::achView
    HIT_GAME,      ///< classic look game list row: value = index in lib.games
    HIT_SHARE,     ///< share list row: value = index in shareSum.list
    HIT_SETTING,   ///< settings row: value = row position
    HIT_CHANGE,    ///< capture diff row: value = index in capDiff.changes
    HIT_SCOUT,     ///< Scout, a row of its lists (or a digit of the number picker): value = its index
    HIT_NAV,       ///< new look, rail item: value = Section
    HIT_CHOICE,    ///< button of a dialog: value = its place (0 = the safe one)
    HIT_MENU,      ///< row of a small menu (sort, filter): value = its place
    HIT_OPTION,    ///< new look, Settings row: value = its index
    HIT_TOOL,      ///< new look, a tool of the game page: value = its place in the list
    HIT_BLOCK,     ///< a dialog's background: taps there do nothing (covers what is under it)
    HIT_SCROLL,    ///< a list a finger can drag: value = Scroll, step = pixels per row
};

/// The lists that scroll with a drag (HIT_SCROLL's value).
enum Scroll { SCROLL_GRID, SCROLL_ACH, SCROLL_GAMES, SCROLL_CLASSIC_ACH, SCROLL_SHARE, SCROLL_CHANGES, SCROLL_SCOUT, SCROLL_DEBUG };

struct Hit {
    int x = 0, y = 0, w = 0, h = 0;
    int kind = HIT_BUTTON, value = 0, step = 0;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

/// The region a tap at (x, y) lands on: the last one added that contains it (drawn last = on top), scroll regions
/// left out. nullptr when none.
const Hit* tapTarget(const std::vector<Hit>& hits, int x, int y);
/// The scroll region at (x, y), the last one added that contains it, or nullptr.
const Hit* scrollTarget(const std::vector<Hit>& hits, int x, int y);

/// A finger that moves less than this (pixels, either axis) between touching and lifting is a tap.
static const int TAP_SLOP = 18;

/// What happened this frame.
struct Event {
    bool tap = false;      ///< the finger lifted without moving: tap at (x, y)
    int x = 0, y = 0;
    int scroll = 0;        ///< rows to scroll: > 0 = further down the list (the finger moved up)
    int scrollList = -1;   ///< the Scroll the rows are for (only set with scroll != 0)
};

/// One finger, followed from touching to lifting.
struct Gesture {
    bool active = false, dragging = false;
    int startX = 0, startY = 0, lastX = 0, lastY = 0;
    int list = -1, step = 0, acc = 0;   ///< scroll region under the first touch, pixels not yet turned into rows
};

/// Call once per frame with the touch state (touching, and where). `hits` are the regions of the frame on screen.
Event update(Gesture& g, bool touching, int x, int y, const std::vector<Hit>& hits);

/// Scrolls a window of `visible` rows over `count` rows by `delta` (first shown row: top) and keeps the cursor inside
/// it. Returns true when the window or the cursor moved.
bool scrollWindow(int& top, int& cur, int count, int visible, int delta);

}  // namespace touch
