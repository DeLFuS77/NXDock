// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "compress_meta.hpp"

#include <dirent.h>
#include <sys/stat.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nxdock {
namespace {

bool EndsWithNoCase(const std::string& s, const char* end) {
    const size_t n = std::strlen(end);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++) {
        if (std::tolower((unsigned char)s[s.size() - n + i]) != std::tolower((unsigned char)end[i])) return false;
    }
    return true;
}

bool Exists(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

int CountIps(const std::string& dir) {
    int n = 0;
    DIR* d = opendir(dir.c_str());
    if (!d) return 0;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        if (EndsWithNoCase(name, ".ips")) n++;
        else n += CountIps(dir + "/" + name); // a folder per patch set
    }
    closedir(d);
    return n;
}

// Whether a file holds a text, read a piece at a time (a template of a few KB).
bool FileHas(const std::string& path, const char* text) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    std::string all;
    char buf[1024];
    size_t n;
    while (all.size() < 256 * 1024 && (n = std::fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    std::fclose(f);
    return all.find(text) != std::string::npos;
}

} // namespace

bool AtmosphereEmbedsPatches() {
#ifdef __SWITCH__
    // the Atmosphère of borntohonk ("Atmosphère+") patches the file system inside mesosphère and
    // loader, with no file on the SD card; its exosphère answers two settings of its own (65013, the
    // patches turned off, and 65014), which the Atmosphère of Atmosphere-NX refuses
    static int known = -1;
    if (known < 0) {
        known = 0;
        if (R_SUCCEEDED(splInitialize())) {
            u64 v = 0;
            if (R_SUCCEEDED(splGetConfig(SplConfigItem(65013), &v))) known = 1;
            splExit();
        }
    }
    return known == 1;
#else
    return false;
#endif
}

std::vector<CompressedGame> LoadCompressed(const std::string& path) {
    std::vector<CompressedGame> out;
    FILE* f = std::fopen(path.c_str(), "r");
    // the list being saved when the console went off: the old one deleted, the new one whole in
    // .tmp (SaveCompressed writes it whole before it takes the place of the old)
    if (!f) f = std::fopen((path + ".tmp").c_str(), "r");
    if (!f) return out;
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        char program[40] = {};
        unsigned long long app = 0, saved = 0;
        long long when = 0;
        if (std::sscanf(line, "%llx %39s %llu %lld", &app, program, &saved, &when) == 4 && std::strlen(program) == 32) {
            out.push_back({app, program, saved, when});
        }
    }
    std::fclose(f);
    return out;
}

unsigned long long DlcSaved(const std::vector<CompressedGame>& marks, unsigned long long app) {
    unsigned long long saved = 0;
    for (const auto& m : marks) {
        if (IsDlc(m.app_id) && DlcGame(m.app_id) == app) saved += m.saved;
    }
    return saved;
}

unsigned long long SavedNow(const std::vector<CompressedGame>& marks, const std::function<bool(unsigned long long)>& installed) {
    unsigned long long saved = 0;
    for (const auto& m : marks) {
        if (m.saved && installed(m.app_id)) saved += m.saved;
    }
    return saved;
}

bool SavePendingRecords(const std::string& path, unsigned long long app, const std::vector<PendingRecord>& records) {
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    bool ok = std::fprintf(f, "%016llX %zu\n", app, records.size()) > 0;
    for (const auto& r : records) {
        ok = ok && std::fprintf(f, "%016llX %u %u %u\n", r.id, r.version, unsigned(r.type), unsigned(r.storage)) > 0;
    }
    return std::fclose(f) == 0 && ok;
}

bool LoadPendingRecords(const std::string& path, unsigned long long& app, std::vector<PendingRecord>& records) {
    records.clear();
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char line[128];
    size_t count = 0;
    bool ok = std::fgets(line, sizeof(line), f) && std::sscanf(line, "%llx %zu", &app, &count) == 2 && count > 0 && count <= 64;
    while (ok && records.size() < count && std::fgets(line, sizeof(line), f)) {
        PendingRecord r;
        unsigned type = 0, storage = 0;
        if (std::sscanf(line, "%llx %u %u %u", &r.id, &r.version, &type, &storage) != 4 || type > 0xFF || storage > 0xFF) {
            ok = false;
            break;
        }
        r.type = (unsigned char)type;
        r.storage = (unsigned char)storage;
        records.push_back(r);
    }
    std::fclose(f);
    // whole, or nothing is pushed from it
    return ok && records.size() == count;
}

bool SaveCompressed(const std::string& path, const std::vector<CompressedGame>& games) {
    if (games.empty()) {
        std::remove(path.c_str());
        return true;
    }
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return false;
    for (const auto& g : games) std::fprintf(f, "%016llX %s %llu %lld\n", g.app_id, g.program.c_str(), g.saved, g.when);
    if (std::fclose(f) != 0) return false;
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

Sigpatches FindSigpatches(const std::string& sd, bool embedded) {
    Sigpatches s;
    // the patches inside Atmosphère: asked on the console, else told by the template of its
    // exosphere.ini, which only that Atmosphère has with the settings of its patches
    if (embedded || FileHas(sd + "/atmosphere/config_templates/exosphere.ini", "enable_es_patches")) {
        s.found = true;
        s.how = "Atmosphère+";
        return s;
    }
    if (CountIps(sd + "/atmosphere/kip_patches/fs_patches") > 0) {
        s.found = true;
        s.how = "atmosphere/kip_patches/fs_patches";
        return s;
    }
    if (Exists(sd + "/atmosphere/contents/420000000000000B/exefs.nsp")) {
        s.found = true;
        s.how = "sys-patch";
        return s;
    }
    if (FILE* f = std::fopen((sd + "/bootloader/patches.ini").c_str(), "r")) {
        char line[256];
        while (std::fgets(line, sizeof(line), f)) {
            if (std::strncmp(line, "[FS:", 4) == 0) {
                s.found = true;
                s.how = "bootloader/patches.ini";
                break;
            }
        }
        std::fclose(f);
    }
    return s;
}

const Sigpatches& SigpatchCache::Get(const std::string& sd) {
    if (!m_read) {
        m_found = FindSigpatches(sd, AtmosphereEmbedsPatches());
        m_read = true;
    }
    return m_found;
}

bool SigpatchLine(bool option_on, SigpatchCache& cache, const std::string& sd) {
    return option_on && !cache.Get(sd).found;
}

} // namespace nxdock
