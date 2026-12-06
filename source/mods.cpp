// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "mods.hpp"
#include "ascii.hpp"
#include "mod_name.hpp"

#include "zip.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace nxdock {
namespace {

std::string Hex(unsigned long long id) {
    char t[20];
    std::snprintf(t, sizeof(t), "%016llX", id);
    return t;
}

bool IsHex16(const std::string& s) {
    return s.size() == 16 && std::all_of(s.begin(), s.end(), [](char c) { return std::isxdigit((unsigned char)c); });
}

std::vector<std::string> Split(const std::string& path) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find('/', start);
        parts.push_back(path.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return parts;
}

bool Known(const std::string& part) {
    const std::string l = AsciiUpper(part);
    return l == "ROMFS" || l == "EXEFS" || l == "CHEATS";
}

void MakeDirs(const std::string& file) {
    for (size_t i = file.find('/', file.find(":/") == std::string::npos ? 1 : file.find(":/") + 2); i != std::string::npos; i = file.find('/', i + 1)) {
        mkdir(file.substr(0, i).c_str(), 0777);
    }
}

bool Exists(const std::string& path);

// errno where turning a mod on failed, read at once (#15): the files cleaned up after change it
thread_local int t_errno = 0;

// The name the state files of a package go by: its safe name (#15), so a zip named in Korean,
// copied by hand, can be turned on too. A name the card takes is its own safe name. A package
// whose name was not safe but worked (accents) kept its files under that name before: they move
// to the safe one, and when they cannot they are used where they are. Only such a name costs a
// look at the card.
std::string StateName(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    const std::string key = SafeModName(pkg);
    if (key == pkg) return key;
    const std::string dir = state_dir + "/" + Hex(title_id) + "/";
    if (Exists(dir + key + ".txt") || Exists(dir + key + ".over")) return key;
    const bool list = Exists(dir + pkg + ".txt"), over = Exists(dir + pkg + ".over");
    if (!list && !over) return key;
    // all of it moves, or none: its copies (.backup) must stay with its .over, or turning it off
    // would take files away instead of putting them back
    const auto move = [&](const char* ext, bool there) {
        return !there || std::rename((dir + pkg + ext).c_str(), (dir + key + ext).c_str()) == 0;
    };
    const auto back = [&](const char* ext, bool there) {
        if (there) std::rename((dir + key + ext).c_str(), (dir + pkg + ext).c_str());
    };
    const bool copies = over && Exists(dir + pkg + ".backup");
    if (!move(".txt", list)) return pkg;
    if (!move(".over", over)) {
        back(".txt", list);
        return pkg;
    }
    if (!move(".backup", copies)) {
        back(".over", over);
        back(".txt", list);
        return pkg;
    }
    return key;
}

// The same package: `owner` (of a .over, or a name of the state folder) is its safe name or its
// name from before.
bool SameMod(const std::string& owner, const std::string& pkg) {
    return owner == pkg || owner == SafeModName(pkg);
}

// The state files of a package by its state name (StateName, read once for each work): its list,
// its .over and its copies.
std::string StateFile(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    return state_dir + "/" + Hex(title_id) + "/" + pkg + ".txt";
}

std::vector<std::string> ReadList(const std::string& path) {
    std::vector<std::string> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    char line[1024];
    while (std::fgets(line, sizeof(line), f)) {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        if (!l.empty()) out.push_back(l);
    }
    std::fclose(f);
    return out;
}

bool Exists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0;
}

// Every list of the game: the files other packages put.
std::vector<std::string> OwnedByOthers(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    std::vector<std::string> out;
    const std::string dir = state_dir + "/" + Hex(title_id);
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() < 5 || n.substr(n.size() - 4) != ".txt" || SameMod(n.substr(0, n.size() - 4), pkg)) continue;
        const auto list = ReadList(dir + "/" + n);
        out.insert(out.end(), list.begin(), list.end());
    }
    closedir(d);
    return out;
}

// #14: a package turned on over the files of another (an add-on on top of its base) writes down,
// in <name>.over, each file it replaced and whose it was ("" when it was there before any mod),
// and keeps a copy of it under <name>.backup/; turning it off puts them back.
std::string OverFile(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    return state_dir + "/" + Hex(title_id) + "/" + pkg + ".over";
}

