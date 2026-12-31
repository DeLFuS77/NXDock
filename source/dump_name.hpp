// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <string>

namespace nxdock {

// How the dumps are named: a text with labels, the ones of the names of files of the library app,
// so the same text gives the same name on both. Tested on the computer (tests/dump_name_test.cpp).
//   {TITLE_NAME}  the name of the game        {TITLE_ID}  its title ID
//   {VERSION}     the version as a number     {TYPE}      BASE, UPD or DLC
//   {VERSION_TXT} the version as the game shows it (1.2.0); a DLC has none
inline constexpr const char* kDumpNames[] = {
    "{TITLE_NAME} [{TITLE_ID}][v{VERSION}]", // the first is the one of always
    "{TITLE_NAME} - {VERSION_TXT} [{TITLE_ID}][v{VERSION}][{TYPE}]",
    "{TITLE_NAME} - {VERSION_TXT} [{TYPE}]",
    "{TITLE_NAME} [{TITLE_ID}]",
};
inline constexpr int kDumpNameCount = int(sizeof(kDumpNames) / sizeof(kDumpNames[0]));

// What a dump is, for its name.
struct DumpNameOf {
    std::string game;
    unsigned long long id = 0;
    unsigned version = 0;
    unsigned char type = 0;   // NcmContentMetaType: 0x80 the game, 0x81 an update, 0x82 a DLC
    std::string version_text; // empty: not known, and what goes with it is left out
    std::string id_text;      // in place of the title ID, for an example
};

// The name of a dump, without its extension, always one a FAT32 disk takes. A DLC keeps its title
// ID with any text: a game has several, and nothing else tells them apart. game_max shortens the
// name of the game to that many characters, for a screen (0: whole).
std::string DumpName(const std::string& text, const DumpNameOf& of, int game_max = 0);

// Whether a text can name a dump: with the game or its title ID in it.
bool DumpNameValid(const std::string& text);
// What was typed as a text of one's own, without spaces around nor the extension.
std::string CleanDumpText(std::string text);
// Its place in kDumpNames; kDumpNameCount for one of one's own.
int DumpNameIndex(const std::string& text);
// Whether it needs the version as the game shows it, which is read from the game.
bool DumpNameNeedsText(const std::string& text);

} // namespace nxdock
