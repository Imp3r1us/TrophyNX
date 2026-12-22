// TrophyNX app UI: the Settings panel (right stick): popup settings with a live preview, preferences, language.
#include "ui.h"

// ---------------------------------------------------------------- popup settings (right stick)
// Edits popup.json, which the live module reads before every popup. The preview is drawn by the module's own
// renderer (source/popup_draw.cpp), so it is exactly what appears in game.
static const char* PS_STYLES[] = {"custom", "both", "ultrahand", "off"};
static const char* PS_KINDS[] = {"set.kind.unlock", "set.kind.progress", "set.kind.live", "set.kind.known"};
static const int PS_GENERAL = 11;                          // rows before the card's own section
static const int MINI_W = 512, MINI_H = 288;              // the TV in the preview (1920x1080 scaled down)

std::string popupJsonPath() { return plat::dataDir() + "/popup.json"; }

std::vector<int> psRows(const PopupSettings& s) {
    std::vector<int> r = {PS_CARD, PS_SHOW, PS_DURATION, PS_LIVE, PS_PROGRESS, PS_SOUND, PS_VOLUME, PS_HIDEGEN, PS_HIDESCOUT, PS_GAMEOFF, PS_LANGUAGE};
    if (s.compact) r.insert(r.end(), {PS_SIZE, PS_POSITION, PS_CTHEME, PS_ACCENT, PS_OPACITY, PS_BORDER, PS_ICON, PS_LABEL});
    else r.insert(r.end(), {PS_THEME, PS_ICONSIDE});
    return r;
}

static const char* psLabel(int row) {
    switch (row) {
        case PS_CARD: return TR("set.row.card");
        case PS_SHOW: return TR("set.row.show");
        case PS_DURATION: return TR("set.row.duration");
        case PS_LIVE: return TR("set.row.live");
        case PS_PROGRESS: return TR("set.row.progress");
        case PS_SOUND: return TR("set.row.sound");
        case PS_VOLUME: return TR("set.row.volume");
        case PS_HIDEGEN: return TR("set.row.hidegen");
        case PS_HIDESCOUT: return TR("set.row.hidescout");
        case PS_GAMEOFF: return TR("set.row.gameoff");
        case PS_POSITION: return TR("set.row.position");
        case PS_SIZE: return TR("set.row.size");
        case PS_CTHEME: return TR("set.row.ctheme");
        case PS_ACCENT: return TR("set.row.accent");
        case PS_OPACITY: return TR("set.row.opacity");
        case PS_BORDER: return TR("set.row.border");
        case PS_ICON: return TR("set.row.icon");
        case PS_LABEL: return TR("set.row.label");
        case PS_THEME: return TR("set.row.theme");
        case PS_LANGUAGE: return TR("set.row.language");
        default: return TR("set.row.iconside");
    }
}

static const char* psHelp(int row) {
    switch (row) {
        case PS_CARD: return TR("set.help.card");
        case PS_SHOW: return TR("set.help.show");
        case PS_DURATION: return TR("set.help.duration");
        case PS_LIVE: return TR("set.help.live");
        case PS_PROGRESS: return TR("set.help.progress");
        case PS_SOUND: return TR("set.help.sound");
        case PS_VOLUME: return TR("set.help.volume");
        case PS_HIDEGEN: return TR("set.help.hidegen");
        case PS_HIDESCOUT: return TR("set.help.hidescout");
        case PS_GAMEOFF: return TR("set.help.gameoff");
        case PS_POSITION: return TR("set.help.position");
        case PS_SIZE: return TR("set.help.size");
        case PS_CTHEME: return TR("set.help.ctheme");
        case PS_ACCENT: return TR("set.help.accent");
        case PS_OPACITY: return TR("set.help.opacity");
        case PS_BORDER: return TR("set.help.border");
        case PS_ICON: return TR("set.help.icon");
        case PS_LABEL: return TR("set.help.label");
        case PS_THEME: return TR("set.help.theme");
        case PS_LANGUAGE: return TR("set.help.language");
        default: return TR("set.help.iconside");
    }
}

static std::string psOnOff(bool b) { return b ? TR("common.on") : TR("common.off"); }

