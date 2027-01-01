// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// What NXDock tells the library when the network goes: of how far the check of every game is, and of
// what is installed, the newest arrives when it comes back, and only to the library that asked.
#include "http.hpp"
#include "push.hpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

// a library made here: what it was told, and whether it answers
static std::mutex g_mutex;
static bool g_down = false;
static int g_tries = 0;
static std::vector<std::pair<std::string, std::string>> g_told;

namespace nxdock::http {

Response PostJson(const std::string& url, const std::string& json, const std::string&, long) {
    std::lock_guard lock(g_mutex);
    g_tries++;
    if (g_down) return {0, {}, "no network"};
    g_told.push_back({url, json});
    return {200, {}, {}};
}

Response Get(const std::string&, const std::string&, long) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return {204, {}, {}};
}

} // namespace nxdock::http

static bool Until(const std::function<bool()>& done) {
    for (int i = 0; i < 1000; i++) {
        {
            std::lock_guard lock(g_mutex);
            if (done()) return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

static void Network(bool down) {
    std::lock_guard lock(g_mutex);
    g_down = down;
    g_tries = 0;
}

int main() {
    const std::string one = "http://one", two = "http://two", path = "/install/verify/result";
    const auto told = [](const std::string& url, const std::string& body) {
        int n = 0;
        for (const auto& t : g_told) n += t.first == url && t.second == body;
        return n;
    };
    Push push;
    push.SetLink(one, "key");
    push.Post(path, "1 of 3");
    CHECK(Until([&] { return told(one + path, "1 of 3") == 1; }));

    // the network goes while the check ends: told when it comes back, and not what came before
    Network(true);
    push.Post(path, "2 of 3");
    CHECK(Until([] { return g_tries > 1; }));
    push.SetLink("", "key"); // not connected any more
    push.Post(path, "3 of 3, ended");
    Network(false);
    push.SetLink(one, "key");
    CHECK(Until([&] { return told(one + path, "3 of 3, ended") == 1; }));
    {
        std::lock_guard lock(g_mutex);
        CHECK(told(one + path, "2 of 3") == 0);
    }

    // another library linked meanwhile: it is not told of a check it did not ask for, and the
    // inventory, which any library wants, still goes
    Network(true);
    push.Post(path, "1 of 9");
    push.SendInventory(std::string("games"));
    CHECK(Until([] { return g_tries > 2; }));
    push.SetLink("", "key");
    push.SetLink(two, "key");
    Network(false);
    push.Post("/install/other", "last");
    CHECK(Until([&] { return told(two + "/install/other", "last") == 1; }));
    push.Post("/install/other", "after"); // a turn more: nothing else waits
    CHECK(Until([&] { return told(two + "/install/other", "after") == 1; }));
    {
        std::lock_guard lock(g_mutex);
        CHECK(told(two + path, "1 of 9") == 0 && told(one + path, "1 of 9") == 0);
        CHECK(told(two + "/install/inventory", "games") == 1);
    }

    std::printf(failures ? "push_test: %d failed\n" : "push_test: ok\n", failures);
    return failures ? 1 : 0;
}
