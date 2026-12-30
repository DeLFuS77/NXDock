// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "cable.hpp"

namespace nxdock::cable {

// The console as a serial port on its USB port (usb:ds, CDC-ACM), whose driver every computer has:
// nothing has to be installed on Windows. The port is one for the whole program: MTP and this
// never run at once.
class UsbPort final : public Port {
public:
    static constexpr uint16_t kVendor = 0x057E, kProduct = 0x3E50; // the ones SLMW looks for

    ~UsbPort() override;
    bool Start();
    // frees the port: only once nobody reads nor writes
    void End();
    // waits until a computer has the port open, and makes it ready for a new session; false once
    // Quit is called
    bool WaitOpen();
    // from another thread: WaitOpen, Read and Write fail from then on, until Start
    void Quit();

    bool Read(void* buf, size_t size, size_t* got) override;
    bool Write(const void* buf, size_t size) override;
    void Stop() override { m_stop = true; } // of this session

private:
    bool Transfer(bool in, void* buf, size_t size, size_t* done);
    bool Alive() const;
    void Control();
    static void ControlThread(void* self);

    std::atomic<bool> m_quit{false}, m_stop{false};
    std::atomic<bool> m_closed{false};  // the computer told that it closed the port
    std::atomic<unsigned> m_closes{0};  // how many times: closed and opened again is another session
    unsigned m_session = 0;
    bool m_started = false, m_listening = false;
    unsigned char* m_buffer = nullptr;  // what is written
    unsigned char* m_control = nullptr; // the data of the control requests, on a page of its own
};

} // namespace nxdock::cable
