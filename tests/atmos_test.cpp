// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// What NXDock writes for Atmosphère (01/12): the language of a game in its config.ini with the rest
// kept, the cheats that start on in toggles.txt, the servers of Nintendo blocked in the right hosts
// file and taken away alone, and the Atmosphère too old for firmware 23.
#include "atmos.hpp"

#include <cstdio>
#include <set>
#include <string>

using namespace nxdock::atmos;

static int failed = 0;
static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        failed++;
    }
}

int main() {
    // ---- languages ----
    Check(Languages().size() == 16, "16 languages as the NACP has them");
    Check(LanguageByCode("JA") && LanguageByCode("JA")->index == 2, "a code in any case");
    Check(!LanguageByCode("xx"), "an unknown code");
    Check(GameLanguages(0).size() == 16, "a game that says none has every language");
    const auto some = GameLanguages((1u << 0) | (1u << 2) | (1u << 14));
    Check(some.size() == 3 && some[0] == 0 && some[1] == 2 && some[2] == 14, "the bits of the game, in order");

    // ---- the .ini ----
    Check(IniSet("", "override_config", "override_language", "ja") == "[override_config]\noverride_language=ja\n", "a new file");
    const std::string keys = "[override_config]\noverride_key=!R\n";
    Check(IniSet(keys, "override_config", "override_language", "ja") == "[override_config]\noverride_key=!R\noverride_language=ja\n",
          "added to the section, its other key kept");
    Check(IniSet("[override_config]\noverride_language=fr\n", "override_config", "override_language", "ja") ==
              "[override_config]\noverride_language=ja\n",
          "replaced, never twice");
    Check(IniSet("[Override_Config]\r\nOverride_Language = fr\r\n", "override_config", "override_language", "ja") ==
              "[Override_Config]\r\noverride_language=ja\r\n",
          "names in any case, CRLF kept");
    const std::string two = "[hbl]\nx=1\n\n[override_config]\noverride_key=!R\n\n[other]\ny=2\n";
    Check(IniSet(two, "override_config", "override_region", "usa") ==
              "[hbl]\nx=1\n\n[override_config]\noverride_key=!R\noverride_region=usa\n\n[other]\ny=2\n",
          "added at the end of its section, before the next");
    Check(IniSet("[hbl]\nx=1", "override_config", "override_language", "de") == "[hbl]\nx=1\n\n[override_config]\noverride_language=de\n",
          "a last line without its end");
    Check(IniGet(two, "OVERRIDE_CONFIG", "override_key") == "!R", "read back");
    Check(IniGet(two, "hbl", "override_key").empty(), "another section does not count");
    const std::string set = IniSet(keys, "override_config", "override_language", "ja");
    Check(IniRemove(set, "override_config", "override_language") == keys, "taken away, the rest as it was");
    Check(!IniEmpty(keys), "a key left: not empty");
    Check(IniEmpty(IniRemove("[override_config]\noverride_language=ja\n", "override_config", "override_language")),
          "only the header left: empty");
    Check(IniEmpty("; a comment\n\n"), "comments only: empty");

    // ---- cheats ----
    const std::string cheats = "{Master Code}\n04000000 00000000 00000000\n\n[Infinite money]\n04000000 1 2\n[Infinite lives] \n"
                               "04000000 1 2\r\n[60 FPS]\n";
    const auto names = CheatNames(cheats);
    Check(names.size() == 3 && names[0] == "Infinite money" && names[1] == "Infinite lives" && names[2] == "60 FPS", "names, not the master");
    Check(CheatNames("[Game 1.0.2 TID: 0100000000010000 BID: 22222222]\n[game bid: 22]\n[One]\n04 1 2\n[Two] BID: x\n") ==
              std::vector<std::string>({"One", "Two"}),
          "the line that names the game is not a cheat");
    Check(TogglesText({{"A", true}, {"B c", false}}) == "[A]\ntrue\n[B c]\nfalse\n", "toggles.txt as Atmosphère saves it");
    Check(MergeToggles("[Mine]\nfalse\r\n[A]\ntrue\n", {{"A", false}, {"New", true}}) == "[Mine]\nfalse\n[A]\nfalse\n[New]\ntrue\n",
          "toggles.txt merged: the user's own entries stay, ours set or added");
    Check(MergeToggles("", {{"A", true}}) == "[A]\ntrue\n", "toggles.txt merged into nothing");
    const auto back = ReadToggles("[Infinite lives]\nfalse\n[Gone]\ntrue\n[60 FPS]\n  ON \n", names, true);
    Check(back.size() == 3 && back[0] && !back[1] && back[2], "read back; one not named keeps the fallback");
    Check(ReadToggles("", names, false) == std::vector<bool>(3, false), "nothing: all the fallback");
    Check(CheatNames("[" + std::string(80, 'x') + "]\n")[0].size() == 63, "a long name cut as Atmosphère keeps it");

    // ---- hosts ----
    const std::string hosts = "# Nintendo telemetry servers\n127.0.0.1 receive-%.dg.srv.nintendo.net\n";
    const std::string blocked = HostsWithBlock(hosts);
    Check(HostsHasBlock(blocked) && !HostsHasBlock(hosts), "the block is found");
    Check(blocked.find("127.0.0.1 *nintendo.*") != std::string::npos, "the lines are in");
    Check(HostsWithBlock(blocked) == blocked, "never twice");
    Check(HostsWithoutBlock(blocked) == hosts, "taken away alone, the file as it was");
    Check(HostsWithoutBlock(HostsWithBlock("")) == "", "an empty file back to empty");
    const std::string crlf = "127.0.0.1 a.b\r\n";
    const std::string crlf_b = HostsWithBlock(crlf);
    Check(crlf_b.find("\r\n127.0.0.1 *nintendo.*\r\n") != std::string::npos, "CRLF kept");
    Check(HostsWithoutBlock(crlf_b) == crlf, "CRLF back as it was");
    const std::string mine = HostsWithBlock("127.0.0.1 x.y");
    Check(HostsWithoutBlock(mine + "127.0.0.1 added.after\n") == "127.0.0.1 x.y\n127.0.0.1 added.after\n", "lines added after it stay");

    std::set<std::string> files;
    const auto has = [&](const std::string& p) { return files.count(p) > 0; };
    auto f = PickHosts("H", true, 0, has);
    Check(f.read.empty() && f.write == "H/emummc.txt" && !f.seed, "nothing: a new emummc.txt");
    files = {"H/default.txt"};
    f = PickHosts("H", true, 0, has);
    Check(f.read == "H/default.txt" && f.write == "H/emummc.txt" && f.seed, "default.txt read, a copy written as emummc.txt");
    files = {"H/default.txt", "H/emummc.txt"};
    f = PickHosts("H", true, 0, has);
    Check(f.read == "H/emummc.txt" && f.write == "H/emummc.txt" && !f.seed, "emummc.txt changed in place");
    files = {"H/emummc.txt", "H/emummc_0003.txt"};
    f = PickHosts("H", true, 3, has);
    Check(f.write == "H/emummc_0003.txt", "the one of this emuMMC goes first");
    files = {"H/default.txt", "H/emummc.txt"};
    f = PickHosts("H", false, -1, has);
    Check(f.read == "H/default.txt" && f.write == "H/sysmmc.txt" && f.seed, "the internal memory: sysmmc.txt, never default.txt");
    Check(EmummcId("[emummc]\nenabled=1\nid=0x0003\n") == 3, "the id of emummc.ini");
    Check(EmummcId("[emummc]\nenabled=1\n") == -1, "no id");

    // ---- Atmosphère and firmware 23 ----
    const unsigned fw23 = 23u << 26, fw22 = 22u << 26 | 1u << 20;
    Check(MissesFirmware23Fixes(fw23, 1, 12, 0), "1.12.0 on 23.0.0");
    Check(!MissesFirmware23Fixes(fw23, 1, 12, 1), "1.12.1 is fine");
    Check(!MissesFirmware23Fixes(fw23 | 5u << 20, 1, 13, 0), "newer is fine");
    Check(!MissesFirmware23Fixes(fw22, 1, 11, 0), "firmware 22 does not need it");

    if (failed) return 1;
    std::printf("atmos_test: ok\n");
    return 0;
}
