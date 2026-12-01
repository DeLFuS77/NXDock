// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// What a work leaves free on a storage: 2 % of its size, between 64 MB and 1 GB.
#include "space_margin.hpp"

#include <cstdio>

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main() {
    constexpr long long MB = 1ll << 20, GB = 1ll << 30;
    CHECK(RoomMargin(-1) == 64ull * MB);        // not known
    CHECK(RoomMargin(0) == 64ull * MB);
    CHECK(RoomMargin(2 * GB) == 64ull * MB);    // 2 % is less than 64 MB
    CHECK(RoomMargin(26 * GB) == 26ull * GB / 50); // the internal memory: about 532 MB
    CHECK(RoomMargin(32 * GB) == 32ull * GB / 50);
    CHECK(RoomMargin(64 * GB) == 1ull * GB);    // 1.28 GB, held at 1 GB
    CHECK(RoomMargin(1024 * GB) == 1ull * GB);
    static_assert(RoomMargin(-1) == kMinRoomMargin);
    if (failures) {
        std::printf("space_margin_test: %d failures\n", failures);
        return 1;
    }
    std::printf("space_margin_test: ok\n");
    return 0;
}
