// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The most memory a task took: read while it runs, at most twice a second, nothing read while
// none runs, tasks at once each with its own, and the line memory.log gets.
#include "memwatch.hpp"

#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace nxdock;

static int failures = 0;
static void Expect(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

int main() {
    constexpr size_t MiB = 1024 * 1024;
    size_t used = 10 * MiB;
    int reads = 0;
    double now = 100.0;
    std::vector<std::string> lines;
    std::mutex lines_mutex; // tasks of several threads write at once
    memwatch::System system;
    system.in_use = [&] { reads++; return used; };
    system.heap = [] { return size_t(400 * MiB); };
    system.applet = [] { return true; };
    system.now = [&] { return now; };
    system.write = [&](const std::string& line) {
        std::lock_guard lock(lines_mutex);
        lines.push_back(line);
    };
    memwatch::SetSystemForTest(system);

    memwatch::Sample(now);
    Expect(reads == 0, "nothing is read while no task runs");

    {
        memwatch::Task install("install");
        Expect(reads == 1, "a task reads the memory when it starts");
        used = 120 * MiB;
        memwatch::Sample(now + 0.1);
        Expect(reads == 2, "the first frame of a task reads");
        used = 300 * MiB;
        memwatch::Sample(now + 0.3);
        Expect(reads == 2, "not again before half a second");
        memwatch::Sample(now + 0.7);
        Expect(reads == 3, "again after half a second");
        {
            memwatch::Task mtp("MTP");
            used = 50 * MiB;
        }
        Expect(lines.size() == 1 && lines[0].find("MTP: at most 300.0 of 400.0 MiB") == 0,
               "a task inside another has its own peak, from its start");
        used = 20 * MiB;
        now += 125;
    }
    Expect(lines.size() == 2, "each task leaves one line");
    Expect(lines.size() == 2 && lines[1] == "install: at most 300.0 of 400.0 MiB of heap (75 %), applet, 2m05s",
           "the line of the install: its peak, the heap, the mode and how long");
    const int before = reads;
    memwatch::Sample(now + 10);
    Expect(reads == before, "nothing read once the tasks ended");

    Expect(memwatch::Line("files", 0, 0, false, 0.2) == "files: at most 0.0 of 0.0 MiB of heap (0 %), application, 0m00s",
           "a heap not known gives no division by zero");

    // tasks from several threads at once, as installs, MTP and copies run
    used = 64 * MiB;
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; i++) {
        threads.emplace_back([] {
            for (int k = 0; k < 200; k++) memwatch::Task t("thread");
        });
    }
    for (int k = 0; k < 2000; k++) memwatch::Sample(now + 20 + k);
    for (auto& t : threads) t.join();
    Expect(lines.size() == 2 + 8 * 200, "every task of the threads left its line");

    std::printf(failures ? "memwatch_test: %d failed\n" : "memwatch_test: ok\n", failures);
    return failures ? 1 : 0;
}