static std::string psValue(const PopupSettings& s, int row) {
    switch (row) {
        case PS_CARD: return s.compact ? TR("set.val.compact") : TR("set.val.classic");
        case PS_SHOW: return popupStyleLabel(s.style);
        case PS_DURATION:
            if (!s.durationMs) return i18n::fmt("set.val.auto", {{"s", s.compact ? "3.3" : "4"}});
            return i18n::fmt("set.val.seconds", {{"s", fmtNum(s.durationMs / 1000.0)}});
        case PS_LIVE: return psOnOff(s.liveCheck);
        case PS_PROGRESS: return s.progress ? TR("set.val.every") : TR("set.val.unlocks_only");
        case PS_SOUND:
            for (const NamedOption& o : popupSounds()) if (s.sound == o.name) return TR(o.label);
            return s.sound;
        case PS_VOLUME: return i18n::fmt("set.val.percent", {{"n", std::to_string(s.volume)}});
        case PS_POSITION: return popupCornerLabel(s.corner);
        case PS_SIZE:
            for (const NamedSize& z : popupToastSizes()) if (s.size == z.name) return TR(z.label);
            return s.size;
        case PS_CTHEME:
            for (const NamedColor& t : popupToastThemes()) if (s.toastTheme == t.name) return TR(t.label);
            return s.toastTheme;
        case PS_ACCENT:
            for (const NamedColor& a : popupAccents()) if (s.accent == a.name) return TR(a.label);
            return s.accent;
        case PS_OPACITY: return i18n::fmt("set.val.percent", {{"n", std::to_string(s.opacity)}});
        case PS_BORDER: return psOnOff(s.border);
        case PS_ICON: return psOnOff(s.icon);
        case PS_LABEL: return psOnOff(s.label);
        case PS_THEME: return s.classicDark ? TR("color.dark") : TR("color.light");
        default: return s.classicIconLeft ? TR("set.val.left") : TR("set.val.right");
    }
}

static int psCycle(int i, int n, int dir) { return ((i + dir) % n + n) % n; }

// "Auto (Français)" or the language's own name.
static std::string languageLabel(const UI& ui) {
    std::string pref = ui.prefs.language;
    std::string shown = pref.empty() ? i18n::resolve("") : pref;
    for (const i18n::LangInfo& l : ui.langs) if (l.code == shown) shown = l.name;
    return pref.empty() ? i18n::fmt("set.val.auto_lang", {{"name", shown}}) : shown;
}

// Cycles Auto, then each language file, and switches the app to it at once.
void changeLanguage(UI& ui, int dir) {
    std::vector<std::string> opts = {""};
    for (const i18n::LangInfo& l : ui.langs) opts.push_back(l.code);
    int i = 0;
    for (size_t k = 0; k < opts.size(); k++) if (opts[k] == ui.prefs.language) i = (int)k;
    ui.prefs.language = opts[psCycle(i, (int)opts.size(), dir)];
    i18n::select(ui.prefs.language);
    ui.psKey.clear();   // the preview texts are drawn again in the new language
    ui.prefsChanged = true;
}

void psChange(PopupSettings& s, int row, int dir) {
    switch (row) {
        case PS_CARD: s.compact = !s.compact; break;
        case PS_SHOW: {
            int i = 0;
            for (int k = 0; k < 4; k++) if (s.style == PS_STYLES[k]) i = k;
            s.style = PS_STYLES[psCycle(i, 4, dir)];
            break;
        }
        case PS_DURATION: {
            const std::vector<int>& d = popupDurations();
            int i = 0;
            for (size_t k = 0; k < d.size(); k++) if (d[k] == s.durationMs) i = (int)k;
            s.durationMs = d[psCycle(i, (int)d.size(), dir)];
            break;
        }
        case PS_LIVE: s.liveCheck = !s.liveCheck; break;
        case PS_PROGRESS: s.progress = !s.progress; break;
        case PS_SOUND: {
            const auto& o = popupSounds();
            int i = 0;
            for (int k = 0; k < (int)o.size(); k++) if (s.sound == o[k].name) i = k;
            s.sound = o[psCycle(i, (int)o.size(), dir)].name;
            break;
        }
        case PS_VOLUME: s.volume = std::min(100, std::max(0, s.volume + dir * 10)); break;
        case PS_POSITION: {   // left to right, top row then bottom row
            static const int ORDER[] = {CORNER_TOP_LEFT, CORNER_TOP_CENTER, CORNER_TOP_RIGHT,
                                        CORNER_BOTTOM_LEFT, CORNER_BOTTOM_CENTER, CORNER_BOTTOM_RIGHT};
            int i = 0;
            for (int k = 0; k < 6; k++) if (ORDER[k] == s.corner) i = k;
            s.corner = ORDER[psCycle(i, 6, dir)];
            break;
        }
        case PS_SIZE: {
            const std::vector<NamedSize>& z = popupToastSizes();
            int i = 0;
            for (size_t k = 0; k < z.size(); k++) if (s.size == z[k].name) i = (int)k;
            s.size = z[psCycle(i, (int)z.size(), dir)].name;
            break;
        }
        case PS_CTHEME: {
            const std::vector<NamedColor>& t = popupToastThemes();
            int i = 0;
            for (size_t k = 0; k < t.size(); k++) if (s.toastTheme == t[k].name) i = (int)k;
            s.toastTheme = t[psCycle(i, (int)t.size(), dir)].name;
            break;
        }
        case PS_ACCENT: {
            const std::vector<NamedColor>& a = popupAccents();
            int i = 0;
            for (size_t k = 0; k < a.size(); k++) if (s.accent == a[k].name) i = (int)k;
            s.accent = a[psCycle(i, (int)a.size(), dir)].name;
            break;
        }
        case PS_OPACITY: s.opacity = std::max(50, std::min(100, s.opacity + 5 * dir)); break;
        case PS_BORDER: s.border = !s.border; break;
        case PS_ICON: s.icon = !s.icon; break;
        case PS_LABEL: s.label = !s.label; break;
        case PS_THEME: s.classicDark = !s.classicDark; break;
        default: s.classicIconLeft = !s.classicIconLeft; break;
    }
}

