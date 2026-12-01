// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The shops of the local network that answer by themselves (7A of 01/12): Ownfoil, AeroFoil and
// the library app answer OWNFOIL_DISCOVER on UDP 8465 with a JSON object, as CyberFoil and Sphaira
// ask them. Asked when a shop is added; nothing of the console goes in the question.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nxdock {

struct FoundShop {
    std::string name, version, uid, url; // url: http://<address it answered from>:<port>/
    bool needs_login = false;            // "public": false
};

// One answer, from the address it came from; false when it is not of a shop.
bool ParseShopAnswer(const std::string& json, const std::string& from, FoundShop& out);

class ShopFinder {
public:
    ShopFinder();
    ~ShopFinder();
    // What answered so far, and whether it still listens.
    std::vector<FoundShop> Found();
    bool Done() const { return m_done.load(); }

private:
    void Run();
    std::thread m_thread;
    std::mutex m_mutex;
    std::vector<FoundShop> m_found;
    std::atomic<bool> m_done{false}, m_quit{false};
};

} // namespace nxdock
