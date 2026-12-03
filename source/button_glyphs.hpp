// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// Which button a glyph shows, so every glyph tells what pressing that button does (#11): tested on
// the computer (tests/button_glyphs_test.cpp). The masks come in as arguments, so it needs no libnx.
#include <cstdint>

namespace nxdock {

// A button of a dialog: A presses the one in focus, so it shows A; the others show their own
// button, or none (0) when they have none.
inline uint64_t DialogGlyphButton(bool focused, uint64_t own, uint64_t a) { return focused ? a : own; }

// A row of the menu of actions shows the button that does the same on its screen, unless that
// button means something else inside the menu (`menu`: A chooses the row in focus, B closes).
inline uint64_t ActGlyphButton(uint64_t button, uint64_t menu) { return (button & menu) ? 0 : button; }

// The row of the menu that a press runs: the first enabled one whose button was pressed, as its
// glyph shows; -1 when none. Rows: anything with `button` and `enabled`.
template <class Rows>
int ActRowOfPress(const Rows& rows, uint64_t down, uint64_t menu) {
    int i = 0;
    for (const auto& r : rows) {
        if (r.enabled && ActGlyphButton(r.button, menu) && (down & r.button)) return i;
        i++;
    }
    return -1;
}

} // namespace nxdock
