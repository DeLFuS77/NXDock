// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// What the Album opens, in sdmc:/atmosphere/config/override_config.ini. Atmosphère opens the homebrew
// menu in its place unless R is held ("override_key_0=!R", also when the file says nothing); without
// the "!" it is the other way round: the photos, and the homebrew menu only while the button is held.
// Atmosphère reads the file each time something is opened, so it counts at once. Only the text is
// worked on here, so it is tested on the computer.

#include <string>

namespace nxdock {

struct AlbumHbl {
    bool opens = true; // the Album opens the homebrew menu with no button held
    std::string key;   // the button that turns it round ("R"), empty when no line of the file gives the Album
};
AlbumHbl ReadAlbumHbl(const std::string& ini);

// The file with the homebrew menu hidden behind its button, or back in the Album. Only the "!" of the
// lines of the Album changes, whichever its number (0 to 7), or one line is added to [hbl_config];
// every other byte stays, and new lines end as the file's own do. The key is always written, never
// taken away: Atmosphère keeps what it read last of a line that is gone.
std::string SetAlbumHbl(const std::string& ini, bool opens);

} // namespace nxdock
