// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// The check of every game the library asked for: what it is told, and the one cut by closing NXDock,
// which goes on with the games left.
#include "verify_round.hpp"

#include <cstdio>

using namespace nxdock;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main(int argc, char** argv) {
    const std::string path = std::string(argc > 1 ? argv[1] : ".") + "/verify-round.txt";
    const std::string url = "http://192.168.1.20:3000";
    ForgetVerifyRound(path);

    VerifyRound r;
    r.url = url;
    r.when = 1000000;
    r.apps = {0x0100000000010000, 0x0100000000020000, 0x0100000000030000};
    CHECK(VerifyRoundJson(r, true) == "{\"done\":0,\"total\":3,\"running\":true,\"bad\":[]}");
    r.at = 2;
    r.bad[0x0100000000020000] = {"Made-up \"Quest\"\n2", {"Game", "v1.0.1"}, false};
    r.bad[0x0100000000010000] = {"Other", {}, true};
    CHECK(VerifyRoundJson(r, false, "cut") ==
          "{\"done\":2,\"total\":3,\"running\":false,\"stopped\":\"cut\",\"bad\":["
          "{\"titleId\":\"0100000000010000\",\"name\":\"Other\",\"parts\":[],\"failed\":true},"
          "{\"titleId\":\"0100000000020000\",\"name\":\"Made-up \\\"Quest\\\"\\u000a2\",\"parts\":[\"Game\",\"v1.0.1\"]}]}");

    // written down and read again, with what it found
    VerifyRound back;
    CHECK(!LoadVerifyRound(path, url, r.when, back));
    CHECK(SaveVerifyRound(path, r));
    CHECK(LoadVerifyRound(path, url, r.when + 60, back));
    CHECK(back.at == 2 && back.apps == r.apps && back.Left() && back.bad.size() == 2);
    CHECK(back.bad[0x0100000000020000].name == "Made-up \"Quest\" 2" && back.bad[0x0100000000020000].parts.size() == 2);
    CHECK(back.bad[0x0100000000010000].failed && back.bad[0x0100000000010000].parts.empty());
    // written again over itself
    r.at = 1;
    CHECK(SaveVerifyRound(path, r) && LoadVerifyRound(path, url, r.when, back) && back.at == 1 && !back.asked);
    r.asked = true;
    CHECK(SaveVerifyRound(path, r) && LoadVerifyRound(path, url, r.when, back) && back.asked);

    // of another library, older than a week, or with nothing left: not gone on with
    CHECK(!LoadVerifyRound(path, "http://192.168.1.21:3000", r.when, back));
    CHECK(!LoadVerifyRound(path, url, r.when + 8 * 24 * 3600, back));
    CHECK(LoadVerifyRound(path, url, r.when - 30 * 24 * 3600, back)); // a clock put back
    VerifyRound ended = r;
    ended.at = 3;
    CHECK(!ParseVerifyRound(FormatVerifyRound(ended), url, r.when, back));

    // cut halfway or broken: not read, and the one beside it is when the card was pulled out between both
    const std::string text = FormatVerifyRound(r);
    for (size_t n = 0; n < text.size(); n++) CHECK(!ParseVerifyRound(text.substr(0, n), url, r.when, back));
    CHECK(!ParseVerifyRound("at\t1\napp\t0100000000010000\nend\n", url, r.when, back));
    CHECK(std::rename(path.c_str(), (path + ".new").c_str()) == 0);
    CHECK(LoadVerifyRound(path, url, r.when, back) && back.at == 1);
    ForgetVerifyRound(path);
    CHECK(!LoadVerifyRound(path, url, r.when, back));

    if (failures) {
        std::printf("verify_round_test: %d failures\n", failures);
        return 1;
    }
    std::printf("verify_round_test: ok\n");
    return 0;
}
