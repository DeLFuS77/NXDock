// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Small text files of the SD card written safely (01/12): read whole, written to a .nxdock-tmp
// beside them and only then put in place, with a copy of what was there kept as .nxdock-bak when
// asked; the folders made on the way. As system_settings.ini is written for USB 3.0.
#pragma once

#include <string>

namespace nxdock::sdfile {

bool Exists(const std::string& path);
// false when it is not there or cannot be read
bool Read(const std::string& path, std::string& out);
// `backup`: the file there before is copied to <path>.nxdock-bak first (the first time only, so
// the copy is of the file as NXDock found it). An unreadable file there is never written over.
bool Write(const std::string& path, const std::string& text, bool backup);
// Takes the file away; true when it is gone (or was not there).
bool Remove(const std::string& path);
// The folders of a path, made when missing ("sdmc:/a/b/c.txt" makes sdmc:/a and sdmc:/a/b).
void MakeDirsFor(const std::string& path);

} // namespace nxdock::sdfile
