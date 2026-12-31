// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "cable.hpp"

#include "log.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>

#ifdef __ARM_FEATURE_CRC32
#include <arm_acle.h>
#endif

namespace nxdock::cable {
namespace {

using namespace std::chrono_literals;

constexpr unsigned char kMagic[4] = {'N', 'X', 'C', 'B'};
constexpr uint16_t kVersion = 1;
constexpr size_t kPacket = 64;
constexpr size_t kReadAtOnce = 256 * 1024;
constexpr size_t kBatch = 64 * 1024;
constexpr size_t kTurn = 16 * 1024;
constexpr auto kHelloEvery = 500ms;
constexpr auto kFrameTime = 2s;   // the longest the data of a frame takes
constexpr auto kQuiet = 5s;       // nothing heard: the computer is asked whether it is there
constexpr auto kGone = 15s;       // and it did not answer

void Put16(unsigned char* to, uint32_t v) {
    to[0] = v & 0xFF;
    to[1] = v >> 8 & 0xFF;
}
void Put32(unsigned char* to, uint32_t v) {
    Put16(to, v);
    Put16(to + 2, v >> 16);
}
uint32_t Get16(const unsigned char* p) {
    return p[0] | p[1] << 8;
}
uint32_t Get32(const unsigned char* p) {
    return Get16(p) | Get16(p + 2) << 16;
}

} // namespace

uint32_t Crc(uint32_t crc, const void* data, size_t size) {
    auto p = static_cast<const unsigned char*>(data);
    crc = ~crc;
#ifdef __ARM_FEATURE_CRC32
    for (; size >= 8; p += 8, size -= 8) {
        uint64_t word;
        std::memcpy(&word, p, 8);
        crc = __crc32d(crc, word);
    }
    for (; size; p++, size--) crc = __crc32b(crc, *p);
#else
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int bit = 0; bit < 8; bit++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    for (; size; p++, size--) crc = table[(crc ^ *p) & 0xFF] ^ crc >> 8;
#endif
    return ~crc;
}

void AppendFrame(std::vector<unsigned char>& to, Kind kind, uint16_t stream, const void* data, size_t size) {
    unsigned char head[kHeader];
    std::memcpy(head, kMagic, 4);
    head[4] = static_cast<unsigned char>(kind);
    head[5] = 0;
    Put16(head + 6, stream);
    Put32(head + 8, uint32_t(size));
    Put32(head + 12, Crc(Crc(0, head, 12), data, size));
    to.insert(to.end(), head, head + kHeader);
    if (size) {
        auto p = static_cast<const unsigned char*>(data);
        to.insert(to.end(), p, p + size);
    }
}

void Pad(std::vector<unsigned char>& to) {
    if (!to.empty() && to.size() % kPacket == 0) AppendFrame(to, Kind::Pad, 0, nullptr, 0);
}

// A stream, guarded by the mutex of the session. What arrives goes into a ring, and is given to who
// reads it once the check of its frame is right.
struct Session::Stream {
    uint16_t id = 0;
    std::unique_ptr<unsigned char[]> ring;
    size_t at = 0, held = 0; // what can be read
    size_t arriving = 0;     // after it, of the frame being read
    size_t read = 0;         // read since the computer was last given credit
    std::vector<unsigned char> outgoing;
    size_t credit = 0;
    bool closed = false, told = false, ended = false, broken = false, queued = false;

