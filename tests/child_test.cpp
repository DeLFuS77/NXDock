// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The parental controls: its file, its PIN, what the library answers about the games asked for, and the Album
// without the homebrew menu in override_config.ini.
#include "child.hpp"
#include "hbl_ini.hpp"

#include <cstdio>
#include <cstring>

extern "C" unsigned char* SHA256(const unsigned char* d, size_t n, unsigned char* md);

using namespace nxdock;

namespace {
int g_failed = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_failed++;
    }
}
void Sha(const std::uint8_t* d, std::size_t n, std::uint8_t out[32]) {
    std::uint8_t digest[32];
    SHA256(d, n, digest);
    std::memcpy(out, digest, 32);
}
// hidden gives `hidden`, and shown again gives `back`
void Album(const char* what, const std::string& ini, const std::string& hidden, const std::string& back) {
    Check(ReadAlbumHbl(ini).opens, what);
    const std::string h = SetAlbumHbl(ini, false);
    if (h != hidden) std::printf("got: %s\n", h.c_str());
    Check(h == hidden && !ReadAlbumHbl(h).opens && SetAlbumHbl(h, false) == h, what);
    const std::string b = SetAlbumHbl(h, true);
    if (b != back) std::printf("got back: %s\n", b.c_str());
    Check(b == back && ReadAlbumHbl(b).opens && SetAlbumHbl(b, true) == b, what);
}
} // namespace

int main() {
    const std::uint8_t random[16] = {1, 2, 3, 250, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    ChildPrefs p;
    Check(!PinMatches(p, "0000", Sha), "no PIN takes none");
    for (const char* bad : {"", "123", "12345", "12a4", "1 23"}) Check(!PinGood(bad), "a PIN that is not four digits");
    SetPin(p, "12345", random, Sha);
    Check(!p.HasPin(), "a bad PIN is not set");
    p.fails = 4;
    SetPin(p, "0420", random, Sha);
    Check(p.HasPin() && p.fails == 0 && PinMatches(p, "0420", Sha), "the PIN set is taken");
    Check(!PinMatches(p, "0421", Sha) && !PinMatches(p, "", Sha), "another is not");
    Check(ChildText(p).find("0420") == std::string::npos, "the PIN is not in the file");
    p.on = true;
    p.ask = false;
    p.chosen = true;
    p.games = {0x0100000000010000ULL, 0x0100ABCDEF012000ULL};
    p.fails = 3;
    const ChildPrefs q = ParseChild(ChildText(p));
    Check(q.on && !q.ask && q.chosen && q.games == p.games && q.fails == 3 && PinMatches(q, "0420", Sha), "the file read back");
    Check(q.Shows(0x0100000000010000ULL) && !q.Shows(0x0100000000020000ULL), "only the games chosen");
    Check(!ParseChild("").on && ParseChild("").ask, "no file: off");
    Check(!ParseChild("on=1\n").on, "on with no PIN is off");
    Check(!ParseChild("on=1\nsalt=00\npin=11\n").on, "a PIN cut half way is off");
    Check(ParseChild("on=1\r\nask=0\r\ngame=zz00000000000000\r\n").games.empty(), "a game that is no ID");
    std::string crlf;
    for (const char c : ChildText(p)) crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
    Check(ParseChild(crlf).on && PinMatches(ParseChild(crlf), "0420", Sha), "saved by Notepad");
    Check(!PinWaits(4) && PinWaits(5) && PinWaits(6), "a minute after five");

    std::map<unsigned long long, AskState> asks{{1, AskState::Waiting}};
    Check(!ParseAsks("nothing", asks) && !ParseAsks("{\"a\":1}", asks) && asks.size() == 1, "not an answer: as it was");
    Check(ParseAsks(R"({"asks":[{"titleId":"0100000000010000","state":"waiting"},{"titleId":"0100000000020000","state":"accepted"},)"
                    R"({"titleId":"0100000000030000","state":"declined"},{"titleId":"01","state":"waiting"},{"titleId":"0100000000040000","state":"new"},{}]})", asks) &&
              asks.size() == 3 && asks[0x0100000000010000ULL] == AskState::Waiting && asks[0x0100000000020000ULL] == AskState::Accepted &&
              asks[0x0100000000030000ULL] == AskState::Declined, "the games asked for");
    Check(ParseAsks("{\"asks\":[]}", asks) && asks.empty(), "none asked for");

    Album("no file", "", "[hbl_config]\noverride_key_0=R\n", "[hbl_config]\noverride_key_0=!R\n");
    Album("the template, all commented out", "[hbl_config]\r\n; program_id_0=010000000000100D\r\n; override_key_0=!R\r\n\r\n[default_config]\r\n; override_key=!L",
          "[hbl_config]\r\noverride_key_0=R\r\n; program_id_0=010000000000100D\r\n; override_key_0=!R\r\n\r\n[default_config]\r\n; override_key=!L",
          "[hbl_config]\r\noverride_key_0=!R\r\n; program_id_0=010000000000100D\r\n; override_key_0=!R\r\n\r\n[default_config]\r\n; override_key=!L");
    Album("the key of another section stays", "[default_config]\noverride_key=!L\n[HBL_config]\noverride_key = !R ; note\n",
          "[default_config]\noverride_key=!L\n[HBL_config]\noverride_key = R ; note\n", "[default_config]\noverride_key=!L\n[HBL_config]\noverride_key = !R ; note\n");
    Album("the Album with another number", "[hbl_config]\nprogram_id_0=0100000000001000\noverride_key_0=!X\nprogram_id_2=010000000000100d\noverride_key_2=!L\n",
          "[hbl_config]\nprogram_id_0=0100000000001000\noverride_key_0=!X\nprogram_id_2=010000000000100d\noverride_key_2=L\n",
          "[hbl_config]\nprogram_id_0=0100000000001000\noverride_key_0=!X\nprogram_id_2=010000000000100d\noverride_key_2=!L\n");
    Album("a section with no end of line", "[hbl_config]", "[hbl_config]\noverride_key_0=R\n", "[hbl_config]\noverride_key_0=!R\n");
    Check(ReadAlbumHbl("[hbl_config]\noverride_key_0=!R\n").key == "R" && ReadAlbumHbl("[hbl_config]\noverride_key=L\n").key == "L", "the button");
    const std::string other = "[hbl_config]\nprogram_id_0=0100000000001000\n";
    Check(!ReadAlbumHbl(other).opens && ReadAlbumHbl(other).key.empty() && SetAlbumHbl(other, false) == other, "an Album that never opens it");

    std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