static Image psToImage(const PopupImage& p) {   // straight RGBA8 -> the canvas' packed RGBA
    Image im;
    im.w = p.w;
    im.h = p.h;
    im.px.resize((size_t)p.w * p.h);
    for (size_t i = 0; i < im.px.size(); i++) {
        const uint8_t* s = &p.px[i * 4];
        im.px[i] = (uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16) | ((uint32_t)s[3] << 24);
    }
    return im;
}

static PopupImage psFromImage(const Image& im) {
    PopupImage p;
    p.w = im.w;
    p.h = im.h;
    p.px.resize((size_t)im.w * im.h * 4);
    for (size_t i = 0; i < im.px.size(); i++) {
        uint32_t v = im.px[i];
        p.px[i * 4] = v & 255; p.px[i * 4 + 1] = (v >> 8) & 255; p.px[i * 4 + 2] = (v >> 16) & 255; p.px[i * 4 + 3] = v >> 24;
    }
    return p;
}

// A sample popup of the selected game (its first achievement, or one with a counter for "Progress").
static PopupText psSample(UI& ui, int kind) {
    PopupText t;
    t.kind = kind;
    const Game* g = ui.sel > 0 ? &ui.lib.games[ui.sel] : nullptr;
    t.game = g ? g->name : "Hades";
    const Achievement* a = nullptr;
    if (g)
        for (const Achievement& x : g->achs)
            if (kind != POPUP_PROGRESS || (x.rule.showProgress && x.rule.target > 1 && !x.hidden)) { a = &x; break; }
    if (a) {
        t.title = a->name; t.desc = a->desc; t.points = a->points; t.tier = tierOf(*a); t.hidden = a->hidden;
    } else {
        t.title = kind == POPUP_PROGRESS ? "Pet Cerberus" : "Escaped Tartarus";
        t.desc = kind == POPUP_PROGRESS ? "Pet Cerberus 10 times" : "Clear Tartarus";
        t.points = 10;
    }
    if (kind == POPUP_PROGRESS) {
        if (a) {
            double tgt = a->rule.target / a->rule.divisor;
            t.line = fmtNum(std::floor(tgt / 2)) + " / " + fmtNum(tgt);
        } else t.line = "5 / 10";
    } else if (kind == POPUP_LIVE_CHECK) {
        int n = g ? (int)g->achs.size() : 41, met = g ? g->unlocked : 3;
        t.line = i18n::fmt("pop.live_line", {{"met", std::to_string(met)}, {"total", std::to_string(n)}, {"ms", "80"}});
    } else if (kind == POPUP_KNOWN) t.line = TR("pop.met_in_save");
    return t;
}

