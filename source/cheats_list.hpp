// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// How many cheats each game installed has, asked to the library for all of them at once
// (POST /install/cheats), and the order of the list of games with it.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace nxdock {

struct GameCheats {
    int count = 0;           // for the version installed
    unsigned other = 0;      // without any, the newest version that has them
    bool Has() const { return count > 0; }
};

using CheatsOfGames = std::map<unsigned long long, GameCheats>;

// What is asked: each game with the version installed.
std::string CheatsAsk(const std::vector<std::pair<unsigned long long, unsigned>>& games);
// What the library answers; false when it is not that (a library from before it has no such page).
bool ReadCheatsOfGames(const std::string& json, CheatsOfGames& out);
// The places of `games` in the list: those with cheats for their version, those with cheats for
// another one, and the rest, each group in the order it had.
std::vector<int> CheatsFirst(const std::vector<unsigned long long>& games, const CheatsOfGames& known);

} // namespace nxdock
