// Special spaces, for the text drawing (app and popups).
#pragma once
#include <cstdint>

/// The console's font has no glyph for most of Unicode's spaces (the narrow one of French numbers, U+202F: "3 175") and
/// draws a square instead: they are drawn as a plain space.
inline uint32_t plainSpace(uint32_t cp) {
    return cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F || cp == 0x205F || cp == 0x3000 ? ' ' : cp;
}
