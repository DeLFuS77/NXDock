// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2027 DeLFuS77
#pragma once

#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

// The names of the internet being looked up. With a DNS that does not answer, the console gives up
// on each after many seconds, and getaddrinfo cannot be told to stop: closing NXDock waited for
// them, for a minute with the four of Safety. Each goes with a handle that cancels it, so nothing
// waits for one any more. All the calls to getaddrinfo come through here, those of curl too: see
// --wrap in CMakeLists.txt.
namespace nxdock::lookup {

class Table {
public:
    // cancels a lookup by its handle; one that has not reached the system yet may not hear it
    using Cancel = void (*)(uint32_t handle);
    explicit Table(Cancel cancel) : m_cancel(cancel) {}

    // the lookup of this thread, which can be cancelled meanwhile; `closed` once all were ended
    template <class Lookup> int Run(uint32_t handle, int closed, Lookup lookup) {
        {
            std::lock_guard lock(m_mutex);
            if (m_closed) return closed;
            m_entries.push_back({handle, std::this_thread::get_id()});
        }
        const int result = lookup();
        std::lock_guard lock(m_mutex);
        std::erase_if(m_entries, [handle](const Entry& e) { return e.handle == handle && e.who == std::this_thread::get_id(); });
        return result;
    }

    // ends the one of a thread, if it has one
    void Stop(std::thread::id who);
    // ends all, and the ones to come fail at once: NXDock closes. It waits up to `ms` for them
    void Close(int ms);

private:
    struct Entry {
        uint32_t handle;
        std::thread::id who;
    };
    Cancel m_cancel;
    std::mutex m_mutex;
    std::vector<Entry> m_entries;
    bool m_closed = false;
};

#ifdef __SWITCH__
// The one of the console.
void Stop(std::thread::id who);
void Close();
#endif

} // namespace nxdock::lookup