static void psRenderPreview(UI& ui) {
    std::string key = popupSettingsJson(ui.ps) + std::to_string(ui.psKind) + "/" + std::to_string(ui.sel);
    if (key == ui.psKey) return;
    ui.psKey = key;
    PopupText t = psSample(ui, ui.psKind);
    PopupImage icon;
    const Image* gi = ui.sel > 0 ? gameIcon(ui, ui.sel) : nullptr;
    if (gi && gi->valid()) icon = psFromImage(*gi);
    PopupImage card;
    int x, y;
    if (ui.ps.compact) {
        ToastInfo ti = popupToastTexts(t, ui.ps);
        ti.icon = icon.w ? &icon : nullptr;
        popupRenderToast(ti, card, popupToastStyle(ui.ps));
        int lw, lh;
        popupToastLayer(ui.ps.corner, card.w, card.h, x, y, lw, lh);
        x += popupToastCardX(ui.ps.corner, 1.f);
        y += popupToastCardY(ui.ps.corner, 1.f);
        PopupImage s;   // its real size on this 720p screen (the layer is in 1080p pixels)
        popupScaleImage(card.px.data(), card.w, card.h, card.w * 2 / 3, card.h * 2 / 3, s);
        ui.psBig = psToImage(s);
    } else {
        PopupInfo pi;
        popupClassicTexts(t, pi.title, pi.desc);
        pi.tier = t.tier;
        pi.dark = ui.ps.classicDark;
        pi.iconLeft = ui.ps.classicIconLeft;
        pi.icon = icon.w ? &icon : nullptr;
        popupRenderCard(pi, card);
        x = 0;
        y = (int)(POPUP_Y720 * POPUP_SCALE + 0.5f);
        PopupImage s;
        popupScaleImage(card.px.data(), card.w, card.h, card.w * 2 / 3, card.h * 2 / 3, s);   // its real size on 720p
        ui.psBig = psToImage(s);
    }
    const float k = MINI_W / 1920.f;
    PopupImage m;
    popupScaleImage(card.px.data(), card.w, card.h, std::max(1, (int)lroundf(card.w * k)), std::max(1, (int)lroundf(card.h * k)), m);
    ui.psMini = psToImage(m);
    ui.psMiniX = (int)lroundf(x * k);
    ui.psMiniY = (int)lroundf(y * k);
}

void openPopupSettings(UI& ui) {
    ui.ps = PopupSettings();
    ui.psWarn.clear();
    std::vector<uint8_t> b;
    if (readFile(popupJsonPath(), b)) {
        b.push_back(0);
        if (!popupSettingsParse((const char*)b.data(), ui.ps, &ui.psWarn)) {
            ui.ps = PopupSettings();
            ui.psWarn = TR("set.warn_invalid");
        }
    }
    ui.psSel = 0;
    ui.psChanged = false;
    ui.prefs = loadPrefs(plat::dataDir());
    ui.langBefore = ui.prefs.language;
    ui.langs = i18n::available();
    ui.prefsChanged = false;
    ui.psKey.clear();
    ui.pset = true;
}

