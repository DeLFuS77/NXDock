// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The bytes of a file arriving over MTP, from the MTP thread to the install queue. A failed
// install breaks it and the computer is told the copy failed. How long the install was behind is
// kept, for the log.
//
// While the install is behind (16 MB waiting), the cable is still read, slowly, in small pieces
// (Room says when): a computer gives up a device whose cable is not read for a few seconds (as
// Sphaira's haze notes, Windows hangs after about 3 s). Those pieces are kept up to 16 MB more;
// only past that does a write wait, so the memory stays bounded.
//
// An install that ended well while the file still arrives (the padding of an XCI not trimmed,
// files after the last NCA) finishes it: the rest is taken and dropped, and the computer is told
// the copy went well (as Sphaira does).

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
    static constexpr size_t kSlowMax = 16 * 1024 * 1024; // more, read slowly while the install is behind

    // The bytes that can be written now without going over kMax; 0 when the install is behind,
    // after waiting up to `wait_ms` for room. Broken or finished: anything (a write fails or is
    // dropped at once).
    size_t Room(unsigned wait_ms) {
        std::unique_lock lock(m_mutex);
        if (!m_broken && !m_finished && m_queued >= kMax && wait_ms)
            m_cv.wait_for(lock, std::chrono::milliseconds(wait_ms), [&] { return m_broken || m_finished || m_queued < kMax; });
        const auto now = std::chrono::steady_clock::now();
        if (m_broken || m_finished || m_queued < kMax) {
            if (m_behind) EndBehind(now);
            return m_broken || m_finished ? SIZE_MAX : kMax - m_queued;
        }
        if (!m_behind) {
            m_behind = true;
            m_behind_from = now;
            m_behind_count++;
        }
        return 0;
    }

    bool Push(const void* data, size_t size) {
        std::unique_lock lock(m_mutex);
        if (m_queued >= kMax) m_slow_bytes += size;
        if (!m_broken && !m_finished && m_queued >= kMax + kSlowMax) {
            // the cable is not read while this waits: how long is kept for the log
            const auto from = std::chrono::steady_clock::now();
            m_cv.wait(lock, [&] { return m_broken || m_finished || m_queued < kMax + kSlowMax; });
            const auto ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count());
            m_waited_ms += ms;
            m_longest_wait_ms = std::max(m_longest_wait_ms, ms);
            m_waits++;
        }
        if (m_broken) return false;
        if (m_finished) {
            // the install has all it needed: the rest is taken and dropped
            m_received += size;
            return true;
        }
        const auto* p = static_cast<const unsigned char*>(data);
        // the small pieces read while behind go together, not one block of memory each
        if (size < kJoin && !m_chunks.empty() && m_chunks.back().capacity() - m_chunks.back().size() >= size) {
            m_chunks.back().insert(m_chunks.back().end(), p, p + size);
        } else if (size < kJoin) {
            m_chunks.emplace_back();
            m_chunks.back().reserve(kJoin);
            m_chunks.back().assign(p, p + size);
        } else {
            m_chunks.emplace_back(p, p + size);
        }
        m_queued += size;
        m_received += size;
        m_cv.notify_all();
        return true;
    }
    // 0 bytes at the end of the file, or when broken (a cancel)
    size_t Pop(void* out, size_t size) {
        std::unique_lock lock(m_mutex);
        m_cv.wait(lock, [&] { return m_broken || m_finished || m_closed || !m_chunks.empty(); });
        if (m_broken || m_finished || m_chunks.empty()) return 0;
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
    // The install ended well: what is waiting and what still comes is dropped, and the copy is not
    // failed for it.
    void Finish() {
        std::lock_guard lock(m_mutex);
        if (m_broken) return;
        m_finished = true;
        m_chunks.clear();
        m_chunks.shrink_to_fit();
        m_front_used = m_queued = 0;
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

    // How long the install was behind (the cable read slowly meanwhile, and how much), and how
    // long the reader of the cable had to wait (it was not read then): the longest, all of them
    // and how many times.
    struct Waits {
        uint64_t longest_ms = 0, total_ms = 0, count = 0;
        uint64_t behind_longest_ms = 0, behind_total_ms = 0, behind_count = 0, slow_bytes = 0;
    };
    Waits Waited() {
        std::lock_guard lock(m_mutex);
        if (m_behind) EndBehind(std::chrono::steady_clock::now());
        return {m_longest_wait_ms, m_waited_ms, m_waits, m_behind_longest_ms, m_behind_ms, m_behind_count, m_slow_bytes};
    }

private:
    static constexpr size_t kJoin = 64 * 1024;

    void EndBehind(std::chrono::steady_clock::time_point now) {
        const auto ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now - m_behind_from).count());
        m_behind_ms += ms;
        m_behind_longest_ms = std::max(m_behind_longest_ms, ms);
        m_behind = false;
    }

    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<std::vector<unsigned char>> m_chunks;
    size_t m_front_used = 0, m_queued = 0;
    uint64_t m_received = 0;
    uint64_t m_longest_wait_ms = 0, m_waited_ms = 0, m_waits = 0;
    uint64_t m_behind_longest_ms = 0, m_behind_ms = 0, m_behind_count = 0, m_slow_bytes = 0;
    bool m_behind = false;
    std::chrono::steady_clock::time_point m_behind_from{};
    bool m_closed = false, m_broken = false, m_finished = false;
};

} // namespace nxdock
