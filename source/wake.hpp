// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Waking the computer of the library with Wake-on-LAN (E7 of the ideas of 18/11, option A of the
// visual test of 13/12): the library app tells its MAC address in the catalog, NXDock keeps it, and
// when the app does not answer it sends the "magic packet" (six 0xFF bytes and the address sixteen
// times) to the broadcast of the network, which a sleeping network card set to wake listens for.
#pragma once

#include <array>
#include <string>

namespace nxdock::wake {

// The six bytes of "aa:bb:cc:dd:ee:ff" (or with dashes); false for anything else, or all zero.
bool ParseMac(const std::string& text, std::array<unsigned char, 6>& out);
// The magic packet of an address: 102 bytes.
std::array<unsigned char, 102> MagicPacket(const std::array<unsigned char, 6>& mac);
// Sends it to the broadcast of this network and the general one, on ports 9 and 7: four small
// datagrams, at once (no wait, it is called from the frame). False when the address is not one or
// nothing could be sent.
bool Send(const std::string& mac);

} // namespace nxdock::wake
