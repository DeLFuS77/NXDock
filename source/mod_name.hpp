// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The name a mod package has on the SD card (#15). The SD card of the console refuses some names
// (a zip named in Korean could not be created), so a name with letters outside ASCII, or signs a
// FAT card does not take, is kept under a safe one: its ASCII part and a short hash of the whole
// name ("mod-3f9a1c", "graphics-3f9a1c"). Any other name stays as it is, so the mods already on
// the card and their state files keep their names.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace nxdock {

// A name the SD card always takes: printable ASCII without "*/:<>?\|.
inline bool ModNameSafe(const std::string& name) {
    for (const char ch : name) {
        const unsigned char c = (unsigned char)ch;
        if (c < 0x20 || c > 0x7E) return false;
        switch (c) {
            case '"': case '*': case '/': case ':': case '<': case '>': case '?': case '\\': case '|': return false;
            default: break;
        }
    }
    return true;
}

// The hash of the whole name (FNV-1a), six hexadecimal digits: it is part of file names kept on
// the card, so it never changes between versions.
inline std::string ModNameHash(const std::string& name) {
    uint32_t h = 2166136261u;
    for (const char c : name) {
        h ^= (unsigned char)c;
        h *= 16777619u;
    }
    char out[8];
    std::snprintf(out, sizeof(out), "%06x", unsigned(h & 0xFFFFFF));
    return out;
}

// The name of a package (without .zip) as it is kept on the SD card. A safe name comes back as it
// is; a safe name given again comes back the same.
inline std::string SafeModName(const std::string& name) {
    if (!name.empty() && ModNameSafe(name)) return name;
    std::string ascii;
    for (const char ch : name) {
        const bool keep = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_';
        if (keep) ascii += ch;
        else if (!ascii.empty() && ascii.back() != '-') ascii += '-';
        if (ascii.size() >= 40) break;
    }
    while (!ascii.empty() && ascii.back() == '-') ascii.pop_back();
    if (ascii.empty()) ascii = "mod";
    return ascii + "-" + ModNameHash(name);
}

// The same for the name of a .zip with its extension: "그래픽.zip" gives "mod-xxxxxx.zip".
inline std::string SafeModFile(const std::string& file) {
    if (file.size() < 4) return SafeModName(file);
    const std::string ext = file.substr(file.size() - 4);
    const std::string stem = file.substr(0, file.size() - 4);
    return SafeModName(stem) + (ModNameSafe(ext) ? ext : std::string(".zip"));
}

} // namespace nxdock
