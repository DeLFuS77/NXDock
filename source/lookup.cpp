// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2027 DeLFuS77
#include "lookup.hpp"

#include <chrono>
#ifdef __SWITCH__
#include <netdb.h>
#include <switch.h>
#endif

namespace nxdock::lookup {

void Table::Stop(std::thread::id who) {
    std::lock_guard lock(m_mutex);
    for (const auto& e : m_entries) {
        if (e.who == who && e.handle) m_cancel(e.handle);
    }
}

void Table::Close(int ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    for (;;) {
        {
            std::lock_guard lock(m_mutex);
            m_closed = true;
            if (m_entries.empty()) return;
            // again each time: the handle may have been cancelled just before its lookup began
            for (const auto& e : m_entries) {
                if (e.handle) m_cancel(e.handle);
            }
        }
        if (std::chrono::steady_clock::now() >= until) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

#ifdef __SWITCH__
namespace {

Table g_table([](uint32_t handle) { resolverCancel(handle); });

} // namespace

void Stop(std::thread::id who) {
    g_table.Stop(who);
}

void Close() {
    g_table.Close(2000);
}
#endif

} // namespace nxdock::lookup

#ifdef __SWITCH__
// What every call to getaddrinfo of the program is linked to.
extern "C" int __real_getaddrinfo(const char* node, const char* service, const addrinfo* hints, addrinfo** res);

extern "C" int __wrap_getaddrinfo(const char* node, const char* service, const addrinfo* hints, addrinfo** res) {
    // the handle is for the next lookup of this thread; without one (0) it goes as always
    const uint32_t handle = resolverGetCancelHandle();
    return nxdock::lookup::g_table.Run(handle, EAI_FAIL, [&] { return __real_getaddrinfo(node, service, hints, res); });
}
#endif
