// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <switch.h>
#include <string>

namespace nxdock::net {

// Opened as an application (from a game with R held, or a forwarder) NXDock has plenty of
// memory and takes large TCP buffers; as an applet (from the Album) it has to keep them small.
bool IsAppletMode();

// Sockets with buffers sized for the mode, and curl. Call once at start and at exit.
bool Init();
void Exit();

// The largest TCP receive buffer asked for in this mode.
int ReceiveBuffer();

// Keeps the console awake, without sleep and without dimming, while one is held. They are
// counted: the console may sleep again only once the last one goes, so an install that ends does
// not let it sleep while MTP or a copy still runs (#21).
class Awake {
public:
    Awake();
    ~Awake();
    Awake(const Awake&) = delete;
    Awake& operator=(const Awake&) = delete;
};

// Keeps the CPU at its fast clock and the console awake while a transfer runs.
class Boost {
public:
    Boost();
    ~Boost();
    Boost(const Boost&) = delete;
    Boost& operator=(const Boost&) = delete;

private:
    Awake m_awake;
};

} // namespace nxdock::net
