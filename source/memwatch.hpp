// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace nxdock::memwatch {

// A long task whose highest use of memory goes to memory.log when it ends: an install, compressing
// or checking games, MTP, a copy, a move or a dump, saves sent or brought back. A report takes
// memory.log with the other logs, so a task that ran out of memory says how near it came, and in
// which mode (an applet, from the Album, has far less).
class Task {
public:
    explicit Task(const char* name);
    ~Task();
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

private:
    friend void Sample(double now);
    friend void Read();
    const char* m_name;
    double m_start;
    size_t m_peak = 0;
};

// Called each frame by the main loop: while a task runs, the memory in use is read twice a second,
// one call into the allocator, and nothing at all while none runs.
void Sample(double now);

// The line a task leaves, as memory.log has it.
std::string Line(const char* name, size_t peak, size_t heap, bool applet, double seconds);

// What the console is asked, replaced by the tests: the bytes in use of the heap, its size, the
// mode, the time in seconds, and where a line goes.
struct System {
    std::function<size_t()> in_use;
    std::function<size_t()> heap;
    std::function<bool()> applet;
    std::function<double()> now;
    std::function<void(const std::string&)> write;
};
void SetSystemForTest(System system);

} // namespace nxdock::memwatch
