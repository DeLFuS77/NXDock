// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2027 DeLFuS77
//
// The lookups of names that can be cancelled (source/lookup.hpp), with a pretend DNS that does not
// answer: nothing that closes waits for it.
#include "lookup.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>

using namespace nxdock;
using Clock = std::chrono::steady_clock;

namespace {

int g_failed = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        g_failed++;
    }
}

std::mutex g_mutex;
std::map<uint32_t, bool> g_running; // by handle: whether it was cancelled
std::atomic<int> g_lost{0};         // the cancels that come before the lookup

void Cancel(uint32_t handle) {
    std::lock_guard lock(g_mutex);
    const auto it = g_running.find(handle);
    if (it == g_running.end()) g_lost++; // the system does not know it yet: it hears nothing
    else it->second = true;
}

// a lookup that nobody answers: it fails after 20 s, or once it is cancelled
int Silent(uint32_t handle, int late_ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(late_ms));
    {
        std::lock_guard lock(g_mutex);
        g_running[handle] = false;
    }
    const auto until = Clock::now() + std::chrono::seconds(20);
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        std::lock_guard lock(g_mutex);
        if (g_running[handle] || Clock::now() > until) {
            g_running.erase(handle);
            return 2;
        }
    }
}

double Since(Clock::time_point at) {
    return std::chrono::duration<double>(Clock::now() - at).count();
}

} // namespace

int main() {
    {
        // one that is answered gives what it says
        lookup::Table table(Cancel);
        Check(table.Run(1, 4, [] { return 0; }) == 0, "an answer is given as it is");
    }
    {
        // four, one after another, as the check of Safety: ending its thread ends the one under way
        lookup::Table table(Cancel);
        std::atomic<bool> stop{false}, done{false};
        std::atomic<int> tried{0};
        std::thread four([&] {
            for (uint32_t i = 10; i < 14 && !stop; i++) {
                tried++;
                table.Run(i, 4, [i] { return Silent(i, 30); });
            }
            done = true;
        });
        std::atomic<int> other{-1};
        std::thread another([&] { other = table.Run(20, 4, [] { return Silent(20, 0); }); });
        std::this_thread::sleep_for(std::chrono::milliseconds(5)); // the first has not begun yet
        const auto at = Clock::now();
        stop = true;
        while (!done) {
            table.Stop(four.get_id());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        four.join();
        Check(Since(at) < 2 && tried == 1, "ending a thread does not wait for its lookups");
        Check(g_lost > 0, "the test cancels one before it began too");
        Check(other == -1, "the one of another thread goes on");

        // and closing ends the others, and lets none begin
        const auto closing = Clock::now();
        table.Close(5000);
        another.join();
        Check(Since(closing) < 2 && other == 2, "closing ends every lookup");
        bool began = false;
        Check(table.Run(30, 4, [&] { began = true; return 0; }) == 4 && !began, "no lookup begins once closed");
    }
    {
        // one without a handle cannot be cancelled: closing gives up on it in its time
        lookup::Table table(Cancel);
        std::atomic<bool> let{false};
        std::thread stuck([&] { table.Run(0, 4, [&] { while (!let) std::this_thread::sleep_for(std::chrono::milliseconds(2)); return 0; }); });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const auto at = Clock::now();
        table.Close(200);
        Check(Since(at) >= 0.2 && Since(at) < 2, "closing waits no longer than it was told");
        let = true;
        stuck.join();
    }
    if (g_failed) return 1;
    std::puts("lookup: ok");
    return 0;
}
