// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "dump_name.hpp"

#include <string>

namespace nxdock {

// A library app NXDock was paired with.
struct LinkConfig {
    std::string url;    // the library app, e.g. http://192.168.1.10:3000
    std::string key;    // the console key the app gave when paired (or typed by hand)
    std::string id;     // the id of the app, to find it again if its address changes
    std::string name;   // the name of the key in the app, shown in Settings
    std::string app;    // the name of the app itself, said while it is not connected
    std::string pin;    // with https: the hash of the app's public key, taken when first linked
    std::string wake;   // the MAC address of the computer of the app, to wake it (wake.hpp)

    bool Linked() const { return !url.empty() && !key.empty(); }
};

// What NXDock keeps on the SD card, in sdmc:/config/NXDock/config.ini: the library in use.
// The key of the console is written there by NXDock itself and never shown on screen or logged.
struct Config : LinkConfig {
    // the library of the other way: the one of the USB cable and the one of the network are kept
    // apart, so going from one to the other asks for no new code
    LinkConfig other;
    bool light = false; // light theme

    // puts in use the library of the cable, or the one of the network: none when there is none
    void Prefer(bool cable);
    static Config Load();
    bool Save() const;
};

// How NXDock installs, in sdmc:/config/NXDock/install.ini.
struct InstallPrefs {
    int connections = 0;        // best of the last speed test (1, 2 or 4); 0: never measured
    bool download_test = false; // download_test=1: only download and check, nothing is written
    int share_installed = -1;   // share what is installed with the app: -1 not asked yet, 0 no, 1 yes
    // a file some tool changed (its header signature does not match, #10), with sigpatches: 0 refused,
    // 1 installed with a warning, 2 installed without one
    int modified = 1;

    static InstallPrefs Load();
    bool Save() const;
};

// How the interface behaves, in sdmc:/config/NXDock/ui.ini.
struct UiPrefs {
    bool wizard_done = false;   // the first-run wizard was shown (or skipped)
    bool wizard_music = true;   // the soft music of the wizard
    bool sounds = true;         // the sounds of the interface
    bool finish_effect = true;  // when the queue ends: notice, vibration and sound
    bool battery_notice = true; // a notice before installing with little battery and no charger
    int battery_level = 15;     // from which %
    bool compress_warned = false; // the window that Compress games is experimental was read (1.0)
    bool sigpatch_notice = true; // an orange line on the page of a game when no sigpatches are found (5B)
    bool connect = true;        // at start, connects to the library by itself; else a button does (#25)
    bool check_updates = true;  // at start, say how many updates the library has for what is installed
    bool saver = true;          // dims the screen after a while without touching anything while installing
    bool screen_off_auto = false; // turns the screen off when a long queue starts (11A)
    int anim = 0;               // the animations: 0 full, 1 gentle, 2 none
    bool save_copy = true;      // the saves copied before a change to a game (18A): to the library, or the SD card
    bool notify_done = true;    // the library app tells the phone when the queue ends (21A)
    int language = -1;          // -1: the console's; else an index of the languages NXDock speaks
    bool theme_auto = false;    // the theme follows the console's
    int style = 0;              // the style: 0 NXDock, 1 RuneStone, 2 Vampire, 3 Huntress (Settings › Look)
    int dest = 0;               // where the page of a game installs: 0 SD card, 1 internal memory, 2 ask each time
    int pick = 0;               // what the page of a game ticks: 0 what is missing, 1 the game only, 2 the game and its update
    int sort = 0;               // the order of the library: 0 A-Z, 1 size, 2 not installed first, 3 recent
    int library_size = 0;       // the covers of the library: 0 large (7 in a row), 1 medium (9), 2 small (12)
    int show_shortcuts = 0;     // In the console: the shortcuts of homebrew on the HOME menu shown too (off: games only)
    int console_size = 0;       // In the console, of the Installed tab: 0 list, 1 medium covers, 2 large covers
    int console_sort = 0;       // its order: 0 name, 1 size, 2 last played, 3 play time, 4 where it is (4A)
    int focus_view = 0;         // the game in focus in the library: 0 a band under the covers, 1 a panel on the right
    bool touch_rumble = true;   // a very short vibration when a touch does something (17A)
    std::string focus;          // the key of the game in focus in the library, for the next time
    // the tools of the study of 11/11
    bool self_update_notice = true;  // at start (at most once a day), say when a new NXDock is out (5A)
    long long self_update_checked = 0; // when that was last asked, seconds since 1970
    bool versions_list = true;        // what is missing for games not in the library, from titledb (6A)
    int mtp_units = 15;               // the folders the computer sees over MTP: 1 installed games, 2 saves, 4 album, 8 USB disk (8A)
    int save_auto_days = 0;           // copies of the saves every so many days, at start; 0 off (9A)
    long long save_auto_last = 0;     // when they were last made
    std::string save_auto_from;       // the save to go on with, when closing NXDock cut them (SaveKey)
    bool text_wrap = false;           // the text viewer of the explorer wraps long lines (20A)
    std::string dump_name = kDumpNames[0]; // how the dumps are named (dump_name.hpp)

    static UiPrefs Load();
    bool Save() const;
};

} // namespace nxdock
