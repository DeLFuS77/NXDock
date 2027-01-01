// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// The names of the dumps: the one of always as it was, the others with what each content has, and
// always a name a FAT32 disk takes, with the DLC of a game told apart.
#include "dump_name.hpp"

#include <cstdio>
#include <string>

using namespace nxdock;

static int failed = 0;
static void Is(const std::string& got, const std::string& want, const char* what) {
    if (got != want) {
        std::printf("FAIL %s: \"%s\", not \"%s\"\n", what, got.c_str(), want.c_str());
        failed++;
    }
}
static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        failed++;
    }
}

int main() {
    const DumpNameOf base{"Star Garden", 0x0100AB0012340000ull, 0, 0x80, "1.0.0", ""};
    const DumpNameOf update{"Star Garden", 0x0100AB0012340800ull, 131072, 0x81, "1.2.0", ""};
    const DumpNameOf dlc{"Star Garden", 0x0100AB0012341003ull, 65536, 0x82, "", ""};

    Is(DumpName(kDumpNames[0], base), "Star Garden [0100AB0012340000][v0]", "the one of always, a game");
    Is(DumpName(kDumpNames[0], dlc), "Star Garden [0100AB0012341003][v65536]", "the one of always, a DLC");
    Is(DumpName(kDumpNames[1], update), "Star Garden - 1.2.0 [0100AB0012340800][v131072][UPD]", "everything, an update");
    Is(DumpName(kDumpNames[1], dlc), "Star Garden [0100AB0012341003][v65536][DLC]", "everything, a DLC: no dash before nothing");
    Is(DumpName(kDumpNames[2], base), "Star Garden - 1.0.0 [BASE]", "short, a game");
    Is(DumpName(kDumpNames[2], update), "Star Garden - 1.2.0 [UPD]", "short, an update");
    Is(DumpName(kDumpNames[2], dlc), "Star Garden [DLC] [0100AB0012341003]", "short, a DLC keeps its ID");
    Is(DumpName(kDumpNames[3], update), "Star Garden [0100AB0012340800]", "only the ID");

    // the version could not be read: as if it was not in the text
    DumpNameOf unread = update;
    unread.version_text = "";
    Is(DumpName(kDumpNames[2], unread), "Star Garden [UPD]", "no version read");
    Is(DumpName("{TITLE_NAME} - {VERSION_TXT}", unread), "Star Garden", "a dash at the end");
    Is(DumpName("{VERSION_TXT} - {TITLE_NAME}", unread), "Star Garden", "a dash at the start");
    Is(DumpName("{TITLE_NAME} ({VERSION_TXT}) [{TYPE}]", unread), "Star Garden [UPD]", "brackets with nothing in");
    Is(DumpName("{TITLE_NAME} - {VERSION_TXT} - {TYPE}", unread), "Star Garden - UPD", "two dashes");

    // the names of games: with signs FAT32 refuses, dashes and brackets of their own, or none
    DumpNameOf odd = unread;
    odd.game = "Star: Garden / II - [Deluxe] ()";
    Is(DumpName(kDumpNames[2], odd), "Star Garden II - [Deluxe] () [UPD]", "the name of the game stays");
    odd.game = "{TITLE_ID} {VERSION_TXT}";
    Is(DumpName(kDumpNames[2], odd), "{TITLE_ID} {VERSION_TXT} [UPD]", "labels in the name of a game are only its name");
    odd.game = "";
    Is(DumpName(kDumpNames[2], odd), "0100AB0012340800 [UPD]", "a game with no name: its ID");
    odd.version_text = "1.0/b:2 ";
    odd.game = "Star Garden";
    Is(DumpName(kDumpNames[2], odd), "Star Garden - 1.0 b 2 [UPD]", "a version with signs");

    // a text of one's own, with labels only the library app has, and one that names nothing
    Is(DumpName("{TITLE_NAME} ({REGION}) {DLC_NAME} [{TYPE}]", base), "Star Garden [BASE]", "labels not known here");
    Is(DumpName("dump", base), "Star Garden [0100AB0012340000][v0]", "a text without game nor ID");
    Is(DumpName("", base), "Star Garden [0100AB0012340000][v0]", "no text");
    Is(DumpName("dumps/{TITLE_NAME}...", base), "dumps Star Garden", "no folders, no dots at the end");
    Check(DumpNameValid("{TITLE_ID}") && DumpNameValid("a {TITLE_NAME}") && !DumpNameValid("{VERSION}") && !DumpNameValid(""), "valid texts");
    Is(CleanDumpText("  {TITLE_NAME} v{VERSION}.NSP "), "{TITLE_NAME} v{VERSION}", "what was typed");
    Is(CleanDumpText("a\nb"), "a b", "one line");
    Check(DumpNameIndex(kDumpNames[2]) == 2 && DumpNameIndex("{TITLE_NAME}") == kDumpNameCount, "which one it is");
    Check(DumpNameNeedsText(kDumpNames[1]) && !DumpNameNeedsText(kDumpNames[0]), "which ones need the version of the game");

    // long names: shortened on a whole character, the rest of the name whole
    DumpNameOf lengthy = update;
    lengthy.game.clear();
    for (int i = 0; i < 120; i++) lengthy.game += "\xE6\x98\x9F";
    const std::string whole = DumpName(kDumpNames[1], lengthy);
    Check(whole.size() <= 200 && whole.ends_with(" - 1.2.0 [0100AB0012340800][v131072][UPD]"), "a very long name");
    Check((whole.find(" - ")) % 3 == 0, "cut between two characters");
    Is(DumpName(kDumpNames[3], lengthy, 2), "\xE6\x98\x9F\xE6\x98\x9F\xE2\x80\xA6 [0100AB0012340800]", "shortened for the screen");
    DumpNameOf example = update;
    example.id_text = "ID";
    Is(DumpName(kDumpNames[1], example), "Star Garden - 1.2.0 [ID][v131072][UPD]", "an example");

    if (failed) {
        std::printf("%d checks failed\n", failed);
        return 1;
    }
    std::printf("dump names: all passed\n");
    return 0;
}
