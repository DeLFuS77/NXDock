// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The parental controls: NXDock shows only Play and Ask until a grown-up writes a PIN of four digits. What
// it keeps is in a file of its own, sdmc:/config/NXDock/child.ini: a forgotten PIN is taken away by
// deleting that file on a computer. Only the text of the file and the PIN are worked on here, so it
// is tested on the computer (app_child.cpp draws it and reads the file).

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace nxdock {

struct ChildPrefs {
    bool on = false;        // in use; never without a PIN
    std::string salt, hash; // of the PIN, which is never written down itself
    bool ask = true;        // the child can ask the library for games
    bool chosen = false;    // only the games in `games` are shown, else every one
    std::set<unsigned long long> games;
    int fails = 0;          // wrong PINs in a row, kept so that opening NXDock again does not forget them

    bool HasPin() const { return salt.size() == 32 && hash.size() == 64; }
    bool Shows(unsigned long long app) const { return !chosen || games.count(app) > 0; }
};

// The file read: a line not known is left out, and a mode with no PIN (a file cut half way, or
// changed by hand) is off, never locked for good.
ChildPrefs ParseChild(const std::string& text);
std::string ChildText(const ChildPrefs& p);

using Sha256Fn = void (*)(const std::uint8_t* data, std::size_t size, std::uint8_t out[32]);
// Four digits, and nothing else.
bool PinGood(const std::string& pin);
// `random`: 16 bytes for the salt.
void SetPin(ChildPrefs& p, const std::string& pin, const std::uint8_t random[16], Sha256Fn sha);
bool PinMatches(const ChildPrefs& p, const std::string& pin, Sha256Fn sha);

// After five wrong PINs, and after each one more, a minute with none taken.
inline constexpr int kPinTries = 5;
inline constexpr double kPinWait = 60;
inline bool PinWaits(int fails) { return fails >= kPinTries; }

// What the library says of the games asked for (/install/asks), by the ID of the game.
enum class AskState { None, Waiting, Accepted, Declined };
// false when it is not such an answer; `out` is then left as it was. Tested on the computer.
bool ParseAsks(const std::string& json, std::map<unsigned long long, AskState>& out);

} // namespace nxdock
