// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// The connections to Switch Library Manager Web over the USB cable, for a console without a
// network: what would be a connection each is a stream of one session on a serial port. The frames
// are the ones of internal/cable of its repository, which tells them whole (frame.go); the tests
// of both have the same bytes.
namespace nxdock::cable {

enum class Kind : uint8_t { Hello = 1, Welcome, Open, Data, Credit, Close, Ping, Pong, Pad, Bye };

constexpr size_t kHeader = 16;
constexpr size_t kGreeting = 28;
constexpr size_t kLargestData = 64 * 1024;  // of one frame
constexpr size_t kLargestOther = 256;       // of a frame that is not of a stream
constexpr size_t kWindow = 256 * 1024;      // what a stream keeps received and not read, on the console
constexpr size_t kOutgoing = 32 * 1024;     // and written and not sent
constexpr int kStreams = 16;                // at once: each has its two buffers only while it is open

uint32_t Crc(uint32_t crc, const void* data, size_t size); // as crc32 of zlib
void AppendFrame(std::vector<unsigned char>& to, Kind kind, uint16_t stream, const void* data, size_t size);
// what is written at once never ends in a whole packet, for nobody sends an empty one after it
void Pad(std::vector<unsigned char>& to);

// The serial port: the USB one of the console, or a pretend one in the tests. Read and Write are
// called from a thread each and fail once the port is closed, pulled or stopped.
class Port {
public:
    virtual ~Port() = default;
    // buf is on a page of its own, and size a whole number of packets
    virtual bool Read(void* buf, size_t size, size_t* got) = 0;
    virtual bool Write(const void* buf, size_t size) = 0;
    // ends the read and the write that wait, and the ones to come
    virtual void Stop() = 0;
};

class Session {
public:
    Session();
    ~Session();

    // carries the session of a port until the port ends; the streams can be used from any thread
    // meanwhile. nonce: 16 bytes that are others each time
    void Run(Port& port, const std::array<unsigned char, 16>& nonce);

    // whether the computer answered: streams can be opened
    bool Ready() const { return m_ready; }
    bool WaitReady(int ms);

    // a new stream, or -1: not ready, or too many at once
    int Open();
    // what is there, up to size bytes, once there is some: 0 at its end, -1 when it failed, kLater
    // when nothing came in the time given (0: does not wait, below: waits for ever)
    long Receive(int id, void* buf, size_t size, int ms);
    // the bytes taken, all of them unless the time ends or it fails: -1, or kLater when none was
    long Send(int id, const void* buf, size_t size, int ms);
    // which of both would not wait, or whether the stream failed; false when the time ends first
    bool Wait(int id, bool* readable, bool* writable, int ms);
    void Close(int id);

    static constexpr long kLater = -2;

private:
    struct Stream;
    using Clock = std::chrono::steady_clock;

    std::shared_ptr<Stream> Find(int id);
    template <class Done> bool WaitFor(std::unique_lock<std::mutex>& lock, int ms, Done done);
    void ReadAll(Port& port);
    bool WriteAll(Port& port);
    bool Feed(const unsigned char* data, size_t size); // false: out of step
    bool Began();
    bool Finished();
    void Add(Kind kind, uint16_t stream, const void* data, size_t size);
    void Queue(const std::shared_ptr<Stream>& stream);
    void Restart(const char* why);
    void Reset();

    std::mutex m_mutex;
    std::condition_variable m_changed; // of the streams, and of Ready
    std::condition_variable m_work;    // there is something to write
    std::atomic<bool> m_ready{false};
    std::vector<std::shared_ptr<Stream>> m_streams;
    std::vector<std::shared_ptr<Stream>> m_turns;
    std::vector<unsigned char> m_control;
    uint16_t m_next = 0;
    size_t m_their_window = 0, m_their_largest = 0, m_their_streams = 0;
    bool m_over = true;
    std::array<unsigned char, 16> m_nonce{};
    Clock::time_point m_heard, m_asked;

    // the frame being read: only the reading thread touches it
    unsigned char m_head[kHeader];
    size_t m_head_size = 0;
    Kind m_kind{};
    uint16_t m_id = 0;
    size_t m_size = 0, m_got = 0;
    uint32_t m_check = 0, m_crc = 0;
    unsigned char m_small[kLargestOther];
    const char* m_why = ""; // what was wrong
    std::shared_ptr<Stream> m_into; // the stream its data goes to; none: it is dropped
    Clock::time_point m_since;
};

} // namespace nxdock::cable
