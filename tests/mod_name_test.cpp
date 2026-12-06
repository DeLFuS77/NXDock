// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The names mod packages have on the SD card (#15): a name the card takes stays as it is, one in
// Korean or with signs FAT refuses becomes its ASCII part and a hash of the whole name.
#include "mod_name.hpp"

#include <cstdio>
#include <string>

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main() {
    // the names of before stay, byte for byte: their state files keep working
    for (const char* name : {"HD", "60 FPS mod (v1.2) [EN]", "a.b", "trailing dot.", "x' & y! #1", "~name+=;,"}) {
        CHECK(SafeModName(name) == name);
        CHECK(SafeModFile(std::string(name) + ".zip") == std::string(name) + ".zip");
    }
    CHECK(SafeModFile("Mod.ZIP") == "Mod.ZIP");

    // Korean, with and without letters of ASCII
    const std::string korean = "\xEA\xB7\xB8\xEB\x9E\x98\xED\x94\xBD \xEA\xB0\x9C\xEC\x84\xA0";        // 그래픽 개선
    const std::string mixed = "graphics \xEA\xB7\xB8\xEB\x9E\x98\xED\x94\xBD";                         // graphics 그래픽
    const std::string a = SafeModName(korean), b = SafeModName(mixed);
    CHECK(a.size() == 10 && a.compare(0, 4, "mod-") == 0);
    CHECK(b.size() == 15 && b.compare(0, 9, "graphics-") == 0);
    CHECK(ModNameSafe(a) && ModNameSafe(b));
    CHECK(SafeModName(a) == a && SafeModName(b) == b); // the same again
    CHECK(SafeModName(korean) == a);                   // always the same name
    CHECK(SafeModName(korean + "2") != a);             // two names never meet
    CHECK(SafeModFile(korean + ".zip") == a + ".zip");
    // the hash is kept on the card: it must not change between versions
    CHECK(ModNameHash("") == "1c9dc5");  // 811c9dc5, the start of FNV-1a
    CHECK(ModNameHash("a") == "0c292c"); // FNV-1a of "a" is e40c292c

    // signs a FAT card refuses, and names of nothing but them
    CHECK(SafeModName("what?").compare(0, 5, "what-") == 0);
    CHECK(SafeModName("a:b/c").compare(0, 6, "a-b-c-") == 0);
    CHECK(SafeModName("???").compare(0, 4, "mod-") == 0);
    CHECK(SafeModName("").compare(0, 4, "mod-") == 0);
    CHECK(SafeModName("tab\there") != "tab\there");
    // a long name in another script keeps at most 40 letters of ASCII
    CHECK(SafeModName(std::string(60, 'x') + korean).size() == 40 + 7);

    if (failures) {
        std::printf("mod_name_test: %d failures\n", failures);
        return 1;
    }
    std::printf("mod_name_test: ok\n");
    return 0;
}
