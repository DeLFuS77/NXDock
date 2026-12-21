// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "memwatch.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <vector>

#ifdef __SWITCH__
#include <malloc.h>
#include <switch.h>
#include <sys/stat.h>

// the heap libnx gives the allocator (newlib's sbrk works inside it)
extern "C" char* fake_heap_start;
extern "C" char* fake_heap_end;
#endif

namespace nxdock::memwatch {

namespace {

constexpr double kEvery = 0.5;                     // seconds between two reads while a task runs
constexpr long kMaxLog = 256 * 1024;               // a longer memory.log starts over
constexpr const char* kLog = "sdmc:/switch/NXDock/memory.log";

System DefaultSystem() {
    System s;
#ifdef __SWITCH__
    s.in_use = [] { return size_t(mallinfo().uordblks); };
    s.heap = [] { return size_t(fake_heap_end - fake_heap_start); };
    s.applet = [] {
        const AppletType type = appletGetAppletType();
        return type != AppletType_Application && type != AppletType_SystemApplication;
    };
    s.now = [] { return double(armTicksToNs(armGetSystemTick())) / 1e9; };
    s.write = [](const std::string& line) {
        struct stat st {};
        const bool long_log = stat(kLog, &st) == 0 && st.st_size > kMaxLog;
        if (std::FILE* f = std::fopen(kLog, long_log ? "w" : "a")) {
            char when[32] = "";
            const std::time_t t = std::time(nullptr);
            if (const std::tm* tm = std::localtime(&t)) std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M", tm);
            std::fprintf(f, "%s %s\n", when, line.c_str());
            std::fclose(f);
        }
    };
#else
    s.in_use = [] { return size_t(0); };
    s.heap = [] { return size_t(0); };
    s.applet = [] { return false; };
    s.now = [] { return 0.0; };
    s.write = [](const std::string&) {};
#endif
    return s;
}

std::mutex g_mutex;
System g_system = DefaultSystem();
std::vector<Task*> g_tasks; // under g_mutex
std::atomic<int> g_running{0};
double g_last = -1e9; // under g_mutex

} // namespace

void SetSystemForTest(System system) {
    std::lock_guard lock(g_mutex);
    g_system = std::move(system);
    g_last = -1e9;
}

// one read, for every task running
void Read() {
    std::function<size_t()> in_use;
    {
        std::lock_guard lock(g_mutex);
        in_use = g_system.in_use;
    }
    const size_t used = in_use(); // the allocator asked outside the lock
    std::lock_guard lock(g_mutex);
    for (Task* t : g_tasks) t->m_peak = std::max(t->m_peak, used);
}

Task::Task(const char* name) : m_name(name) {
    {
        std::lock_guard lock(g_mutex);
        m_start = g_system.now();
        g_tasks.push_back(this);
    }
    g_running++;
    Read();
}

Task::~Task() {
    Read();
    std::string line;
    {
        std::lock_guard lock(g_mutex);
        g_tasks.erase(std::remove(g_tasks.begin(), g_tasks.end(), this), g_tasks.end());
        line = Line(m_name, m_peak, g_system.heap(), g_system.applet(), g_system.now() - m_start);
    }
    g_running--;
    std::function<void(const std::string&)> write;
    {
        std::lock_guard lock(g_mutex);
        write = g_system.write;
    }
    write(line); // the card written outside the lock: a read of the main loop does not wait on it
}

void Sample(double now) {
    if (g_running.load(std::memory_order_relaxed) == 0) return;
    {
        std::lock_guard lock(g_mutex);
        if (now - g_last < kEvery) return;
        g_last = now;
    }
    Read();
}

std::string Line(const char* name, size_t peak, size_t heap, bool applet, double seconds) {
    constexpr double kMiB = 1024.0 * 1024.0;
    char text[192];
    const int percent = heap ? int((peak * 100 + heap / 2) / heap) : 0;
    const long s = long(std::max(0.0, seconds) + 0.5);
    std::snprintf(text, sizeof(text), "%s: at most %.1f of %.1f MiB of heap (%d %%), %s, %ldm%02lds", name, double(peak) / kMiB,
                  double(heap) / kMiB, percent, applet ? "applet" : "application", s / 60, s % 60);
    return text;
}

} // namespace nxdock::memwatch
