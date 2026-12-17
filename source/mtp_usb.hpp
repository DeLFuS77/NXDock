// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "mtp_proto.hpp"

#include <atomic>

namespace nxdock::mtp {

// The console as an MTP device on its USB port (usb:ds): a "still image" interface (class 6,
// subclass 1, protocol 1) with a bulk pair and an interrupt endpoint, as file explorers expect.
// The setup follows libnx's usb_comms.c (ISC licence); transfers wait in short slices so a stop
// or a pulled cable ends them.
class UsbTransport final : public Transport {
public:
    ~UsbTransport() override;
    bool Start();
    // asks a transfer waiting to end, from another thread: Read and Write fail from then on
    void RequestStop() { m_stop = true; }
    // frees the port and its buffer: only once the thread that reads and writes has ended
    void Stop();
    bool Connected(); // configured by a computer
    // waits until a computer configures the console, or a stop
    bool WaitConnected();

    bool Read(void* buf, size_t size, size_t* got) override;
    bool Write(const void* buf, size_t size) override;
    bool WriteEnd() override;
    // an event to the computer on the interrupt endpoint (a storage added or removed), from any
    // thread; false when no computer took it in a short while
    bool Event(uint16_t code, uint32_t param);
    size_t PacketSize() const override { return m_packet; }
    void Waiting(bool for_command) override { m_for_command = for_command; }

private:
    bool Transfer(bool in, void* buf, size_t size, size_t* done);
    std::atomic<bool> m_started{false};
    std::atomic<bool> m_stop{false};
    bool m_for_command = false;
    size_t m_packet = 512;
    unsigned char* m_buffer = nullptr;
    unsigned char* m_event = nullptr; // its own buffer: the bulk one may be in use
};

} // namespace nxdock::mtp
