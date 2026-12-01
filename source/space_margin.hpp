// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <algorithm>

namespace nxdock {

// What a work leaves free on a storage, so it is never filled up: 2 % of its size, at least 64 MB
// (also when the size is not known) and at most 1 GB, so a large card does not hold back gigabytes.
inline constexpr unsigned long long kMinRoomMargin = 64ull << 20;
inline constexpr unsigned long long kMaxRoomMargin = 1ull << 30;

constexpr unsigned long long RoomMargin(long long total_bytes) {
    if (total_bytes <= 0) return kMinRoomMargin;
    return std::clamp((unsigned long long)total_bytes / 50, kMinRoomMargin, kMaxRoomMargin);
}

} // namespace nxdock
