// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "link.hpp"
#include "tls_pin.hpp"
#include "errors.hpp"
#include "i18n_more.hpp"
#include "log.hpp"
#include "cable_http.hpp"

#include <switch.h>
#include <chrono>
#include <cstdio>
#include <utility>
#include "http.hpp"
#include "i18n.hpp"

namespace nxdock {
namespace {

using Clock = std::chrono::steady_clock;

std::string TrimUrl(std::string url) {
    while (!url.empty() && (url.back() == '/' || url.back() == ' ')) {
        url.pop_back();
    }
    if (!url.empty() && url.find("://") == std::string::npos) {
        url = "http://" + url;
    }
    return url;
}

// The name of the console as its owner set it, to name its key in the app.
std::string ConsoleName() {
    std::string name = "NXDock";
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysDeviceNickName nick{};
        if (R_SUCCEEDED(setsysGetDeviceNickname(&nick)) && nick.nickname[0]) {
            name = nick.nickname;
        }
        setsysExit();
    }
    return name;
}

// The answers of the library are short, and every one is let go when the link stops: whoever
// presses a button meanwhile waits for none.
constexpr size_t kAnswer = 64 * 1024;

void SleepMs(int ms, const std::atomic<bool>& cancel) {
    for (int waited = 0; waited < ms && !cancel; waited += 50) {
        svcSleepThread(50'000'000);
    }
}

} // namespace

Link::~Link() {
    Stop();
}

