// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// How many cheats each game has: what is asked, what comes back and the order of the list.
#include "cheats_list.hpp"

#include <cstdio>

static int failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failed++;
}

int main() {
    using namespace nxdock;
    Check(CheatsAsk({}) == "{\"games\":[]}", "no games");
    Check(CheatsAsk({{0x0100000000010000ull, 65536}, {0x01000000000A0000ull, 0}}) ==
              "{\"games\":[{\"titleId\":\"0100000000010000\",\"version\":65536},{\"titleId\":\"01000000000A0000\",\"version\":0}]}",
          "each game with its version");
    CheatsOfGames known;
    Check(ReadCheatsOfGames("{\"games\":[{\"titleId\":\"0100000000010000\",\"cheats\":24},"
                            "{\"titleId\":\"0100000000020000\",\"cheats\":0,\"others\":[0,131072,65536]},"
                            "{\"titleId\":\"0100000000030000\",\"cheats\":0,\"others\":[0]},"
                            "{\"titleId\":\"0100000000040000\",\"cheats\":0},{\"titleId\":\"zz\",\"cheats\":3},{\"cheats\":3},7]}",
                            known),
          "the answer is read");
    Check(known.size() == 3, "only the games with cheats for some version");
    Check(known[0x0100000000010000ull].count == 24 && known[0x0100000000010000ull].Has(), "how many for the version installed");
    Check(!known[0x0100000000020000ull].Has() && known[0x0100000000020000ull].other == 131072, "the newest of the other versions");
    Check(known[0x0100000000030000ull].other == 0, "only for the game without updates");
    Check(CheatsFirst({0x0100000000040000ull, 0x0100000000020000ull, 0x0100000000010000ull, 0x0100000000050000ull}, known) ==
              std::vector<int>({2, 1, 0, 3}),
          "first the ones with cheats, then the ones for another version, the rest as they were");
    Check(CheatsFirst({1, 2, 3}, {}) == std::vector<int>({0, 1, 2}), "nothing known: the same order");
    CheatsOfGames none = known;
    Check(!ReadCheatsOfGames("404 page not found\n", none) && none.empty(), "a library from before: nothing");
    Check(!ReadCheatsOfGames("{\"error\":\"x\"}", none), "an error is not an answer");
    Check(ReadCheatsOfGames("{\"games\":[]}", none) && none.empty(), "no game with cheats");
    if (failed) return 1;
    std::printf("cheats_list_test: ok\n");
    return 0;
}