    bool Sendable() const { return !told && ((!outgoing.empty() && credit > 0) || (closed && outgoing.empty())); }
};

Session::Session() = default;
Session::~Session() = default;

template <class Done> bool Session::WaitFor(std::unique_lock<std::mutex>& lock, int ms, Done done) {
    if (ms < 0) {
        m_changed.wait(lock, done);
        return true;
    }
    return m_changed.wait_for(lock, std::chrono::milliseconds(ms), done);
}

std::shared_ptr<Session::Stream> Session::Find(int id) {
    for (const auto& s : m_streams) {
        if (s->id == id) return s;
    }
    return nullptr;
}

void Session::Add(Kind kind, uint16_t stream, const void* data, size_t size) {
    AppendFrame(m_control, kind, stream, data, size);
    m_work.notify_one();
}

void Session::Queue(const std::shared_ptr<Stream>& stream) {
    if (!stream->queued && !stream->broken && stream->Sendable()) {
        stream->queued = true;
        m_turns.push_back(stream);
        m_work.notify_one();
    }
}

// The streams of the session fail: who uses them is told, and closes them.
void Session::Reset() {
    for (const auto& s : m_streams) {
        s->broken = true;
        s->held = s->arriving = 0;
        s->outgoing.clear();
    }
    // the ones closed already have nobody left to close them
    std::erase_if(m_streams, [](const auto& s) { return s->closed; });
    m_turns.clear();
    m_control.clear();
    m_ready = false;
    m_changed.notify_all();
}

// A new session on the same port: hello is said again, with other bytes, so an answer to the ones
// before is not taken for its own.
void Session::Restart(const char* why) {
    log_write("[USB] the session starts again: %s\n", why);
    std::lock_guard lock(m_mutex);
    Reset();
    for (size_t i = 0; i < m_nonce.size() && ++m_nonce[i] == 0; i++) {}
    m_heard = m_asked = Clock::now();
    m_work.notify_one();
}

void Session::Run(Port& port, const std::array<unsigned char, 16>& nonce) {
    {
        std::lock_guard lock(m_mutex);
        Reset();
        m_nonce = nonce;
        m_over = false;
        m_heard = m_asked = Clock::now();
        m_head_size = m_size = m_got = 0;
        m_into = nullptr;
    }
    std::thread writer([this, &port] {
        WriteAll(port);
        port.Stop(); // the read that waits ends too
    });
    ReadAll(port);
    port.Stop();
    {
        std::lock_guard lock(m_mutex);
        m_over = true;
        Reset();
        m_work.notify_one();
    }
    writer.join();
}

void Session::ReadAll(Port& port) {
    const std::unique_ptr<void, decltype(&std::free)> page(std::aligned_alloc(0x1000, kReadAtOnce), &std::free);
    const auto buf = static_cast<unsigned char*>(page.get());
    size_t got = 0;
    while (buf && port.Read(buf, kReadAtOnce, &got)) {
        m_why = "bytes were lost on the way";
        if (!Feed(buf, got)) Restart(m_why);
    }
}

bool Session::Feed(const unsigned char* data, size_t size) {
    while (size) {
        if (m_head_size < kHeader) {
            const size_t n = std::min(size, kHeader - m_head_size);
            std::memcpy(m_head + m_head_size, data, n);
            m_head_size += n;
            data += n;
            size -= n;
            if (m_head_size < kHeader) return true;
            if (!Began()) {
                if (m_ready) {
                    m_head_size = 0;
                    return false;
                }
                // before the welcome, what is no header is passed over byte by byte
                std::memmove(m_head, m_head + 1, --m_head_size);
                continue;
            }
        } else {
            const size_t n = std::min(size, m_size - m_got);
            if (m_kind == Kind::Data) {
                std::lock_guard lock(m_mutex);
                if (m_into && !m_into->closed && !m_into->broken) {
                    // the ring has room for all the credit given: see Began
                    const size_t end = (m_into->at + m_into->held + m_into->arriving) % kWindow;
                    const size_t first = std::min(n, kWindow - end);
                    std::memcpy(m_into->ring.get() + end, data, first);
                    std::memcpy(m_into->ring.get(), data + first, n - first);
                    m_into->arriving += n;
                }
            } else {
                std::memcpy(m_small + m_got, data, n);
            }
            m_crc = Crc(m_crc, data, n);
            m_got += n;
            data += n;
            size -= n;
        }
        if (m_got == m_size) {
            m_head_size = 0;
            if (!Finished()) return false;
        } else if (Clock::now() - m_since > kFrameTime) {
            m_head_size = 0;
            return false;
        }
    }
    return true;
}

// A header is whole: whether it is one, and where its data goes.
bool Session::Began() {
    m_kind = Kind(m_head[4]);
    m_id = uint16_t(Get16(m_head + 6));
    m_size = Get32(m_head + 8);
    m_check = Get32(m_head + 12);
    m_got = 0;
    m_into = nullptr;
    if (std::memcmp(m_head, kMagic, 4) != 0 || m_head[5] != 0) return false;
    if (m_size > (m_kind == Kind::Data ? kLargestData : kLargestOther)) return false;
    if (!m_ready && (m_kind != Kind::Welcome || m_size != kGreeting)) return false;
    m_crc = Crc(0, m_head, 12);
    m_since = Clock::now();
    if (m_kind == Kind::Data) {
        std::lock_guard lock(m_mutex);
        m_into = Find(m_id);
        if (!m_into || m_into->ended) return false;
        if (!m_into->closed && m_into->held + m_into->read + m_size > kWindow) return false;
        m_into->arriving = 0;
    }
    return true;
}

// The data of a frame is whole: whether it is the one that was sent, and what it says.
bool Session::Finished() {
    const auto into = std::move(m_into);
    m_into = nullptr;
    if (m_crc != m_check) {
        if (into) {
            std::lock_guard lock(m_mutex);
            into->arriving = 0;
        }
        // before the welcome it was no frame: the next one is looked for
        return !m_ready;
    }
    std::lock_guard lock(m_mutex);
    m_heard = Clock::now();
    const auto stream = m_kind == Kind::Data ? into : Find(m_id);
    switch (m_kind) {
    case Kind::Welcome:
        // the answer to a hello that was said again is nothing new
        if (m_ready || m_size < kGreeting || std::memcmp(m_small, m_nonce.data(), m_nonce.size()) != 0) return true;
        m_their_streams = Get16(m_small + 18);
        m_their_window = std::min<size_t>(Get32(m_small + 20), 16 * 1024 * 1024);
        m_their_largest = std::min<size_t>(Get32(m_small + 24), kLargestData);
        if (Get16(m_small + 16) != kVersion || !m_their_streams || !m_their_window || !m_their_largest) return true;
        m_control.clear();
        m_ready = true;
        m_changed.notify_all();
        return true;
    case Kind::Data:
        if (stream->closed || stream->broken) return true;
        stream->held += stream->arriving;
        stream->arriving = 0;
        m_changed.notify_all();
        return true;
    case Kind::Credit:
        if (!stream || m_size < 4) return false;
        stream->credit += Get32(m_small);
        if (stream->credit > m_their_window) return false;
        Queue(stream);
        m_changed.notify_all();
        return true;
    case Kind::Close:
        if (!stream || stream->ended) return false;
        stream->ended = true;
        stream->outgoing.clear(); // nobody reads it
        if (stream->told) std::erase(m_streams, stream);
        else Queue(stream);
        m_changed.notify_all();
        return true;
    case Kind::Ping:
        Add(Kind::Pong, 0, m_small, m_size);
        return true;
    case Kind::Bye:
        m_why = "the computer ended it";
        return false;
    default: // a pong and a pad say nothing, and what a later version sends is passed over
        return true;
    }
}

bool Session::WriteAll(Port& port) {
    std::vector<unsigned char> batch;
    batch.reserve(kBatch + kTurn + 1024);
    std::unique_lock lock(m_mutex);
    for (auto hello = Clock::now();;) {
        const auto something = [&] { return m_over || !m_control.empty() || (m_ready && !m_turns.empty()); };
        const auto now = Clock::now();
        if (!m_ready) {
            if (now >= hello) {
                unsigned char data[kGreeting] = {};
                std::memcpy(data, m_nonce.data(), m_nonce.size());
                Put16(data + 16, kVersion);
                Put32(data + 20, kWindow);
                Put32(data + 24, kLargestData);
                m_control.clear();
                AppendFrame(m_control, Kind::Hello, 0, data, sizeof(data));
                hello = now + kHelloEvery;
            } else {
                m_work.wait_until(lock, hello, [&] { return m_over || m_ready; });
                if (!m_over && !m_ready) continue;
            }
        } else {
            hello = now; // of the next session, at once
            if (now - m_heard > kGone) {
                lock.unlock();
                Restart("the computer does not answer");
                lock.lock();
                continue;
            }
            if (now - m_heard > kQuiet && now - m_asked > kQuiet) {
                m_asked = now;
                const unsigned char nothing[8] = {};
                AppendFrame(m_control, Kind::Ping, 0, nothing, sizeof(nothing));
            }
            m_work.wait_for(lock, 1s, [&] { return !m_ready || something(); });
        }
        if (m_over) return true;
        if (!something()) continue;

        // the frames of the session, then a piece of each stream by turns
        batch.assign(m_control.begin(), m_control.end());
        m_control.clear();
        while (m_ready && !m_turns.empty() && batch.size() < kBatch) {
            const auto s = m_turns.front();
            m_turns.erase(m_turns.begin());
            s->queued = false;
            const size_t n = std::min({s->outgoing.size(), s->credit, kTurn, m_their_largest});
            if (n) {
                AppendFrame(batch, Kind::Data, s->id, s->outgoing.data(), n);
                s->outgoing.erase(s->outgoing.begin(), s->outgoing.begin() + long(n));
                s->credit -= n;
                m_changed.notify_all();
            }
            if (s->closed && s->outgoing.empty()) {
                AppendFrame(batch, Kind::Close, s->id, nullptr, 0);
                s->told = true;
                if (s->ended) std::erase(m_streams, s);
            }
            Queue(s);
        }
        if (batch.empty()) continue; // what was to be sent, the computer no longer wants
        Pad(batch);
        lock.unlock();
        if (!port.Write(batch.data(), batch.size())) return false;
        lock.lock();
    }
}

bool Session::WaitReady(int ms) {
    std::unique_lock lock(m_mutex);
    return WaitFor(lock, ms, [this] { return bool(m_ready); });
}

int Session::Open() {
    std::lock_guard lock(m_mutex);
    if (!m_ready || m_streams.size() >= std::min<size_t>(kStreams, m_their_streams)) return -1;
    auto s = std::make_shared<Stream>();
    s->ring.reset(new (std::nothrow) unsigned char[kWindow]);
    if (!s->ring) return -1;
    do {
        m_next = m_next == 0xFFFF ? 1 : m_next + 1;
    } while (Find(m_next));
    s->id = m_next;
    s->credit = m_their_window;
    m_streams.push_back(s);
    Add(Kind::Open, s->id, nullptr, 0);
    return s->id;
}

long Session::Receive(int id, void* buf, size_t size, int ms) {
    std::unique_lock lock(m_mutex);
    const auto s = Find(id);
    if (!s || s->closed) return -1;
    if (!WaitFor(lock, ms, [&] { return s->held || s->ended || s->broken || s->closed; })) return kLater;
    if (s->closed || s->broken) return -1;
    if (!s->held) return 0;
    const size_t n = std::min(size, s->held);
    const size_t first = std::min(n, kWindow - s->at);
    std::memcpy(buf, s->ring.get() + s->at, first);
    std::memcpy(static_cast<unsigned char*>(buf) + first, s->ring.get(), n - first);
    s->at = (s->at + n) % kWindow;
    s->held -= n;
    s->read += n;
    if (s->read >= kWindow / 4 && !s->ended) {
        unsigned char credit[4];
        Put32(credit, uint32_t(s->read));
        Add(Kind::Credit, s->id, credit, sizeof(credit));
        s->read = 0;
    }
    return long(n);
}

long Session::Send(int id, const void* buf, size_t size, int ms) {
    std::unique_lock lock(m_mutex);
    const auto s = Find(id);
    auto p = static_cast<const unsigned char*>(buf);
    size_t sent = 0;
    while (s && sent < size) {
        const bool room = WaitFor(lock, ms, [&] { return s->outgoing.size() < kOutgoing || s->ended || s->broken || s->closed; });
        if (s->closed || s->ended || s->broken) return -1;
        if (!room) return sent ? long(sent) : kLater;
        const size_t n = std::min(size - sent, kOutgoing - s->outgoing.size());
        s->outgoing.insert(s->outgoing.end(), p + sent, p + sent + n);
        sent += n;
        Queue(s);
    }
    return s && !s->closed && !s->broken ? long(sent) : -1;
}

bool Session::Wait(int id, bool* readable, bool* writable, int ms) {
    std::unique_lock lock(m_mutex);
    const auto s = Find(id);
    const auto failed = [&] { return !s || s->closed || s->broken; };
    const auto can_read = [&] { return failed() || s->held || s->ended; };
    const auto can_write = [&] { return failed() || s->ended || s->outgoing.size() < kOutgoing; };
    const bool in_time = WaitFor(lock, ms, [&] { return (readable && can_read()) || (writable && can_write()); });
    if (readable) *readable = can_read();
    if (writable) *writable = can_write();
    return in_time;
}

void Session::Close(int id) {
    std::lock_guard lock(m_mutex);
    const auto s = Find(id);
    if (!s || s->closed) return;
    s->closed = true;
    s->held = s->arriving = 0;
    s->ring.reset(); // nothing more is written to it: see Feed
    if (s->broken) std::erase(m_streams, s);
    else Queue(s);
    m_changed.notify_all();
}

} // namespace nxdock::cable
