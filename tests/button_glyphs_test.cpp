// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Every glyph tells what its button does (#11): A on the button in focus, the others their own,
// and the rows of the menu of actions run by the button they show.
#include "button_glyphs.hpp"

#include <cstdio>
#include <vector>

namespace {

int g_failed = 0;

void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failed++;
}

// the bits of libnx, as they are
constexpr uint64_t A = 1u << 0, B = 1u << 1, X = 1u << 2, Y = 1u << 3, L = 1u << 6, R = 1u << 7, ZR = 1u << 9, Plus = 1u << 10,
                   Minus = 1u << 11;

struct Row {
    uint64_t button;
    bool enabled;
};

} // namespace

int main() {
    using namespace nxdock;
    // a dialog: Cancel in focus shows A, the action shows nothing, the third choice its X
    Check(DialogGlyphButton(true, B, A) == A, "Cancel in focus shows A");
    Check(DialogGlyphButton(false, 0, A) == 0, "the action out of focus shows no glyph");
    Check(DialogGlyphButton(true, 0, A) == A, "the action in focus shows A");
    Check(DialogGlyphButton(false, B, A) == B, "Cancel out of focus shows B");
    Check(DialogGlyphButton(false, X, A) == X, "the third choice out of focus shows X");
    Check(DialogGlyphButton(false, Y, A) == Y, "or Y");

    // the menu of actions: A and B mean the menu's own there
    const uint64_t menu = A | B | Plus | Minus;
    Check(ActGlyphButton(B, menu) == 0, "a row of B (Close, Stop and go back) shows no glyph");
    Check(ActGlyphButton(A, menu) == 0, "a row of A shows no glyph: A runs the row in focus");
    Check(ActGlyphButton(ZR, menu) == ZR && ActGlyphButton(L, menu) == L, "ZR and L show theirs");

    const std::vector<Row> rows = {{0, true}, {L, false}, {R, true}, {ZR, true}, {Y, true}, {B, true}, {Y, true}};
    Check(ActRowOfPress(rows, Y, menu) == 4, "Y runs the first row of Y");
    Check(ActRowOfPress(rows, ZR, menu) == 3, "ZR runs its row");
    Check(ActRowOfPress(rows, R, menu) == 2, "R runs its row");
    Check(ActRowOfPress(rows, L, menu) == -1, "a disabled row is not run");
    Check(ActRowOfPress(rows, B, menu) == -1, "B is not a row: it closes the menu");
    Check(ActRowOfPress(rows, A, menu) == -1, "A is not a row: it chooses the one in focus");
    Check(ActRowOfPress(rows, X, menu) == -1, "a button no row has runs nothing");
    Check(ActRowOfPress(rows, 0, menu) == -1, "nothing pressed runs nothing");

    if (g_failed) std::printf("%d failed\n", g_failed);
    return g_failed ? 1 : 0;
}
