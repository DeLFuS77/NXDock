// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The files copied to an install folder in this session with the computer. They are installed
// as they arrive and never kept, but the folder still lists them until the session ends, as the
// computer expects to find what it has just made: it can look at it, rename it and delete it, so
// copying the same file again (after an install that failed) can replace it (as Sphaira's
// folder in memory does).
//
// A folder dragged from the computer is made here too, only in this list (nothing is written to
// the card): the computer then sends each file of it with the folder as its parent. Paths have
// "/" between their parts, as the storages take them.

#include "mtp_proto.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace nxdock::mtp {

// What an install folder does with a file the computer copies to `path` (inside it).
enum class InstallKind {
    Refuse, // not a game, loose in the install folder: refused, as before
    Game,   // a game: installed as it arrives
    Ignore, // not a game, inside a folder dragged there: taken and dropped, with no error
};

// `format`: the kind of game of the name (GameFormat of file_source), empty when it is not one.
inline InstallKind InstallKindOf(const std::string& path, const std::string& format) {
    if (!format.empty()) return InstallKind::Game;
    return path.find('/') == std::string::npos ? InstallKind::Refuse : InstallKind::Ignore;
}

// The last part of a path, and the folder it is in ("" for the root).
inline std::string BaseName(const std::string& path) {
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
inline std::string DirName(const std::string& path) {
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

class SessionFiles {
public:
    void Clear() { m_files.clear(); }
    // a file copied, or copied again: one entry for each path
    void Add(const std::string& path, uint64_t size) {
        Remove(path);
        Entry e;
        e.name = path;
        e.size = size;
        m_files.push_back(e);
    }
    // a folder made by the computer; false when a file has that path. Its parent is made too,
    // should the computer not have made it first.
    bool AddDir(const std::string& path) {
        if (path.empty()) return true;
        const auto it = Find(path);
        if (it != m_files.end()) return it->dir;
        if (!AddDir(DirName(path))) return false;
        Entry e;
        e.name = path;
        e.dir = true;
        m_files.push_back(e);
        return true;
    }
    bool Has(const std::string& path) const { return Find(path) != m_files.end(); }
    bool HasDir(const std::string& path) const {
        if (path.empty()) return true;
        const auto it = Find(path);
        return it != m_files.end() && it->dir;
    }
    // a file, or a folder with all that is in it
    bool Remove(const std::string& path) {
        const auto it = Find(path);
        if (it == m_files.end()) return false;
        const bool dir = it->dir;
        m_files.erase(it);
        if (dir) {
            const std::string prefix = path + "/";
            m_files.erase(std::remove_if(m_files.begin(), m_files.end(), [&](const Entry& e) { return e.name.rfind(prefix, 0) == 0; }),
                          m_files.end());
        }
        return true;
    }
    // a file or a folder, with what is in it, to another path
    bool Rename(const std::string& from, const std::string& to) {
        if (from == to) return Has(from);
        const auto it = Find(from);
        if (it == m_files.end() || Has(to) || !HasDir(DirName(to))) return false;
        if (it->dir && to.rfind(from + "/", 0) == 0) return false; // into itself
        const std::string prefix = from + "/";
        for (auto& e : m_files) {
            if (e.name == from) e.name = to;
            else if (e.name.rfind(prefix, 0) == 0) e.name = to + "/" + e.name.substr(prefix.size());
        }
        return true;
    }
    // what is right inside the root, by its whole path, but `except` (the one arriving now,
    // listed on its own)
    void List(std::vector<Entry>& out, const std::string& except = {}) const { List(std::string(), out, except, false); }
    // what is right inside the folder `dir`; with `base`, each by its last part only (as a
    // storage lists a folder)
    void List(const std::string& dir, std::vector<Entry>& out, const std::string& except, bool base) const {
        for (const auto& e : m_files) {
            if (e.name == except || DirName(e.name) != dir) continue;
            out.push_back(e);
            if (base) out.back().name = BaseName(e.name);
        }
    }
    bool Stat(const std::string& path, Entry& out) const {
        const auto it = Find(path);
        if (it == m_files.end()) return false;
        out = *it;
        out.name = BaseName(path);
        return true;
    }

private:
    std::vector<Entry>::const_iterator Find(const std::string& path) const {
        return std::find_if(m_files.begin(), m_files.end(), [&](const Entry& e) { return e.name == path; });
    }
    std::vector<Entry>::iterator Find(const std::string& path) {
        return std::find_if(m_files.begin(), m_files.end(), [&](const Entry& e) { return e.name == path; });
    }

    std::vector<Entry> m_files;
};

} // namespace nxdock::mtp
