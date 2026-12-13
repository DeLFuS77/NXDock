// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Wake-on-LAN: the MAC address as the library app writes it, and the magic packet made of it.
#include "wake.hpp"

#include <cstdio>

using namespace nxdock;

static int failures = 0;
static void Expect(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

int main() {
    std::array<unsigned char, 6> m{};
    Expect(wake::ParseMac("a4:bb:6d:01:2f:Ee", m) && m[0] == 0xA4 && m[5] == 0xEE, "an address with colons, any case");
    Expect(wake::ParseMac("A4-BB-6D-01-2F-EE", m) && m[2] == 0x6D, "an address with dashes");
    Expect(!wake::ParseMac("00:00:00:00:00:00", m), "all zero is not one");
    Expect(!wake::ParseMac("a4:bb:6d:01:2f", m), "too short");
    Expect(!wake::ParseMac("a4:bb:6d:01:2f:eg", m), "not hexadecimal");
    Expect(!wake::ParseMac("a4bb6d012fee00000", m), "no separators");
    Expect(!wake::ParseMac("", m), "empty");
    wake::ParseMac("01:23:45:67:89:ab", m);
    const auto p = wake::MagicPacket(m);
    bool head = true, body = true;
    for (int i = 0; i < 6; i++) head = head && p[size_t(i)] == 0xFF;
    for (int r = 0; r < 16; r++)
        for (int i = 0; i < 6; i++) body = body && p[size_t(6 + r * 6 + i)] == m[size_t(i)];
    Expect(p.size() == 102 && head && body, "the magic packet: six 0xFF, then the address sixteen times");
    if (failures) return 1;
    std::printf("wake: all passed\n");
    return 0;
}
