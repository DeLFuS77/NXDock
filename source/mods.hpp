// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <string>
#include <vector>

namespace nxdock {

// Cheats and mods (10A). Cheats come from the library app (it keeps switch-cheats-db) for the
// version installed, and go to atmosphere/contents/<title ID>/cheats/<build ID>.txt. Mods are
// .zip packages on the SD card; what NXDock writes of each is written down, and removing takes
// away only that.

// Where a file of a mod package goes inside atmosphere/contents/<title ID>/ ("romfs/…",
// "exefs/…", "cheats/…"), or empty when it is not for this game. Packages come as
// atmosphere/contents/<id>/…, contents/<id>/…, <id>/…, a folder with romfs/exefs inside, or
// romfs/exefs at the top.
std::string ModTarget(const std::string& entry, unsigned long long title_id);

// The packages of a game: sdmc:/switch/NXDock/mods/<title ID>/*.zip, and any zip in mods/ that
// has files for it.
struct ModPackage {
    std::string name, path; // name: the file's, without .zip
    std::string title;      // the name shown: the library's own for one it sent (#15), else `name`
    int files = 0;
    unsigned long long bytes = 0;
    bool on = false; // its files are in place (its list is there)
    std::string over;         // the mod it went over (#14), by its safe name (ModTitleOf), or empty
    bool over_before = false; // it went over files that were there before any mod
};
std::vector<ModPackage> ModPackages(const std::string& mods_dir, const std::string& state_dir, unsigned long long title_id);

// The mark of a zip that came from the library, beside its state files: "library" and, on the
// next line, its name in the library (#15). `file` is the name of the zip on the card, with .zip.
std::string ModMarkPath(const std::string& state_dir, unsigned long long title_id, const std::string& file);
// A zip the library sends, in `game_dir` (mods/<title ID>): the name it has on the card (its safe
// name, or its own when it came before under it), and whether it is to be offered (#17): not when
// it is here with its size, nor when a zip of the user's own has its name.
std::string LibraryZipFile(const std::string& game_dir, const std::string& name);
bool LibraryZipWanted(const std::string& game_dir, const std::string& state_dir, unsigned long long title_id, const std::string& file,
                      unsigned long long size);
// errno of the last InstallMod that failed on this thread, read where it failed (#15).
int ModErrno();

// The name shown of a package known by its safe name (an owner of .over, ModsOver): its title
// when it is among `pkgs`, else the safe name itself.
const std::string& ModTitleOf(const std::vector<ModPackage>& pkgs, const std::string& key);

// What a package would write over: whose files (another mod, or files there before any mod) and
// how many.
struct ModConflict {
    std::string owner;   // the first mod it goes over, by safe name; empty when only files there before
    int files = 0;
    bool before = false; // some were there before any mod
};
// Puts the files of a package in place under `contents_dir` (atmosphere/contents/<id>), and
// writes down which. When a file is already there and is not one of its own (another mod, or one
// there before), it fails without writing, `conflict` says which and `found` whose; with `over`
// it goes over them (#14): a copy of each is kept and written down, and comes back when it goes.
bool InstallMod(const ModPackage& pkg, unsigned long long title_id, const std::string& contents_dir, const std::string& state_dir,
                std::string& conflict, bool over = false, ModConflict* found = nullptr);
// Takes away what the package put, and the folders left empty; the files it went over come back.
// Files another package went over in turn stay, as that one's.
bool RemoveMod(const ModPackage& pkg, unsigned long long title_id, const std::string& contents_dir, const std::string& state_dir);
// The packages turned on over this one (#14), by safe name: they go off first when it goes off.
std::vector<std::string> ModsOver(const std::string& state_dir, unsigned long long title_id, const std::string& pkg);

// What stops working when a game goes from one build to another (19A): its cheat files when none
// is for the new build, IPS patches of exefs_patches made for the old build, and the exefs files
// of its mods (made for one version). `atmosphere` is sdmc:/atmosphere (a folder on the
// computer in the tests). Builds are 16 (or more) hexadecimal digits; an empty new build tells
// nothing, an empty old one counts what is not for the new.
struct ModsAtRisk {
    int cheats = 0;     // cheat files, none of them for the new build
    int patches = 0;    // exefs_patches/*/<old build>.ips
    bool exefs = false; // contents/<id>/exefs has files
    bool Any() const { return cheats || patches || exefs; }
};
ModsAtRisk ModsAtRiskFor(const std::string& atmosphere, unsigned long long title_id, const std::string& old_build,
                         const std::string& new_build);

// The build ID the library sends with its cheats, made a file name: exactly 16 hexadecimal
// digits, in capitals. Anything else gives an empty string, so a reply like "../../../../XXXX"
// never leaves the cheats folder.
std::string CheatBuild(const std::string& build);

// sdmc:/switch/NXDock/mods and its state folder, and sdmc:/atmosphere/contents/<id>.
std::string ModsDir();
std::string ModsStateDir();
std::string ContentsDir(unsigned long long title_id);

} // namespace nxdock
