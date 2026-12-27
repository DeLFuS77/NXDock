// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// The headings in capitals, with the accented letters.
#include "ascii.hpp"

#include <cstdio>

static int failed = 0;
static void Check(const std::string& got, const char* want) {
    if (got != want) {
        std::printf("FAIL %s, not %s\n", got.c_str(), want);
        failed++;
    }
}

int main() {
    Check(nxdock::HeadingUpper("Trucos · Actualización 4"), "TRUCOS · ACTUALIZACIÓN 4");
    Check(nxdock::HeadingUpper("Mémoire, cœur, ñ, ü, ç"), "MÉMOIRE, CŒUR, Ñ, Ü, Ç");
    Check(nxdock::HeadingUpper("Größe 8 ÷ 2"), "GRÖßE 8 ÷ 2");
    Check(nxdock::HeadingUpper("Читы · 金手指 · 치트"), "Читы · 金手指 · 치트");
    Check(nxdock::HeadingUpper(std::string("a\xC3")), "A\xC3"); // cut in the middle of a letter
    Check(nxdock::AsciiUpper("nsz é"), "NSZ é");
    if (failed) return 1;
    std::printf("ascii_test: ok\n");
    return 0;
}
