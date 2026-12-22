#pragma once
#include <cstring>

/// Trophy tier (0 bronze .. 3 platinum) of an achievement: its definition's "tier" when it names one, else from its
/// points. Everything that shows a trophy asks this: the app, the live module's popups, the overlay.
inline int tierFor(const char* name, int points) {
    static const char* const NAMES[] = {"bronze", "silver", "gold", "platinum"};
    for (int i = 0; name && i < 4; i++)
        if (!strcmp(name, NAMES[i])) return i;
    return points <= 10 ? 0 : points <= 25 ? 1 : points <= 50 ? 2 : 3;
}