std::string BackupPath(const std::string& state_dir, unsigned long long title_id, const std::string& pkg, const std::string& target) {
    return state_dir + "/" + Hex(title_id) + "/" + pkg + ".backup/" + target;
}

std::vector<std::pair<std::string, std::string>> ReadOver(const std::string& path) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& l : ReadList(path)) {
        const size_t tab = l.find('\t');
        out.push_back({l.substr(0, tab), tab == std::string::npos ? std::string() : l.substr(tab + 1)});
    }
    return out;
}

bool WriteOver(const std::string& path, const std::vector<std::pair<std::string, std::string>>& lines) {
    if (lines.empty()) return std::remove(path.c_str()) == 0 || !Exists(path);
    MakeDirs(path);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    for (const auto& [target, owner] : lines) std::fprintf(f, "%s\t%s\n", target.c_str(), owner.c_str());
    return std::fclose(f) == 0;
}

bool CopyFile(const std::string& from, const std::string& to) {
    FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) return false;
    MakeDirs(to);
    FILE* out = std::fopen(to.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<char> buffer(64 * 1024); // only while it copies
    bool ok = true;
    size_t n;
    while (ok && (n = std::fread(buffer.data(), 1, buffer.size(), in)) > 0) ok = std::fwrite(buffer.data(), 1, n, out) == n;
    ok = !std::ferror(in) && ok;
    std::fclose(in);
    if (std::fclose(out) != 0) ok = false;
    if (!ok) std::remove(to.c_str());
    return ok;
}

// The packages of the game with a list, by safe name (without .txt), but `pkg`. The owners kept in
// the .over files are these names too.
std::vector<std::string> OtherPackages(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    std::vector<std::string> out;
    DIR* d = opendir((state_dir + "/" + Hex(title_id)).c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.size() < 5 || n.substr(n.size() - 4) != ".txt" || SameMod(n.substr(0, n.size() - 4), pkg)) continue;
        out.push_back(n.substr(0, n.size() - 4));
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

// Whose file `target` is now: the package on top (one that went over it and that nothing went
// over in turn), else the one whose list has it; "" when no package put it.
std::string OwnerOf(const std::string& state_dir, unsigned long long title_id, const std::vector<std::string>& others, const std::string& target) {
    std::vector<std::string> listed, over, under;
    for (const auto& o : others) {
        const auto list = ReadList(StateFile(state_dir, title_id, o));
        if (std::find(list.begin(), list.end(), target) != list.end()) listed.push_back(o);
        for (const auto& [t, owner] : ReadOver(OverFile(state_dir, title_id, o))) {
            if (t != target) continue;
            over.push_back(o);
            under.push_back(owner);
        }
    }
    for (const auto& o : over) {
        if (std::find(under.begin(), under.end(), o) == under.end()) return o;
    }
    return listed.empty() ? std::string() : listed.front();
}

} // namespace

std::string ModsDir() {
    return "sdmc:/switch/NXDock/mods";
}

std::string ModsStateDir() {
    return "sdmc:/switch/NXDock/mods/.installed";
}

namespace {

std::string Build16(const std::string& build) {
    std::string out;
    for (char c : build) {
        if (std::isxdigit((unsigned char)c)) out += char(std::toupper((unsigned char)c));
        if (out.size() == 16) break;
    }
    return out;
}

std::vector<std::string> Names(const std::string& dir) {
    std::vector<std::string> out;
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] != '.') out.push_back(e->d_name);
    }
    closedir(d);
    return out;
}

bool EndsWithNoCase(const std::string& s, const char* end) {
    const size_t n = std::strlen(end);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++) {
        if (std::tolower((unsigned char)s[s.size() - n + i]) != std::tolower((unsigned char)end[i])) return false;
    }
    return true;
}

} // namespace

ModsAtRisk ModsAtRiskFor(const std::string& atmosphere, unsigned long long title_id, const std::string& old_build,
                         const std::string& new_build) {
    ModsAtRisk r;
    const std::string to = Build16(new_build), from = Build16(old_build);
    if (to.size() != 16 || (!from.empty() && from == to)) return r;
    const std::string contents = atmosphere + "/contents/" + Hex(title_id);
    // cheats: the files are named by build; one for the new build means it was looked after
    int cheats = 0;
    bool has_new = false;
    for (const auto& name : Names(contents + "/cheats")) {
        if (!EndsWithNoCase(name, ".txt")) continue;
        if (Build16(name.substr(0, name.size() - 4)) == to) has_new = true;
        cheats++;
    }
    r.cheats = has_new ? 0 : cheats;
    // IPS patches, named by the build they patch
    if (from.size() == 16) {
        for (const auto& folder : Names(atmosphere + "/exefs_patches")) {
            for (const auto& name : Names(atmosphere + "/exefs_patches/" + folder)) {
                if (EndsWithNoCase(name, ".ips") && Build16(name) == from) r.patches++;
            }
        }
    }
    // files that replace the program's own
    r.exefs = !Names(contents + "/exefs").empty();
    return r;
}

