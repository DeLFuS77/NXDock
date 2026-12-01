// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// The shops that answer on the network (7A of 01/12): an answer of Ownfoil, AeroFoil or the library
// app read with the address it came from; anything else ignored. And the address away from home
// kept with the shop.
#include "shop.hpp"
#include "shop_find.hpp"

#include <cstdio>
#include <string>

using namespace nxdock;

static int failed = 0;
static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        failed++;
    }
}

int main(int argc, char** argv) {
    FoundShop f;
    Check(ParseShopAnswer(R"({"magic":"OWNFOIL","uid":"0123abcd-0000-0000-0000-000000000001","name":"Home","version":"2.5.0","port":8465,"public":false})",
                          "192.168.1.20", f),
          "an answer of a shop");
    Check(f.url == "http://192.168.1.20:8465/" && f.name == "Home" && f.version == "2.5.0" && f.needs_login, "its address, name and login");
    FoundShop g;
    Check(ParseShopAnswer(R"({"magic":"OWNFOIL","port":3000,"public":true})", "10.0.0.2", g) && g.name == "10.0.0.2" && !g.needs_login,
          "no name: the address");
    FoundShop h;
    Check(!ParseShopAnswer(R"({"magic":"OTHER","port":3000})", "10.0.0.2", h), "another magic");
    Check(!ParseShopAnswer(R"({"magic":"OWNFOIL","port":0})", "10.0.0.2", h), "no port");
    Check(!ParseShopAnswer("OWNFOIL_DISCOVER", "10.0.0.2", h), "not JSON (our own question)");
    FoundShop t;
    ParseShopAnswer(R"({"magic":"OWNFOIL","port":80,"name":"a\tb\nc"})", "1.2.3.4", t);
    Check(t.name == "a b c", "tabs and lines out of the name");

    // the address away from home, kept and read back; an old file without it reads as before
    const std::string path = std::string(argc > 1 ? argv[1] : "/tmp") + "/shops_find_test.ini";
    std::vector<ShopConfig> shops = {{"Home", "http://192.168.1.20:8465/", "u", "p", "pinA", "https://shop.example.net/", "pinB"}, {"Old", "http://x/", "", "", "", "", ""}};
    Check(SaveShops(path, shops), "saved");
    const auto back = LoadShops(path);
    Check(back.size() == 2 && back[0].away == "https://shop.example.net/" && back[1].away.empty(), "away read back");
    Check(back.size() == 2 && back[0].pin == "pinA" && back[0].away_pin == "pinB" && back[1].away_pin.empty(), "each address keeps the key of its own certificate");
    FILE* old = std::fopen(path.c_str(), "wb");
    std::fputs("Old\thttp://x/\tu\tp\tpin\n", old);
    std::fclose(old);
    const auto older = LoadShops(path);
    Check(older.size() == 1 && older[0].pin == "pin" && older[0].away.empty(), "a file of before");
    std::remove(path.c_str());

    if (failed) return 1;
    std::printf("shop_find_test: ok\n");
    return 0;
}
