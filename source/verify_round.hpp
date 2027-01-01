// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <map>
#include <string>
#include <vector>

namespace nxdock {

// The check of every game the library asked for (P5): which games, how far it is and the damaged
// ones. Written down after each game, so one cut by closing NXDock goes on the next time instead of
// being lost, and the library is told of it again (#25). Tested on the computer.
struct VerifyRound {
    struct Bad {
        std::string name;
        std::vector<std::string> parts;
        bool failed = false; // not read to its end: not called sound
    };
    std::string url;     // the library that asked for it
    long long when = 0;  // when it was last written down
    std::vector<unsigned long long> apps;
    size_t at = 0;       // the one being checked: those before it are done
    std::map<unsigned long long, Bad> bad;
    bool asked = false;  // whether to go on was asked already, as NXDock opened: not asked twice
    bool Left() const { return at < apps.size(); }
};

// What the library is told of it (/install/verify/result). `stopped` says why it ended before its
// last game: "asked" or "cut"; null while it runs and when it ended by itself.
std::string VerifyRoundJson(const VerifyRound& r, bool running, const char* stopped = nullptr);

// The round as it is written down, and read again. False for what is not one, and for one with
// nothing left, of another library or older than a week: its games may have changed since.
std::string FormatVerifyRound(const VerifyRound& r);
bool ParseVerifyRound(const std::string& text, const std::string& url, long long now, VerifyRound& out);

constexpr const char* kVerifyRound = "sdmc:/switch/NXDock/verify-round.txt";
// Written beside it first: a card pulled out halfway leaves
// the one from before.
bool SaveVerifyRound(const std::string& path, const VerifyRound& r);
void ForgetVerifyRound(const std::string& path);
bool LoadVerifyRound(const std::string& path, const std::string& url, long long now, VerifyRound& out);

} // namespace nxdock