int ModErrno() {
    return t_errno;
}

std::string LibraryZipFile(const std::string& game_dir, const std::string& name) {
    const std::string file = SafeModFile(name);
    // one that came before under its own name (accents the card took) stays that one
    if (file != name && !Exists(game_dir + "/" + file) && Exists(game_dir + "/" + name)) return name;
    return file;
}

bool LibraryZipWanted(const std::string& game_dir, const std::string& state_dir, unsigned long long title_id, const std::string& file,
                      unsigned long long size) {
    struct stat st{};
    if (stat((game_dir + "/" + file).c_str(), &st) != 0) return true;
    if (size == 0 || (unsigned long long)st.st_size == size) return false; // here already
    return Exists(ModMarkPath(state_dir, title_id, file));                  // a newer one; never over the user's own
}

std::string ModMarkPath(const std::string& state_dir, unsigned long long title_id, const std::string& file) {
    return state_dir + "/" + Hex(title_id) + "/" + file + ".library";
}

const std::string& ModTitleOf(const std::vector<ModPackage>& pkgs, const std::string& key) {
    for (const auto& p : pkgs) {
        if (SafeModName(p.name) == key || p.name == key) return p.title.empty() ? p.name : p.title;
    }
    return key;
}

std::string ContentsDir(unsigned long long title_id) {
    return "sdmc:/atmosphere/contents/" + Hex(title_id);
}

std::string CheatBuild(const std::string& build) {
    if (!IsHex16(build)) return {};
    return AsciiUpper(build);
}


std::string ModTarget(const std::string& entry, unsigned long long title_id) {
    if (!zip::SafeName(entry) || entry.back() == '/') return {};
    auto parts = Split(entry);
    if (!parts.empty() && AsciiUpper(parts[0]) == "ATMOSPHERE") parts.erase(parts.begin());
    if (!parts.empty() && AsciiUpper(parts[0]) == "CONTENTS") parts.erase(parts.begin());
    if (!parts.empty() && IsHex16(parts[0])) {
        if (AsciiUpper(parts[0]) != Hex(title_id)) return {}; // for another game
        parts.erase(parts.begin());
    } else if (parts.size() > 1 && !Known(parts[0]) && Known(parts[1])) {
        parts.erase(parts.begin()); // the folder of the mod's name
    }
    if (parts.size() < 2 || !Known(parts[0])) return {};
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) out += (i ? "/" : "") + (i == 0 ? std::string(AsciiUpper(parts[0]) == "CHEATS" ? "cheats" : AsciiUpper(parts[0]) == "ROMFS" ? "romfs" : "exefs") : parts[i]);
    return out;
}

std::vector<ModPackage> ModPackages(const std::string& mods_dir, const std::string& state_dir, unsigned long long title_id) {
    std::vector<ModPackage> out;
    for (const std::string& dir : {mods_dir + "/" + Hex(title_id), mods_dir}) {
        DIR* d = opendir(dir.c_str());
        if (!d) continue;
        std::vector<std::string> names;
        while (const dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() > 4 && AsciiUpper(n.substr(n.size() - 4)) == ".ZIP") names.push_back(n);
        }
        closedir(d);
        std::sort(names.begin(), names.end());
        for (const auto& n : names) {
            ModPackage p;
            p.name = n.substr(0, n.size() - 4);
            p.path = dir + "/" + n;
            zip::Reader r;
            if (!r.Open(p.path)) continue;
            for (const auto& e : r.Entries()) {
                if (!ModTarget(e.name, title_id).empty()) {
                    p.files++;
                    p.bytes += e.size;
                }
            }
            if (!p.files) continue;
            if (std::any_of(out.begin(), out.end(), [&](const ModPackage& o) { return o.name == p.name; })) continue;
            const std::string key = StateName(state_dir, title_id, p.name);
            p.on = Exists(StateFile(state_dir, title_id, key));
            // a zip of the library is kept under a safe name; its own name is in its mark (#15)
            p.title = p.name;
            const auto mark = ReadList(ModMarkPath(state_dir, title_id, n));
            if (mark.size() > 1 && !mark[1].empty()) {
                p.title = mark[1];
                if (p.title.size() > 4 && AsciiUpper(p.title.substr(p.title.size() - 4)) == ".ZIP") p.title.resize(p.title.size() - 4);
            }
            // the mod it went over, for its row (#14)
            for (const auto& [t, owner] : ReadOver(OverFile(state_dir, title_id, key))) {
                (void)t;
                if (owner.empty()) p.over_before = true;
                else if (p.over.empty()) p.over = owner;
            }
            out.push_back(p);
        }
    }
    return out;
}

