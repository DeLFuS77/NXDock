// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "shop.hpp"

#include "http.hpp"
#include "tls_pin.hpp"

#include <cstdio>
#include <new>

#include <algorithm>

namespace nxdock {
namespace {

// A line of sdmc:/switch/NXDock/shop.log, for whoever tests a shop that does not open: one per
// request. Started again past 256 KB, so it never grows on the SD.
void ShopLog(const std::string& line) {
    static constexpr char kPath[] = "sdmc:/switch/NXDock/shop.log";
    FILE* f = std::fopen(kPath, "a");
    if (!f) return;
    if (std::fseek(f, 0, SEEK_END) == 0 && std::ftell(f) > 256 * 1024) {
        std::fclose(f);
        f = std::fopen(kPath, "w");
        if (!f) return;
    }
    std::fprintf(f, "%s\n", line.c_str());
    std::fclose(f);
}

} // namespace

ShopLoader::~ShopLoader() {
    // closing NXDock does not wait for up to 32 indexes of a slow shop
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
}

bool ShopLoader::Busy() {
    std::lock_guard lock(m_mutex);
    return m_busy;
}

bool ShopLoader::Take(ShopError& error, std::vector<ShopFile>& files, std::string& pin, std::string& message) {
    std::lock_guard lock(m_mutex);
    if (!m_done) return false;
    m_done = false;
    error = m_error;
    files = std::move(m_files);
    pin = std::move(m_pin);
    message = std::move(m_message);
    return true;
}

void ShopLoader::Start(const ShopConfig& shop) {
    if (Busy()) return;
    if (m_thread.joinable()) m_thread.join();
    m_busy = true;
    m_thread = std::thread([this, shop] {
        const std::string key = ShopKey(shop);
        std::vector<ShopFile> files;
        ShopError error = ShopError::None;
        std::string message; // the shop's own reason, with ShopError::Server
        // https: the key of the shop's certificate, read and kept the first time (there is no
        // authority on the console to check it against); from then on another key is refused
        std::string learned;
        if (shop.url.rfind("https://", 0) == 0) {
            std::string pin = shop.pin, why;
            if (pin.empty()) {
                pin = learned = tls::ReadPinAt(shop.url, why);
            }
            if (pin.empty()) {
                ShopLog(ShopLogLine(shop.url, 0, "no certificate key: " + why, {}, -1, {}));
                std::lock_guard lock(m_mutex);
                m_error = ShopError::Network;
                m_done = true;
                m_busy = false;
                return;
            }
            tls::SetSitePin(shop.url, pin);
        }
        std::vector<std::string> todo = {shop.url}, seen;
        // the index, and the directories it points to (one level deeper at most)
        for (size_t i = 0; i < todo.size() && i < 32; i++) {
            if (std::find(seen.begin(), seen.end(), todo[i]) != seen.end()) continue;
            seen.push_back(todo[i]);
            std::string body;
            // the user and password of the shop go only to the shop's own server; an index on
            // another https server needs an authority the console trusts
            const std::string send = http::SameOrigin(todo[i], shop.url) ? key : "";
            if (send.empty() && !http::SameOrigin(todo[i], shop.url)) tls::RequireAuthority(todo[i]);
            if (m_stop) break;
            const auto r = http::Receive(
                todo[i], send, 16ull * 1024 * 1024, [this, &body](const char* d, size_t n) { return !m_stop && http::AppendCapped(body, d, n, 16u << 20); },
                [this](uint64_t) { return !m_stop.load(); }, ShopIndexHeaders());
            const ShopError status = ShopStatusError(r.status, r.error, r.location);
            if (status != ShopError::None) {
                ShopLog(ShopLogLine(todo[i], r.status, r.error, r.location, -1, body));
                if (i == 0) error = status;
                continue;
            }
            std::string json;
            ShopError e = ShopError::NotIndex;
            // an index too large for the memory is a shop that cannot be read, not a crash
            try {
                e = UnpackIndex(body, json);
            } catch (const std::bad_alloc&) {
                json.clear();
            }
            if (e != ShopError::None) {
                ShopLog(ShopLogLine(todo[i], r.status, r.error, r.location, -1, body));
                if (i == 0) error = e;
                continue;
            }
            // the shop's reason in place of an index (Ownfoil: a user without access, a client
            // turned off, a wrong password), shown as it says it
            std::string why = ShopServerError(json);
            if (!why.empty()) {
                ShopLog(ShopLogLine(todo[i], r.status, r.error, r.location, -1, body));
                if (i == 0) {
                    error = ShopError::Server;
                    message = std::move(why);
                }
                continue;
            }
            body.clear();
            body.shrink_to_fit();
            std::vector<std::string> dirs;
            std::vector<ShopFile> more;
            try {
                more = ParseIndex(json, todo[i], i == 0 ? &dirs : nullptr);
            } catch (const std::bad_alloc&) {
                if (i == 0) error = ShopError::NotIndex;
                continue;
            }
            ShopLog(ShopLogLine(todo[i], r.status, r.error, r.location, long(more.size()), {}));
            files.insert(files.end(), more.begin(), more.end());
            todo.insert(todo.end(), dirs.begin(), dirs.end());
        }
        if (error == ShopError::None && files.empty()) error = ShopError::Empty;
        std::lock_guard lock(m_mutex);
        m_error = files.empty() ? error : ShopError::None;
        m_message = m_error == ShopError::Server ? std::move(message) : std::string();
        m_files = std::move(files);
        // kept only when the shop answered with it
        if (m_error == ShopError::None) m_pin = learned;
        m_done = true;
        m_busy = false;
    });
}

} // namespace nxdock
