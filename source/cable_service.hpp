// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "cable.hpp"

#include <atomic>
#include <thread>

namespace nxdock::cable {

// A port that is made and let go: the USB one of the console (cable_usb.hpp), or a pretend one.
class Plug : public Port {
public:
    virtual bool Start() = 0;
    // frees the port: only once nobody reads nor writes
    virtual void End() = 0;
    // waits until a computer has the port open, and makes it ready for a new session; false once
    // Quit is called
    virtual bool WaitOpen() = 0;
    // from another thread: WaitOpen, Read and Write fail from then on, until Start
    virtual void Quit() = 0;
    // whether there is a computer at the other end, as last seen; from any thread
    virtual bool Plugged() const = 0;
};

enum class Line {
    Off,     // the port is not used
    Failed,  // it could not be made: something else has it
    Loose,   // no computer at the other end
    Plugged, // a computer, and no library that answers
    Ready,   // the library answers
};

// Keeps the port made and a session on it while the library goes over the cable, and gives the
// session to the requests (cable_http.hpp). All of it is called from one thread, the one that draws.
class Service {
public:
    explicit Service(Plug& plug) : m_plug(plug) {}
    ~Service() { Stop(); }

    void Start(); // returns at once
    // the requests in flight fail, and the port is free once it returns: in a moment, never what
    // they would have waited
    void Stop();
    bool Started() const { return m_thread.joinable(); }
    Line Now() const;

private:
    void Run();

    Plug& m_plug;
    Session m_session;
    std::thread m_thread;
    std::atomic<bool> m_quit{false}, m_failed{false};
};

} // namespace nxdock::cable
