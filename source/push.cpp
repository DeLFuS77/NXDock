// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "push.hpp"

#include "http.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace nxdock {
namespace {

// What only its newest matters: how far the check of every game is, and what is installed. Kept and
// sent when the network comes back, or the library would show a check that ended as still running.
bool NewestOnly(const std::string& path) {
    return path == "/install/inventory" || path == "/install/verify/result";
}

} // namespace

Push::Push() {
    m_thread = std::thread([this] { Run(); });
}

Push::~Push() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_cv.notify_all();
    m_thread.join();
}

void Push::SetLink(const std::string& url, const std::string& key) {
    {
        std::lock_guard lock(m_mutex);
        if (url == m_url && key == m_key) {
            return;
        }
        m_url = url;
        m_key = key;
        // another library: how far the check is was told to the one that asked for it
        if (!url.empty() && url != m_last_url) {
            std::erase_if(m_posts, [](const auto& p) { return p.first == "/install/verify/result"; });
            m_last_url = url;
        }
    }
    m_cv.notify_all();
}

std::vector<PushItem> Push::Take() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_items, {});
}

void Push::Answer(const std::string& id, bool accepted, const std::string& result) {
    {
        std::lock_guard lock(m_mutex);
        m_posts.push_back({"/install/push/answer", PushAnswerJson(id, accepted, result)});
    }
    m_cv.notify_all();
}

void Push::Post(const std::string& path, std::string json) {
    {
        std::lock_guard lock(m_mutex);
        if (NewestOnly(path)) std::erase_if(m_posts, [&path](const auto& p) { return p.first == path; });
        m_posts.push_back({path, std::move(json)});
    }
    m_cv.notify_all();
}

void Push::SendInventory(std::string json) {
    {
        std::lock_guard lock(m_mutex);
        // only the newest inventory matters
        m_inventory = nullptr;
        m_inventory_asks++;
        std::erase_if(m_posts, [](const auto& p) { return p.first == "/install/inventory"; });
        m_posts.push_back({"/install/inventory", std::move(json)});
    }
    m_cv.notify_all();
}

void Push::SendInventory(std::function<std::string()> make) {
    {
        std::lock_guard lock(m_mutex);
        m_inventory_asks++;
        std::erase_if(m_posts, [](const auto& p) { return p.first == "/install/inventory"; });
        m_inventory = std::move(make);
    }
    m_cv.notify_all();
}

void Push::Run() {
    std::unique_lock lock(m_mutex);
    int pause = 0; // seconds to wait after the app could not answer
    while (!m_quit) {
        if (m_url.empty()) {
            m_cv.wait(lock);
            continue;
        }
        const std::string url = m_url, key = m_key;
        // an inventory to read: read here, not on the thread of the interface; one asked for
        // meanwhile takes its place
        if (m_inventory) {
            const auto make = std::exchange(m_inventory, nullptr);
            const unsigned ask = m_inventory_asks;
            lock.unlock();
            std::string body = make();
            lock.lock();
            if (ask == m_inventory_asks) m_posts.push_back({"/install/inventory", std::move(body)});
        }
        // what to tell the app first
        while (!m_posts.empty() && !m_quit) {
            const auto post = m_posts.front();
            m_posts.pop_front();
            lock.unlock();
            const auto r = http::PostJson(url + post.first, post.second, key, 8000);
            lock.lock();
            if (r.status == 0 && NewestOnly(post.first)) {
                // the network is gone: sent when it comes back, unless a newer one waits already
                const bool newer = std::any_of(m_posts.begin(), m_posts.end(), [&post](const auto& p) { return p.first == post.first; });
                if (!newer && m_last_url == url) m_posts.push_back(post);
                break;
            }
        }
        if (m_quit) {
            break;
        }
        if (pause > 0) {
            m_cv.wait_for(lock, std::chrono::seconds(pause));
            pause = 0;
            continue;
        }
        lock.unlock();
        // a short wait in the app: it answers at once when something is sent
        const auto r = http::Get(url + "/install/push/wait?timeout=5", key, 9000);
        lock.lock();
        if (r.status == 200) {
            std::vector<PushItem> items;
            if (ParsePush(r.body, items) && m_url == url) {
                for (auto& i : items) m_items.push_back(std::move(i));
            }
        } else if (r.status == 204) {
            // nothing came: ask again
        } else if (r.status == 404 || r.status == 401 || r.status == 403) {
            pause = 60; // an app without it, or the key is not taken now
        } else {
            pause = 5;  // no answer: the network or the app is away
        }
    }
}

} // namespace nxdock
