/// @file theme.h
/// Design tokens of the new look: colours, text sizes, radii, spacing. The views take every colour and text size from here.
/// The classic look and the dialogs both looks share still use the C_* colours of ui.h.
#pragma once
#include <cstdint>

namespace theme {

// 0xAARRGGBB. Gold = reward, progress, focus. Cyan = Scout and nothing else.
static const uint32_t BG = 0xFF0A0E18, BG_RAIL = 0xFF0D1322, SURFACE = 0xFF131B2D, RAISED = 0xFF1A2338;
static const uint32_t MODAL = 0xFF111A2C, VEIL = 0x8C000000;   // the veil under a dialog: 55 % black, never a blur
static const uint32_t BORDER = 0xFF26304A, BORDER_STRONG = 0xFF2B3A5C, TRACK = 0xFF232D47;
static const uint32_t TEXT = 0xFFF2F4F8, TEXT2 = 0xFF9AA7BF, MUTED = 0xFF66738D;
static const uint32_t GOLD = 0xFFF5C451, GOLD_TEXT = 0xFF171207, CYAN = 0xFF39D0D8, CYAN_TEXT = 0xFF052027;
static const uint32_t BRONZE = 0xFFC47B4A, SILVER = 0xFFC9D3E0, PLATINUM = 0xFF7DE3EA;
static const uint32_t DANGER = 0xFFE5534B, SUCCESS = 0xFF3FB68B;
static const uint32_t MEDALS[4] = {BRONZE, SILVER, GOLD, PLATINUM};

// Text sizes (px at 720p). Nothing that informs goes under T_SMALL; T_TINY is for asides only.
static const int T_POINTS = 56, T_GAME = 44, T_STAT = 40, T_TITLE = 36, T_HERO = 34, T_LOGO = 28, T_SECTION = 24, T_BODY = 20, T_SMALL = 18, T_TINY = 16;

static const int R_MODAL = 20, R_CARD = 16, R_TILE = 12;
static const int BAR_H = 6, BAR_CARD_H = 4;
static const int FOCUS = 3;                          // width of the focus outline
static const int ANIM_MS = 120;                      // fades and small moves
static const int REPEAT_DELAY_MS = 350, REPEAT_MS = 90;   // a direction kept pressed

}  // namespace theme
