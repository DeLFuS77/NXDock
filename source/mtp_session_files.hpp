// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The files copied to an install folder in this session with the computer. They are installed
// as they arrive and never kept, but the folder still lists them until the session ends, as the
// computer expects to find what it has just made: it can look at it, rename it and delete it, so
// copying the same file again (after an install that failed) can replace it (as Sphaira's
// folder in memory does).

#include "mtp_proto.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace nxdock::mtp {

class SessionFiles {
public:
    void Clear() { m_files.clear(); }
    // a file copied, or copied again: one entry for each name
    void Add(const std::string& name, uint64_t size) {
        Remove(name);
        Entry e;
        e.name = name;
        e.size = size;
        m_files.push_back(e);
    }
    bool Has(const std::string& name) const { return Find(name) != m_files.end(); }
    bool Remove(const std::string& name) {
        const auto it = Find(name);
        if (it == m_files.end()) return false;
        m_files.erase(it);
        return true;
    }
    bool Rename(const std::string& from, const std::string& to) {
        if (from == to) return Has(from);
        const auto it = Find(from);
        if (it == m_files.end() || Has(to)) return false;
        it->name = to;
        return true;
    }
    // every file but `except` (the one arriving now, listed on its own)
    void List(std::vector<Entry>& out, const std::string& except = {}) const {
        for (const auto& e : m_files) {
            if (e.name != except) out.push_back(e);
        }
    }

private:
    std::vector<Entry>::const_iterator Find(const std::string& name) const {
        return std::find_if(m_files.begin(), m_files.end(), [&](const Entry& e) { return e.name == name; });
    }
    std::vector<Entry>::iterator Find(const std::string& name) {
        return std::find_if(m_files.begin(), m_files.end(), [&](const Entry& e) { return e.name == name; });
    }

    std::vector<Entry> m_files;
};

} // namespace nxdock::mtp
