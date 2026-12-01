// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The bytes of a file arriving over MTP, from the MTP thread to the install queue. Writes wait
// while the install is behind; a failed install breaks it and the computer is told the copy
// failed. How long the reader of the cable had to wait is kept, for the log.

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

namespace nxdock {

class Pipe {
public:
    static constexpr size_t kMax = 16 * 1024 * 1024;

    bool Push(const void* data, size_t size) {
        std::unique_lock lock(m_mutex);
        if (!m_broken && m_queued >= kMax) {
            // the cable is not read while this waits: how long is kept for the log
            const auto from = std::chrono::steady_clock::now();
            m_cv.wait(lock, [&] { return m_broken || m_queued < kMax; });
            const auto ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count());
            m_waited_ms += ms;
            m_longest_wait_ms = std::max(m_longest_wait_ms, ms);
            m_waits++;
        }
        if (m_broken) return false;
        const auto* p = static_cast<const unsigned char*>(data);
        m_chunks.emplace_back(p, p + size);
        m_queued += size;
        m_received += size;
        m_cv.notify_all();
        return true;
    }
    // 0 bytes at the end of the file, or when broken (a cancel)
    size_t Pop(void* out, size_t size) {
        std::unique_lock lock(m_mutex);
        m_cv.wait(lock, [&] { return m_broken || m_closed || !m_chunks.empty(); });
        if (m_broken || m_chunks.empty()) return 0;
        auto& front = m_chunks.front();
        const size_t n = std::min(size, front.size() - m_front_used);
        std::memcpy(out, front.data() + m_front_used, n);
        m_front_used += n;
        if (m_front_used == front.size()) {
            m_chunks.pop_front();
            m_front_used = 0;
        }
        m_queued -= n;
        m_cv.notify_all();
        return n;
    }
    void Close() {
        std::lock_guard lock(m_mutex);
        m_closed = true;
        m_cv.notify_all();
    }
    void Break() {
        std::lock_guard lock(m_mutex);
        m_broken = true;
        m_cv.notify_all();
    }
    bool Broken() {
        std::lock_guard lock(m_mutex);
        return m_broken;
    }
    uint64_t Received() {
        std::lock_guard lock(m_mutex);
        return m_received;
    }

    // How long the reader of the cable waited for the install: the longest wait, all of them and
    // how many times.
    struct Waits {
        uint64_t longest_ms = 0, total_ms = 0, count = 0;
    };
    Waits Waited() {
        std::lock_guard lock(m_mutex);
        return {m_longest_wait_ms, m_waited_ms, m_waits};
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<std::vector<unsigned char>> m_chunks;
    size_t m_front_used = 0, m_queued = 0;
    uint64_t m_received = 0;
    uint64_t m_longest_wait_ms = 0, m_waited_ms = 0, m_waits = 0;
    bool m_closed = false, m_broken = false;
};

} // namespace nxdock
