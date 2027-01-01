// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "mtp_proto.hpp"
#include "space.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nxdock {

// How the files of the installed games are named (dump_name.hpp), from the next connection.
void MtpSetDumpName(const std::string& text);
// Where the folder of the games installed reads them from (the Installed tab's list, on its thread).
void MtpSetInstalled(std::function<std::vector<InstalledApp>()> installed);
// The folders of 8A after the usual ones, as `units` says (UiPrefs::mtp_units): 1 the games
// installed, 2 the saves, 4 the Album, 8 a USB disk. Read only, but for the folder "Mods & Cheats"
// of each game (17) and a zip dropped on a game in the saves, which restores it (18): a zip
// deleted there is only left out of the list, its save is never touched.
void MtpAddMore(std::vector<std::shared_ptr<mtp::Storage>>& storages, int units);
// What the computer deleted or renamed, in mtp.log, with a limit of lines for each connection; and
// the end of a connection.
void MtpNoteChange(const std::string& text);
void MtpNotesEnd();
// The Album unmounted and the zips of the saves taken away.
void MtpMoreStop();

} // namespace nxdock