bool InstallMod(const ModPackage& pkg, unsigned long long title_id, const std::string& contents_dir, const std::string& state_dir,
                std::string& conflict, bool over, ModConflict* found) {
    zip::Reader r;
    if (!r.Open(pkg.path)) return false;
    const std::string me = StateName(state_dir, title_id, pkg.name);
    const auto others = OwnedByOthers(state_dir, title_id, pkg.name);
    const auto mine = ReadList(StateFile(state_dir, title_id, me));
    std::vector<std::pair<const zip::Entry*, std::string>> todo;
    std::vector<std::string> clashes;
    std::vector<std::pair<std::string, std::string>> replaced = ReadOver(OverFile(state_dir, title_id, me));
    for (const auto& e : r.Entries()) {
        const std::string target = ModTarget(e.name, title_id);
        if (target.empty()) continue;
        // another mod's file, or one that was there before: only when asked to go over it (#14);
        // one it already went over is its own (its copy is kept)
        const bool ours = std::find(mine.begin(), mine.end(), target) != mine.end();
        const bool went = std::any_of(replaced.begin(), replaced.end(), [&](const auto& l) { return l.first == target; });
        if (!went && (std::find(others.begin(), others.end(), target) != others.end() || (!ours && Exists(contents_dir + "/" + target)))) {
            clashes.push_back(target);
        }
        todo.push_back({&e, target});
    }
    if (!clashes.empty()) {
        conflict = clashes.front();
        const auto names = OtherPackages(state_dir, title_id, pkg.name);
        std::vector<std::pair<std::string, std::string>> fresh;
        for (const auto& t : clashes) fresh.push_back({t, OwnerOf(state_dir, title_id, names, t)});
        if (found) {
            *found = {};
            found->files = int(clashes.size());
            for (const auto& [t, owner] : fresh) {
                if (owner.empty()) found->before = true;
                else if (found->owner.empty()) found->owner = owner;
            }
        }
        if (!over) return false;
        // a copy of each file it replaces, before anything is written
        for (size_t i = 0; i < fresh.size(); i++) {
            const auto& [t, owner] = fresh[i];
            if (!CopyFile(contents_dir + "/" + t, BackupPath(state_dir, title_id, me, t))) {
                for (size_t j = 0; j < i; j++) std::remove(BackupPath(state_dir, title_id, me, fresh[j].first).c_str());
                return false;
            }
            replaced.push_back({t, owner});
        }
        if (!WriteOver(OverFile(state_dir, title_id, me), replaced)) return false;
    }
    // the list first: what is written can always be taken away again
    const std::string state = StateFile(state_dir, title_id, me);
    MakeDirs(state);
    FILE* list = std::fopen(state.c_str(), "wb");
    if (!list) {
        t_errno = errno;
        return false;
    }
    for (const auto& t : todo) std::fprintf(list, "%s\n", t.second.c_str());
    std::fclose(list);
    for (const auto& [entry, target] : todo) {
        const std::string path = contents_dir + "/" + target;
        MakeDirs(path);
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) {
            t_errno = errno;
            return false;
        }
        const bool ok = r.Extract(*entry, [f](const void* d, size_t n) { return std::fwrite(d, 1, n, f) == n; });
        t_errno = errno;
        const bool closed = std::fclose(f) == 0;
        if (!closed && ok) t_errno = errno;
        if (!closed || !ok) {
            std::remove(path.c_str()); // no half-written file left behind
            return false;
        }
    }
    return true;
}

