// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// What NXDock writes for Atmosphère (the study of installers of 01/12, all the recommended options):
// the language and region a game opens in (atmosphere/contents/<id>/config.ini), which cheats start
// on (cheats/toggles.txt), the servers of Nintendo blocked in its hosts file, and whether the
// Atmosphère in use is too old for what the firmware needs. Only text in and text out here, so the
// computer tests it; the files are read and written by the screens.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace nxdock::atmos {

// ---- the language a game opens in (1A) ----

// The languages of a game, as its control data (NACP) numbers them (0 American English … 15
// Brazilian Portuguese), with the code Atmosphère reads in override_language and the name of each
// in its own language.
struct Language {
    int index;
    const char* code;
    const char* name;
};
const std::vector<Language>& Languages();
const Language* LanguageByCode(const std::string& code);
// The languages a game has, from the bits of supported languages of its NACP (0x302C); when the
// game says none, every language.
std::vector<int> GameLanguages(unsigned supported);

// An .ini as Atmosphère reads it: a value of a key of a section, set or taken away, with the rest
// of the file as it was (its other sections, keys, comments and line ends).
std::string IniGet(const std::string& text, const std::string& section, const std::string& key);
std::string IniSet(const std::string& text, const std::string& section, const std::string& key, const std::string& value);
std::string IniRemove(const std::string& text, const std::string& section, const std::string& key);
// Nothing left but empty lines and the header of an empty section: the file can go.
bool IniEmpty(const std::string& text);

// ---- the cheats that start on (4A) ----

// The names of the cheats of a file of cheats (each [name]; neither the {master} code nor the line
// that names the game is one).
std::vector<std::string> CheatNames(const std::string& text);
// toggles.txt: each cheat with true or false, in the order given.
std::string TogglesText(const std::vector<std::pair<std::string, bool>>& cheats);
// toggles.txt with these cheats set and every other entry it had kept as it was: the file is one
// per game, for every file of cheats of every version, the user's own too.
std::string MergeToggles(const std::string& old, const std::vector<std::pair<std::string, bool>>& cheats);
// What a toggles.txt says of each cheat; a cheat it does not name keeps `fallback`.
std::vector<bool> ReadToggles(const std::string& toggles, const std::vector<std::string>& names, bool fallback);

// ---- the servers of Nintendo blocked (6A) ----

// The lines NXDock adds, between two marks of its own so they are taken away alone.
const char* HostsBlockLines();
bool HostsHasBlock(const std::string& text);
std::string HostsWithBlock(const std::string& text);
std::string HostsWithoutBlock(const std::string& text);
// The hosts file Atmosphère reads now: the first that exists of emummc_<id>.txt and emummc.txt
// (sysmmc.txt on the internal memory), then default.txt. `write` is the one NXDock changes: the
// specific one when it exists, a new one otherwise (never default.txt, which serves the
// internal memory too); `seed` says that a new one starts as a copy of default.txt.
struct HostsFiles {
    std::string read, write;
    bool seed = false;
};
HostsFiles PickHosts(const std::string& dir, bool emummc, int emummc_id, const std::function<bool(const std::string&)>& exists);
// The id of emuMMC in the text of emuMMC/emummc.ini ("id=0x0000"), -1 when it has none.
int EmummcId(const std::string& ini);

// ---- an Atmosphère too old (5A) ----

// Firmware 23 changed the DNS and the way games read their data: Atmosphère 1.12.0 neither applies
// the hosts file nor loads mods of romfs there; 1.12.1 does. `firmware` as the system gives it
// (major << 26 | minor << 20 | micro << 16).
bool MissesFirmware23Fixes(unsigned firmware, unsigned ams_major, unsigned ams_minor, unsigned ams_micro);

} // namespace nxdock::atmos
