// TrophyNX app UI: the building blocks of the new look: text by baseline, bars, footer, dialogs, toast.
#include "ui.h"

int text(UI& ui, int x, int base, int px, const std::string& s, uint32_t col, int weight, int maxW) {
    return ui.font.draw(ui.cv, x, base - ui.font.ascent(px), px, s, col, maxW, weight);
}
int textRight(UI& ui, int right, int base, int px, const std::string& s, uint32_t col, int weight) {
    int w = ui.font.measure(px, s, weight);
    text(ui, right - w, base, px, s, col, weight);
    return w;
}
void textCenter(UI& ui, int cx, int base, int px, const std::string& s, uint32_t col, int weight) {
    text(ui, cx - ui.font.measure(px, s, weight) / 2, base, px, s, col, weight);
}

void bar(Canvas& c, int x, int y, int w, int h, double frac, uint32_t col) {
    frac = std::max(0.0, std::min(1.0, frac));
    c.fillRound(x, y, w, h, h / 2.f, theme::TRACK);
    if (frac > 0) c.fillRound(x, y, std::max((float)h, (float)(w * frac)), h, h / 2.f, col);
}

float animPos(uint64_t start) {
    const uint64_t now = plat::ticksMs();
    if (!start || !now || now >= start + theme::ANIM_MS) return 1;
    float t = (float)(now - start) / theme::ANIM_MS;
    return 1 - (1 - t) * (1 - t);
}

int buttonGlyph(UI& ui, int x, int cy, const char* btn) {
    const int tw = ui.font.measure(16, btn, BOLD), w = std::max(28, tw + 18);
    ui.cv.fillRound(x, cy - 14, w, 28, 14, theme::TEXT);
    text(ui, x + (w - tw) / 2, cy + 6, 16, btn, theme::BG, BOLD);
    return w;
}

static int actionWidth(UI& ui, const Action& a) {
    return std::max(28, ui.font.measure(16, a.btn, BOLD) + 18) + 8 + ui.font.measure(theme::T_SMALL, a.label, SEMIBOLD);
}

// Buttons and what they do, `gap` apart, centred on cy. Returns the x after the last one.
static int actionRow(UI& ui, int x, int cy, const std::vector<Action>& actions, size_t n, int gap) {
    for (size_t i = 0; i < n; i++) {
        const Action& a = actions[i];
        const int from = x, bw = buttonGlyph(ui, x, cy, a.btn);
        x += bw + 8;
        x += text(ui, x, cy + 6, theme::T_SMALL, a.label, theme::TEXT2, SEMIBOLD);
        if (!strcmp(a.btn, "L/R")) {   // two halves: L, then R
            addHit(ui, from - 6, cy - 26, bw / 2 + 6, 56, touch::HIT_BUTTON, plat::BTN_L);
            addHit(ui, from + bw / 2, cy - 26, x + 6 - from - bw / 2, 56, touch::HIT_BUTTON, plat::BTN_R);
        } else if (uint32_t b = hintButton(a.btn)) addHit(ui, from - 6, cy - 26, x - from + 12, 56, touch::HIT_BUTTON, b);
        x += gap;
    }
    return x;
}

// The only place that says what the buttons do: 5 actions at most. Too long in a language: less space, never a cut word.
void actionFooter(UI& ui, const std::vector<Action>& actions) {
    const int x0 = ui.screen == SCR_GAME && !ui.classic ? 48 : CONTENT_X, right = 1264;
    const size_t n = std::min<size_t>(actions.size(), 5);
    int need = 0;
    for (size_t i = 0; i < n; i++) need += actionWidth(ui, actions[i]);
    actionRow(ui, x0, FOOTER_Y + 34, actions, n, n > 1 ? std::max(8, std::min(30, (right - x0 - need) / (int)(n - 1))) : 0);
}

int modalActions(UI& ui, int x, int cy, const std::vector<Action>& actions) { return actionRow(ui, x, cy, actions, actions.size(), 28); }

void choiceButtons(UI& ui, int x, int y, const std::vector<std::string>& labels, int sel, uint32_t safe, uint32_t danger, int good) {
    Canvas& c = ui.cv;
    for (int i = 0; i < (int)labels.size(); i++) {
        const bool on = sel == i;
        const int w = ui.font.measure(theme::T_BODY, labels[i], SEMIBOLD) + 60;
        const uint32_t col = i && i != good ? danger : safe;
        c.fillRound(x, y, w, 48, 24, i && on ? col : theme::RAISED);
        if (on) c.strokeRound(x - 5, y - 5, w + 10, 58, 29, theme::FOCUS, col);
        text(ui, x + 30, y + 31, theme::T_BODY, labels[i], !i ? theme::TEXT : on ? theme::GOLD_TEXT : col, SEMIBOLD);
        addHit(ui, x - 6, y - 6, w + 12, 60, touch::HIT_CHOICE, i);
        x += w + 24;
    }
}

void screenTitle(UI& ui, const std::string& title, const std::string& sub) {
    text(ui, CONTENT_X, 73, theme::T_TITLE, title, theme::TEXT, SEMIBOLD);
    if (!sub.empty()) text(ui, CONTENT_X, 102, theme::T_SMALL, sub, theme::TEXT2, REGULAR, CONTENT_W);
}

void dialogFrame(UI& ui, int x, int y, int w, int h, uint32_t accent) {
    Canvas& c = ui.cv;
    c.fillRect(0, 0, c.w, c.h, theme::VEIL);
    modalHits(ui);
    c.fillRound(x, y, w, h, theme::R_MODAL, theme::MODAL);
    c.strokeRound(x, y, w, h, theme::R_MODAL, 1, theme::BORDER);
    c.fillRect(x + theme::R_MODAL, y, w - 2 * theme::R_MODAL, 4, accent);
}

void modalFrame(UI& ui, int w, int h, uint32_t accent, int& x, int& y) {
    x = (ui.cv.w - w) / 2;
    y = (ui.cv.h - h) / 2;
    dialogFrame(ui, x, y, w, h, accent);
}

void drawToast(UI& ui) {
    if (ui.toast.empty()) return;
    Canvas& c = ui.cv;
    const std::string s = ui.font.ellipsize(theme::T_SMALL, ui.toast, 1160, SEMIBOLD);
    const int w = ui.font.measure(theme::T_SMALL, s, SEMIBOLD) + 48, x = 640 - w / 2, y = 590;
    c.fillRound(x, y, w, 44, 22, theme::RAISED);
    c.strokeRound(x, y, w, 44, 22, 1, theme::BORDER_STRONG);
    text(ui, x + 24, y + 28, theme::T_SMALL, s, theme::TEXT, SEMIBOLD);
}
