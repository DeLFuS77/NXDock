// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "sdfile.hpp"

#include <sys/stat.h>

#include <cstdio>

namespace nxdock::sdfile {

bool Exists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0;
}

bool Read(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

namespace {

bool WriteAll(const std::string& path, const std::string& bytes) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    const bool closed = std::fclose(f) == 0;
    if (!wrote || !closed) {
        std::remove(path.c_str());
        return false;
    }
    return true;
}

} // namespace

void MakeDirsFor(const std::string& path) {
    const size_t root = path.find(":/");
    for (size_t i = path.find('/', root == std::string::npos ? 1 : root + 2); i != std::string::npos; i = path.find('/', i + 1)) {
        mkdir(path.substr(0, i).c_str(), 0777);
    }
}

bool Write(const std::string& path, const std::string& text, bool backup) {
    MakeDirsFor(path);
    std::string before;
    const bool had = Read(path, before);
    if (!had && Exists(path)) return false; // there and unreadable: never written over
    if (had && before == text) return true;
    if (had && backup && !Exists(path + ".nxdock-bak") && !WriteAll(path + ".nxdock-bak", before)) return false;
    const std::string tmp = path + ".nxdock-tmp";
    if (!WriteAll(tmp, text)) return false;
    // FAT32 does not rename over a file: the old one goes first
    if (had && std::remove(path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        if (had) WriteAll(path, before);
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool Remove(const std::string& path) {
    return std::remove(path.c_str()) == 0 || !Exists(path);
}

} // namespace nxdock::sdfile