void Link::Stop() {
    m_cancel = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void Link::Run(void (Link::*job)()) {
    Stop();
    m_cancel = false;
    m_thread = std::thread([this, job] { (this->*job)(); });
}

void Link::Set(State state) {
    std::lock_guard lock(m_mutex);
    m_view.state = state;
    if (state != State::Failed && state != State::Offline) {
        m_view.error.clear();
    }
}

void Link::Fail(State state, const std::string& error) {
    std::lock_guard lock(m_mutex);
    m_view.state = state;
    m_view.error = error;
}

Link::View Link::Snapshot() {
    std::lock_guard lock(m_mutex);
    View v = m_view;
    v.url = m_session.url;
    v.name = m_session.name;
    return v;
}

Link::State Link::CurrentState() {
    std::lock_guard lock(m_mutex);
    return m_view.state;
}

Config Link::CurrentConfig() {
    std::lock_guard lock(m_mutex);
    Config c = m_session;
    c.light = m_config.light;
    return c;
}

void Link::SaveTheme(bool light) {
    std::lock_guard lock(m_mutex);
    m_config.light = light;
    m_config.Save();
}

void Link::SaveWake(const std::string& mac) {
    std::lock_guard lock(m_mutex);
    if (m_session.wake == mac) return;
    m_session.wake = mac;
    // only for the app it was paired with and remembered
    if (m_config.Linked() && m_config.key == m_session.key && m_config.url == m_session.url) {
        m_config.wake = mac;
        m_config.Save();
    }
}

void Link::SetRemember(bool remember) {
    std::lock_guard lock(m_mutex);
    m_view.remember = remember;
}

void Link::TakePin(const std::string& url) {
    {
        std::lock_guard lock(m_mutex);
        if (url.rfind("https://", 0) != 0 || (!m_session.pin.empty() && m_session.url == url)) {
            return;
        }
    }
    std::string error;
    const std::string pin = tls::ReadPin(url, error);
    // a line for whoever tests it: whether the key could be read (never the key of the console)
    if (FILE* f = std::fopen("sdmc:/switch/NXDock/link.log", "a")) {
        std::fprintf(f, "https %s: %s\n", url.c_str(), pin.empty() ? ("no pin: " + error).c_str() : pin.c_str());
        std::fclose(f);
    }
    if (pin.empty()) {
        return; // the requests go on without a pin, as on the first contact
    }
    std::lock_guard lock(m_mutex);
    m_session.pin = pin;
    if (m_config.Linked() && m_config.key == m_session.key) {
        m_config.pin = pin;
        m_config.Save();
    }
    tls::SetPin(pin, m_session.url);
}

void Link::GoOver(bool cable) {
    m_view.cable = m_cable = cable;
    m_session.Prefer(cable);
}

bool Link::Remembered() const {
    Config kept = m_config;
    kept.Prefer(cable::Over(m_session.url));
    return kept.Linked() && kept.key == m_session.key;
}

void Link::Keep() {
    m_config.Prefer(cable::Over(m_session.url));
    static_cast<LinkConfig&>(m_config) = m_session;
    m_config.Save();
}

void Link::Start(const Config& config, bool connect) {
    {
        std::lock_guard lock(m_mutex);
        m_config = config;
        m_session = config;
        m_view.cable = m_cable = cable::Over(config.url);
        m_view.app_name = config.app;
    }
    tls::SetPin(config.pin, config.url);
    if (config.Linked() && !connect) {
        Set(State::Off);
        return;
    }
    Run(config.Linked() ? &Link::JobReconnect : &Link::JobSearch);
}

void Link::Pause(bool cable) {
    Stop();
    Config session;
    {
        std::lock_guard lock(m_mutex);
        GoOver(cable);
        session = m_session;
        m_quiet = false;
        m_view.app_name = session.app;
        m_view.found.clear();
        m_view.chosen = -1;
        m_view.code.clear();
        m_moved = Library{};
        m_view.state = State::Off;
        m_view.error.clear();
    }
    tls::SetPin(session.pin, session.url);
    if (!session.Linked()) Run(&Link::JobSearch);
}

void Link::Connect() {
    Stop();
    Set(State::Reconnecting); // the screen says it from the next frame on
    Run(&Link::JobReconnect);
}

void Link::Search() {
    Stop();
    {
        std::lock_guard lock(m_mutex);
        GoOver(false);
    }
    Run(&Link::JobSearch);
}

void Link::UseCable() {
    Stop();
    {
        std::lock_guard lock(m_mutex);
        GoOver(true);
        m_view.found.clear();
        m_view.chosen = -1;
        m_view.code.clear();
        m_view.state = State::Plug;
        m_view.error.clear();
        m_moved = Library{};
    }
    Run(&Link::JobCable);
}

void Link::UseNetwork() {
    Stop();
    Config session;
    {
        std::lock_guard lock(m_mutex);
        GoOver(false);
        session = m_session;
    }
    if (!session.Linked()) {
        Run(&Link::JobSearch);
        return;
    }
    tls::SetPin(session.pin, session.url);
    Run(&Link::JobReconnect);
}

void Link::CableBack() {
    Stop();
    if (!OverCable() || CurrentState() != State::Connected) return;
    m_quiet = true;
    Run(&Link::JobCable);
}

void Link::Reconnect() {
    Run(&Link::JobReconnect);
}

void Link::Choose(int index) {
    bool moved = false;
    {
        std::lock_guard lock(m_mutex);
        if (index < 0 || index >= int(m_view.found.size())) {
            return;
        }
        m_view.chosen = index;
        m_target = m_view.found[index];
        GoOver(false); // what is found is on the network
        // the app the console was paired with, found at a new address and picked by the user:
        // its key is tried there (and kept with the new address), not a new pairing
        moved = !m_moved.url.empty() && m_target.url == m_moved.url && m_target.id == m_moved.id && m_session.id == m_moved.id &&
                !m_session.key.empty();
        m_moved = Library{};
    }
    Run(moved ? &Link::JobMoved : &Link::JobPair);
}

void Link::JobMoved() {
    Set(State::Reconnecting);
    Library lib;
    Config session;
    {
        std::lock_guard lock(m_mutex);
        lib = m_target;
        session = m_session;
    }
    bool enabled = true;
    std::string error;
    if (!CheckKey(lib.url, session.key, enabled, error)) {
        if (m_cancel) return;
        // the key is not taken at that address: a pairing there, as for any app chosen
        JobPair();
        return;
    }
    TakePin(lib.url);
    std::lock_guard lock(m_mutex);
    m_session.url = lib.url;
    m_session.id = lib.id;
    m_session.app = lib.name;
    if (Remembered()) Keep(); // the new address
    m_view.app_name = lib.name;
    m_view.enabled = enabled;
    m_view.state = State::Connected;
    m_view.error.clear();
}

void Link::UseAddress(const std::string& typed) {
    const std::string url = TrimUrl(typed);
    if (cable::Over(url)) {
        UseCable();
        return;
    }
    Stop();
    {
        std::lock_guard lock(m_mutex);
        m_typed = url;
        GoOver(false);
    }
    Run(&Link::JobAddress);
}

void Link::JobAddress() {
    Set(State::Searching);
    std::string url;
    {
        std::lock_guard lock(m_mutex);
        url = m_typed;
    }
    const auto r = http::GetLarge(url + "/install/hello", "", 4000, kAnswer, &m_cancel);
    if (m_cancel) {
        return;
    }
    Library lib;
    if (r.status != 200 || !ReadHello(r.body, url, lib)) {
        Fail(State::Choose, Tr().link_not_app);
        return;
    }
    {
        std::lock_guard lock(m_mutex);
        bool known = false;
        for (size_t i = 0; i < m_view.found.size(); i++) {
            if (m_view.found[i].id == lib.id) {
                m_view.chosen = int(i);
                known = true;
            }
        }
        if (!known) {
            m_view.found.push_back(lib);
            m_view.chosen = int(m_view.found.size()) - 1;
        }
        m_target = lib;
    }
    JobPair();
}

void Link::UseKey(const std::string& typed, const std::string& key) {
    const std::string url = TrimUrl(typed);
    Stop();
    {
        std::lock_guard lock(m_mutex);
        GoOver(cable::Over(url));
        m_session.url = url;
        m_session.key = key;
        m_session.id.clear();
        m_session.name.clear();
        m_session.wake.clear();
    }
    Run(&Link::JobReconnect);
}

void Link::Forget() {
    Stop();
    std::string pin, url;
    bool linked = false;
    {
        std::lock_guard lock(m_mutex);
        // only the one in use; without the one of the cable, back to the one of the network
        const bool cable = m_view.cable;
        m_config.Prefer(cable);
        static_cast<LinkConfig&>(m_config) = LinkConfig{};
        m_config.Prefer(false);
        m_config.Save();
        m_session = m_config;
        m_view = View{};
        m_cable = false;
        pin = m_session.pin;
        url = m_session.url;
        linked = m_session.Linked();
    }
    tls::SetPin(pin, url);
    Run(linked ? &Link::JobReconnect : &Link::JobSearch);
}

// Checks that the app takes the key: a byte of its speed test.
bool Link::CheckKey(const std::string& url, const std::string& key, bool& enabled, std::string& error, long* status) {
    const auto r = http::GetLarge(url + "/install/speedtest?size=1", key, 4000, kAnswer, &m_cancel);
    enabled = true;
    if (status) *status = r.status;
    switch (r.status) {
        case 200:
        case 206:
            return true;
        case 404:
            // the key is fine, the network install is off for now
            enabled = false;
            return true;
        case 401:
            error = Tr().err_key;
            return false;
        case 403:
            error = Tr().err_forbidden;
            return false;
        default: {
            // what happened and what to do; the code only in its small line
            ErrorText e{Tr().err_connect, "", TrM().pr_todo_search, r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error};
            log_write("[NXDock] link: %s\n", e.code.c_str());
            error = PackError(e);
            return false;
        }
    }
}

void Link::JobReconnect() {
    Config session;
    {
        std::lock_guard lock(m_mutex);
        session = m_session;
    }
    if (cable::Over(session.url)) {
        JobCable();
        return;
    }
    Set(State::Reconnecting);
    // 1. where it was
    std::string url = session.url;
    auto hello = http::GetLarge(url + "/install/hello", "", 3000, kAnswer, &m_cancel);
    Library lib;
    bool here = hello.status == 200 && ReadHello(hello.body, url, lib) && (session.id.empty() || lib.id == session.id);
    // 2. moved: the same app on another address
    const bool https = session.url.rfind("https://", 0) == 0;
    if (!here && !session.id.empty() && !https && !m_cancel) {
        Set(State::Searching);
        const auto found = Discover(m_cancel, [this](float p) {
            std::lock_guard lock(m_mutex);
            m_view.progress = p;
        });
        for (const auto& candidate : found) {
            if (candidate.id == session.id) {
                lib = candidate;
                url = candidate.url;
                here = true;
            }
        }
    }
    if (m_cancel) {
        return;
    }
    if (!here) {
        Fail(State::Offline, Tr().link_offline);
        return;
    }
    if (url != session.url) {
        // NXDock (M13): found at another address by the id it says it has, which any computer of
        // the network can say. The key is not sent to it by itself: the app is shown in the list
        // to choose from, and only when the user picks it is the key tried there (Choose).
        std::lock_guard lock(m_mutex);
        m_view.found = {lib};
        m_view.chosen = -1;
        m_moved = lib;
        m_view.state = State::Choose;
        m_view.error.clear();
        return;
    }
    bool enabled = true;
    std::string error;
    if (!CheckKey(url, session.key, enabled, error)) {
        if (m_cancel) return;
        // the key was removed in the app: pair again
        {
            std::lock_guard lock(m_mutex);
            m_view.found = {lib};
            m_view.chosen = 0;
            m_target = lib;
            m_view.error = error;
        }
        JobPair();
        return;
    }
    TakePin(url);
    std::lock_guard lock(m_mutex);
    const bool moved = m_session.url != url || m_session.id != lib.id || m_session.app != lib.name;
    m_session.url = url;
    m_session.id = lib.id;
    m_session.app = lib.name;
    // remembered: keep the new address, and that it is the one in use
    if (Remembered() && (moved || m_config.url != url)) Keep();
    m_view.app_name = lib.name;
    m_view.enabled = enabled;
    m_view.state = State::Connected;
    m_view.error.clear();
}

// Over the USB cable there is no address to look for: it waits for a computer whose app answers,
// tries the key it has for it, and asks to be paired when it has none.
void Link::JobCable() {
    Config session;
    bool asked;
    {
        std::lock_guard lock(m_mutex);
        session = m_session;
        asked = m_view.state == State::Plug; // chosen by hand: what to do is on the screen already
    }
    const bool quiet = std::exchange(m_quiet, false);
    // paired already: the computer takes a moment to see the console, and only then is it told
    // what to do
    const bool patient = session.Linked() && !asked;
    if (patient && !quiet) Set(State::Reconnecting);
    for (int waited = 0; !m_cancel; SleepMs(100, m_cancel), waited += 100) {
        if (!cable::Ready()) {
            if (!quiet && (!patient || waited >= 5000)) Set(State::Plug);
            continue;
        }
        const auto hello = http::GetLarge(std::string(cable::kAddress) + "/install/hello", "", 4000, kAnswer, &m_cancel);
        if (m_cancel) {
            return;
        }
        if (hello.status == 0) {
            continue; // the cable was moved meanwhile
        }
        Library lib;
        if (hello.status != 200 || !ReadHello(hello.body, cable::kAddress, lib)) {
            ErrorText e{Tr().err_connect, "", TrM().pr_todo_code, "HTTP " + std::to_string(hello.status)};
            Fail(State::Failed, PackError(e));
            return;
        }
        // the key goes only to the app that gave it; the computer of another is asked for one
        if (session.Linked() && (session.id.empty() || session.id == lib.id)) {
            bool enabled = true;
            long status = 0;
            std::string error;
            const bool taken = CheckKey(cable::kAddress, session.key, enabled, error, &status);
            if (m_cancel) {
                return;
            }
            if (!taken && (status == 0 || status >= 500)) {
                SleepMs(1000, m_cancel);
                continue;
            }
            if (taken) {
                std::lock_guard lock(m_mutex);
                const bool changed = m_session.id != lib.id || m_session.app != lib.name || m_config.url != m_session.url;
                m_session.id = lib.id;
                m_session.app = lib.name;
                if (Remembered() && changed) Keep();
                m_view.app_name = lib.name;
                m_view.enabled = enabled;
                m_view.state = State::Connected;
                m_view.error.clear();
                return;
            }
        }
        {
            std::lock_guard lock(m_mutex);
            m_target = lib;
        }
        if (Pair()) return;
    }
}

void Link::JobSearch() {
    {
        std::lock_guard lock(m_mutex);
        m_view.state = State::Searching;
        m_view.found.clear();
        m_view.chosen = -1;
        m_view.progress = 0;
        m_view.error.clear();
    }
    auto found = Discover(m_cancel, [this](float p) {
        std::lock_guard lock(m_mutex);
        m_view.progress = p;
    });
    if (m_cancel) {
        return;
    }
    {
        std::lock_guard lock(m_mutex);
        m_view.found = found;
        m_view.state = State::Choose;
        if (found.size() != 1) {
            return;
        }
        // only one: no need to ask which
        m_view.chosen = 0;
        m_target = found[0];
    }
    JobPair();
}

void Link::JobPair() {
    Pair();
}

bool Link::Pair() {
    Library target;
    {
        std::lock_guard lock(m_mutex);
        target = m_target;
        m_view.state = State::Asking;
        m_view.code.clear();
    }
    // an https library: the key of its certificate is read before anything is asked, so the code
    // and the key it gives back travel on a connection pinned to it (they were asked first, and the
    // pin read afterwards on another connection). Without it the pairing goes on as before.
    if (target.url.rfind("https://", 0) == 0) {
        std::string error;
        const std::string pin = tls::ReadPin(target.url, error);
        if (!pin.empty()) tls::SetSitePin(target.url, pin);
        else log_write("[NXDock] pairing: the key of the certificate could not be read (%s)\n", error.c_str());
    }
    const std::string body = "{\"console\":" + http::JsonQuote(ConsoleName()) + "}";
    const auto asked = http::PostJsonLarge(target.url + "/install/pair", body, "", 5000, kAnswer, &m_cancel);
    if (m_cancel) {
        return true;
    }
    if (asked.status == 0 && cable::Over(target.url)) {
        return false; // the cable was pulled
    }
    if (asked.status != 201) {
        const auto& s = Tr();
        if (asked.status == 429 || asked.status == 403) {
            Fail(State::Failed, asked.status == 429 ? s.link_busy : s.err_forbidden);
        } else {
            ErrorText e{TrM().pr_code_failed, "", TrM().pr_todo_code, asked.error.empty() ? "HTTP " + std::to_string(asked.status) : asked.error};
            log_write("[NXDock] pairing: %s\n", e.code.c_str());
            Fail(State::Failed, PackError(e));
        }
        return true;
    }
    const std::string id = http::JsonString(asked.body, "id");
    const int life = int(http::JsonNumber(asked.body, "expires", 600));
    {
        std::lock_guard lock(m_mutex);
        m_view.code = http::JsonString(asked.body, "code");
        m_view.seconds_left = life;
        m_view.state = State::Waiting;
    }
    const auto start = Clock::now();
    while (!m_cancel) {
        SleepMs(2000, m_cancel);
        if (m_cancel) {
            return true;
        }
        const int left = life - int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start).count());
        {
            std::lock_guard lock(m_mutex);
            m_view.seconds_left = std::max(0, left);
        }
        const auto r = http::GetLarge(target.url + "/install/pair/" + id, "", 4000, kAnswer, &m_cancel);
        if (r.status == 202 || r.status == 0) {
            // still waiting, or a moment without network: keep asking until the code runs out
            if (left <= 0) {
                Fail(State::Expired, Tr().link_expired);
                return true;
            }
            continue;
        }
        if (r.status == 403) {
            Fail(State::Refused, Tr().link_refused);
            return true;
        }
        if (r.status != 200) {
            Fail(State::Expired, Tr().link_expired);
            return true;
        }
        const std::string key = http::JsonString(r.body, "key");
        TakePin(target.url);
        std::lock_guard lock(m_mutex);
        m_session.url = target.url;
        m_session.key = key;
        m_session.id = target.id;
        m_session.name = http::JsonString(r.body, "name");
        m_session.app = target.name;
        m_session.wake.clear(); // told by the catalog of this app
        if (m_view.remember) Keep();
        m_view.app_name = target.name;
        // the app tells it in the answer (an administrator may have turned it on as they accepted)
        m_view.enabled = http::JsonBool(r.body, "enabled", target.enabled);
        m_view.state = State::Connected;
        m_view.error.clear();
        return true;
    }
    return true;
}

} // namespace nxdock
