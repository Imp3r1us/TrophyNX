// TrophyNX app UI: the game pictures of the new look. One icon is read per frame at most (a coloured tile with the
// title's first letter stands in until then), and only the ICON_CACHE games shown last are kept.
#include "ui.h"

static uint32_t hsl(float h, float s, float l) {
    auto ch = [&](float n) {
        float k = fmodf(n + h / 30.f, 12.f), a = s * std::min(l, 1 - l);
        return (uint32_t)lroundf(255 * (l - a * std::max(-1.f, std::min(std::min(k - 3, 9 - k), 1.f))));
    };
    return 0xFF000000u | ch(0) << 16 | ch(8) << 8 | ch(4);
}

uint32_t titleTint(uint64_t id) {
    uint64_t h = id * 0x9E3779B97F4A7C15ULL;
    return hsl((float)((h >> 40) % 360), 0.48f, 0.40f);
}

// An icon's average colour, brought to a brightness that suits a gradient under white text.
static uint32_t evenTint(uint32_t c) {
    float r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255, lum = 0.3f * r + 0.59f * g + 0.11f * b;
    float k = 95.f / std::max(lum, 12.f);
    auto ch = [&](float v) { return (uint32_t)std::max(0.f, std::min(230.f, (lum + (v - lum) * 1.4f) * k)); };
    return 0xFF000000u | ch(r) << 16 | ch(g) << 8 | ch(b);
}

static std::string firstLetter(const std::string& name) {
    size_t i = 0;
    if (name.empty()) return "?";
    decodeUtf8(name, i);
    return name.substr(0, i);
}

void drawTile(UI& ui, Canvas& c, int gi, int x, int y, int w, int h, const Image* icon, uint32_t tint, int letterPx) {
    c.gradientDiag(x, y, w, h, tint, mixColor(tint, theme::BG, 0.75f));
    if (icon) { c.blitRounded(*icon, x + (w - icon->w) / 2, y + (h - icon->h) / 2, theme::R_TILE); return; }
    const std::string s = firstLetter(ui.lib.games[gi].name);
    ui.font.draw(c, x + (w - ui.font.measure(letterPx, s, BOLD)) / 2, y + h / 2 + letterPx * 36 / 100 - ui.font.ascent(letterPx), letterPx, s, theme::TEXT, -1, BOLD);
}

const IconEntry* cardIcon(UI& ui, int gi) {
    const Game& g = ui.lib.games[gi];
    for (IconEntry& e : ui.iconCache) if (e.id == g.id) { e.used = ++ui.iconUse; return &e; }
    if (ui.iconBudget <= 0) { ui.iconsPending = true; return nullptr; }
    ui.iconBudget--;
    IconEntry* e;
    if ((int)ui.iconCache.size() < ICON_CACHE) {
        ui.iconCache.reserve(ICON_CACHE);   // entries never move: the pointers of this frame stay good
        ui.iconCache.emplace_back();
        e = &ui.iconCache.back();
    } else e = &*std::min_element(ui.iconCache.begin(), ui.iconCache.end(), [](const IconEntry& a, const IconEntry& b) { return a.used < b.used; });
    e->id = g.id;
    e->used = ++ui.iconUse;
    std::vector<uint8_t> own;   // not kept: the console gives it again if it is needed after the entry is gone
    if (g.iconJpeg.empty()) plat::gameIcon(g.id, own);
    Image small;
    uint32_t avg = 0;
    e->hasIcon = decodeIcon2(g.iconJpeg.empty() ? own : g.iconJpeg, TILE_H - 12, small, HERO_ICON, e->big, avg);
    e->tint = e->hasIcon ? evenTint(avg) : titleTint(g.id);
    if (!e->hasIcon) e->big = Image();
    Canvas t;
    t.target(e->tile, TILE_W, TILE_H);
    drawTile(ui, t, gi, 0, 0, TILE_W, TILE_H, e->hasIcon ? &small : nullptr, e->tint, 46);
    return e;
}
