// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "cable_service.hpp"

#include "cable_http.hpp"

#include <chrono>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <random>
#endif

namespace nxdock::cable {
namespace {

std::array<unsigned char, 16> Nonce() {
    std::array<unsigned char, 16> out;
#ifdef __SWITCH__
    randomGet(out.data(), out.size());
#else
    std::random_device random;
    for (auto& b : out) b = (unsigned char)random();
#endif
    return out;
}

} // namespace

void Service::Start() {
    if (Started()) return;
    m_quit = m_failed = false;
    Use(&m_session);
    m_thread = std::thread([this] { Run(); });
}

void Service::Stop() {
    if (!Started()) return;
    m_quit = true;
    m_plug.Quit();
    Use(nullptr);
    m_thread.join();
    m_plug.End();
}

void Service::Run() {
    if (!m_plug.Start()) {
        m_failed = true;
        return;
    }
    // Start forgets a Quit said before it: m_quit does not
    while (!m_quit && m_plug.WaitOpen()) {
        m_session.Run(m_plug, Nonce());
        // a port that fails at once is not asked again without a rest
        if (!m_quit) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

Line Service::Now() const {
    if (!Started()) return Line::Off;
    if (m_failed) return Line::Failed;
    if (m_session.Ready()) return Line::Ready;
    return m_plug.Plugged() ? Line::Plugged : Line::Loose;
}

} // namespace nxdock::cable