bool RemoveMod(const ModPackage& pkg, unsigned long long title_id, const std::string& contents_dir, const std::string& state_dir) {
    const std::string me = StateName(state_dir, title_id, pkg.name);
    const std::string state = StateFile(state_dir, title_id, me);
    const auto list = ReadList(state);
    const auto replaced = ReadOver(OverFile(state_dir, title_id, me));
    // the files another package went over (#14) are its own now: they stay. Its copy of them (of
    // this package) is forgotten, so turning it off later takes them away; when this package had
    // gone over them in turn, what it kept passes to that one
    std::vector<std::string> covered;
    for (const auto& o : OtherPackages(state_dir, title_id, pkg.name)) {
        auto lines = ReadOver(OverFile(state_dir, title_id, o));
        bool changed = false;
        for (auto it = lines.begin(); it != lines.end();) {
            if (!SameMod(it->second, pkg.name)) {
                ++it;
                continue;
            }
            changed = true;
            covered.push_back(it->first);
            const std::string theirs = BackupPath(state_dir, title_id, o, it->first);
            std::remove(theirs.c_str());
            const auto mine = std::find_if(replaced.begin(), replaced.end(), [&](const auto& l) { return l.first == it->first; });
            const std::string kept = BackupPath(state_dir, title_id, me, it->first);
            if (mine != replaced.end() && Exists(kept) && (MakeDirs(theirs), true) && std::rename(kept.c_str(), theirs.c_str()) == 0) {
                it->second = mine->second;
                ++it;
            } else {
                it = lines.erase(it);
            }
        }
        if (changed) WriteOver(OverFile(state_dir, title_id, o), lines);
    }
    bool ok = true;
    std::vector<std::string> folders;
    for (const auto& target : list) {
        // only what InstallMod could have written: romfs, exefs or cheats inside the game's folder
        const std::string first = target.substr(0, target.find('/'));
        if (!zip::SafeName(target) || target.back() == '/' || target.find('/') == std::string::npos ||
            (first != "romfs" && first != "exefs" && first != "cheats")) {
            continue; // a bad line is skipped, never followed
        }
        if (std::find(covered.begin(), covered.end(), target) != covered.end()) continue;
        const std::string path = contents_dir + "/" + target;
        const auto back = std::find_if(replaced.begin(), replaced.end(), [&](const auto& l) { return l.first == target; });
        if (back != replaced.end()) {
            // a file it went over: the copy goes back in its place
            const std::string copy = BackupPath(state_dir, title_id, me, target);
            if (Exists(copy)) {
                std::remove(path.c_str());
                if (std::rename(copy.c_str(), path.c_str()) != 0) ok = false;
                continue;
            }
        }
        if (Exists(path) && std::remove(path.c_str()) != 0) ok = false;
        for (size_t i = target.find_last_of('/'); i != std::string::npos && i > 0; i = target.find_last_of('/', i - 1)) {
            folders.push_back(contents_dir + "/" + target.substr(0, i));
        }
    }
    // the folders left empty, the deepest first (rmdir leaves full ones); the folders of the
    // copies too
    for (const auto& [target, owner] : replaced) {
        (void)owner;
        const std::string base = state_dir + "/" + Hex(title_id) + "/" + me + ".backup";
        for (size_t i = target.find_last_of('/'); i != std::string::npos && i > 0; i = target.find_last_of('/', i - 1)) {
            folders.push_back(base + "/" + target.substr(0, i));
        }
        folders.push_back(base);
    }
    std::sort(folders.begin(), folders.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
    folders.erase(std::unique(folders.begin(), folders.end()), folders.end());
    for (const auto& f : folders) rmdir(f.c_str());
    if (ok) {
        std::remove(state.c_str());
        std::remove(OverFile(state_dir, title_id, me).c_str());
    }
    return ok;
}

std::vector<std::string> ModsOver(const std::string& state_dir, unsigned long long title_id, const std::string& pkg) {
    std::vector<std::string> out;
    for (const auto& o : OtherPackages(state_dir, title_id, pkg)) {
        for (const auto& [t, owner] : ReadOver(OverFile(state_dir, title_id, o))) {
            (void)t;
            if (SameMod(owner, pkg)) {
                out.push_back(o);
                break;
            }
        }
    }
    return out;
}

} // namespace nxdock
