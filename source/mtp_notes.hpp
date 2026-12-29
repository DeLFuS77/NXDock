// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <functional>
#include <string>
#include <utility>

namespace nxdock::mtp {

// What the computer deletes and renames, written down so files that went can be explained. With a
// limit for each connection: a computer may delete a folder file by file, each line is a write to
// the SD card, and mtp.log starts over once it is long, which would lose the first ones.
class ChangeNotes {
public:
    using Write = std::function<void(const std::string& line)>;
    explicit ChangeNotes(Write write, unsigned limit = 100) : m_write(std::move(write)), m_limit(limit) {}
    void Add(const std::string& line) {
        if (m_lines == m_limit) {
            m_more++;
            return;
        }
        m_lines++;
        m_write(line);
    }
    // the connection ended: how many were left out, and the next one starts with none
    void End() {
        if (m_more) m_write("and " + std::to_string(m_more) + " more deleted or renamed");
        m_lines = m_more = 0;
    }

private:
    Write m_write;
    unsigned m_limit, m_lines = 0, m_more = 0;
};

} // namespace nxdock::mtp