void drawPopupSettings(UI& ui) {
    Canvas& c = ui.cv;
    psRenderPreview(ui);
    c.fillRect(0, 0, 1280, 720, 0xC8000000);
    modalHits(ui);
    const int x = 40, y = 26, w = 1200, h = 636;
    c.fillRound(x, y, w, h, 18, C_PANEL);
    c.fillRound(x, y, w, 6, 3, 0xFF38BDF8);
    ui.font.draw(c, x + 32, y + 24, 26, TR("set.title"), C_TEXT);
    ui.font.draw(c, x + 32, y + 62, 16, TR("set.subtitle"), C_SUB, 560);

    // settings list
    std::vector<int> rows = psRows(ui.ps);
    int ry = y + 104;
    const int step = rows.size() > 18 ? 20 : rows.size() > 15 ? 22 : rows.size() > 13 ? 26 : 30;   // compact card: 19 rows must end above the help line
    for (size_t i = 0; i < rows.size(); i++) {
        if ((int)i == PS_GENERAL) {   // the card's own section
            ry += 8;
            ui.font.draw(c, x + 36, ry, 14, ui.ps.compact ? TR("set.compact_card") : TR("set.classic_card"), C_DIM);
            ry += 24;
        }
        bool sel = (int)i == ui.psSel;
        addHit(ui, x + 22, ry - 5, 588, step, touch::HIT_SETTING, (int)i);
        if (sel) c.fillRound(x + 22, step > 20 ? ry - 5 : ry, 588, step > 20 ? step - 1 : step + 1, 8, C_PANEL_HI);   // tight rows: not over the one above
        ui.font.draw(c, x + 36, ry, 17, psLabel(rows[i]), sel ? C_TEXT : C_SUB);
        std::string v = rows[i] == PS_HIDEGEN ? std::string(ui.prefs.hideGeneric ? TR("set.val.hidden") : TR("set.val.shown"))
                      : rows[i] == PS_HIDESCOUT ? std::string(ui.prefs.hideScout ? TR("set.val.hidden") : TR("set.val.shown"))
                      : rows[i] == PS_GAMEOFF ? std::string(ui.sel == 0 ? TR("set.val.pick_game") : ui.lib.games[ui.sel].off ? TR("common.off") : TR("common.on"))
                      : rows[i] == PS_LANGUAGE ? languageLabel(ui)
                      : psValue(ui.ps, rows[i]);
        int vx = x + 596 - ui.font.measure(17, v) - (sel ? 22 : 0);
        if (rows[i] == PS_ACCENT || rows[i] == PS_CTHEME) {   // colour swatch
            uint32_t col = rows[i] == PS_ACCENT ? popupAccent(ui.ps, TIER_GOLD, false) : 0;
            if (rows[i] == PS_ACCENT && ui.ps.accent == "tier") col = ACCENT_CYAN;
            if (rows[i] == PS_CTHEME)
                for (const NamedColor& t : popupToastThemes()) if (ui.ps.toastTheme == t.name) col = t.rgb;
            c.fillCircle(vx - 14, ry + 11, 7, 0xFF000000 | col);
            c.ring(vx - 14, ry + 11, 7, 1, 0x40FFFFFF);
        }
        ui.font.draw(c, vx, ry, 17, v, sel ? C_GOLD : C_TEXT);
        if (sel) {
            ui.font.draw(c, vx - (rows[i] == PS_ACCENT || rows[i] == PS_CTHEME ? 40 : 18), ry, 17, "<", C_DIM);
            ui.font.draw(c, x + 584, ry, 17, ">", C_DIM);
            int lx = vx - (rows[i] == PS_ACCENT || rows[i] == PS_CTHEME ? 40 : 18);   // the arrows, over the row
            addHit(ui, lx - 14, ry - 5, 36, step, touch::HIT_BUTTON, plat::BTN_LEFT);
            addHit(ui, x + 572, ry - 5, 38, step, touch::HIT_BUTTON, plat::BTN_RIGHT);
        }
        ry += step;
    }
    if (ui.psSel >= 0 && ui.psSel < (int)rows.size())
        ui.font.draw(c, x + 32, y + h - 104, 15, psHelp(rows[ui.psSel]), C_SUB, 580);
    if (!ui.psWarn.empty()) ui.font.draw(c, x + 32, y + h - 80, 14, ui.psWarn, C_RED, 580);

    // preview: the TV with the card where it appears, then the card itself
    const int px = x + 648, py = y + 104;
    ui.font.draw(c, px, py - 34, 17, i18n::fmt("set.preview", {{"kind", TR(PS_KINDS[ui.psKind])}}), C_TEXT);
    c.fillRound(px - 6, py - 6, MINI_W + 12, MINI_H + 12, 10, 0xFF0B0C10);
    c.gradientV(px, py, MINI_W, MINI_H, 0xFF3B6EA5, 0xFF7FB07A);   // a bright game scene
    c.fillRect(px, py + MINI_H - 70, MINI_W, 70, 0xFF4F7A3E);
    c.fillCircle(px + 400, py + 70, 26, 0xFFF6E7A6);
    c.blitAlpha(ui.psMini, px + ui.psMiniX, py + ui.psMiniY);
    int cy = py + MINI_H + 28;
    ui.font.draw(c, px, cy, 14, TR("set.real_size"), C_DIM);
    cy += 24;
    c.gradientV(px - 6, cy - 6, MINI_W + 12, ui.psBig.h + 12, 0xFF2B3A55, 0xFF41573C);
    c.blitAlpha(ui.psBig, px, cy);

    int bx = x + 32;
    buttonHint(ui, bx, y + h - 46, "A", TR("hint.change"));
    buttonHint(ui, bx, y + h - 46, "Y", TR("hint.next_preview"));
    buttonHint(ui, bx, y + h - 46, "X", TR("hint.defaults"));
    buttonHint(ui, bx, y + h - 46, "-", TR("hint.cancel"));
    buttonHint(ui, bx, y + h - 46, "B", (ui.psChanged || ui.prefsChanged) ? TR("hint.save_close") : TR("hint.close"));
}
