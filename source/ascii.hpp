// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Letters A-Z in lower or upper case; anything else (digits, signs, UTF-8) is left as it is, but
// for the headings in capitals, which take the accented letters too.
#pragma once

#include <string>
#include <utility>

namespace nxdock {

inline std::string AsciiLower(std::string text) {
    for (auto& c : text) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return text;
}

inline std::string AsciiUpper(std::string text) {
    for (auto& c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return text;
}

// A heading in capitals: also the accented letters of Latin (U+00E0 to U+00FE, and œ), in UTF-8.
inline std::string HeadingUpper(std::string text) {
    text = AsciiUpper(std::move(text));
    for (size_t i = 0; i + 1 < text.size(); i++) {
        const auto lead = static_cast<unsigned char>(text[i]), c = static_cast<unsigned char>(text[i + 1]);
        if (lead == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7) text[i + 1] = char(c - 0x20); // not ÷
        else if (lead == 0xC5 && c == 0x93) text[i + 1] = char(0x92);
        if (lead >= 0xC0) i++;
    }
    return text;
}

} // namespace nxdock
