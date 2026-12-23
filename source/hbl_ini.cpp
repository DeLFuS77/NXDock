// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "hbl_ini.hpp"
#include "ascii.hpp"

#include <array>
#include <cctype>
#include <cstdlib>
#include <vector>

namespace nxdock {

namespace {

constexpr unsigned long long kAlbum = 0x010000000000100DULL;
constexpr int kSlots = 8;

struct Line {
    std::string text, end;
};

std::vector<Line> Split(const std::string& ini) {
    std::vector<Line> out;
    size_t at = 0;
    while (at < ini.size()) {
        const size_t nl = ini.find('\n', at);
        if (nl == std::string::npos) {
            out.push_back({ini.substr(at), ""});
            break;
        }
        size_t stop = nl;
        if (stop > at && ini[stop - 1] == '\r') stop--;
        out.push_back({ini.substr(at, stop - at), ini.substr(stop, nl + 1 - stop)});
        at = nl + 1;
    }
    return out;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

std::string SectionOf(const std::string& line) {
    const std::string t = Trim(line);
    if (t.size() < 2 || t.front() != '[') return {};
    const size_t close = t.find(']');
    return close == std::string::npos ? std::string() : AsciiLower(Trim(t.substr(1, close - 1)));
}

// "name = value" of a line not commented out; `at` is where the value starts.
bool Pair(const std::string& line, std::string& name, std::string& value, size_t& at) {
    const std::string t = Trim(line);
    if (t.empty() || t.front() == ';' || t.front() == '#') return false;
    const size_t eq = line.find_first_of("=:");
    if (eq == std::string::npos) return false;
    name = AsciiLower(Trim(line.substr(0, eq)));
    at = eq + 1;
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) at++;
    size_t end = at;
    // a note after the value starts with a ";" behind a space
    while (end < line.size() && !(line[end] == ';' && end > at && std::isspace(static_cast<unsigned char>(line[end - 1])))) end++;
    value = Trim(line.substr(at, end - at));
    return true;
}

// The number of "<base>" (0) or "<base>_<n>", -1 when it is another name.
int SlotOf(const std::string& name, const std::string& base) {
    if (name == base) return 0;
    if (name.size() == base.size() + 2 && name.compare(0, base.size(), base) == 0 && name[base.size()] == '_') {
        const char c = name.back();
        if (c >= '0' && c < '0' + kSlots) return c - '0';
    }
    return -1;
}

struct Slots {
    std::array<unsigned long long, kSlots> program{kAlbum}; // the first is the Album when the file says nothing
    std::array<std::string, kSlots> key{"!R"};
    std::array<bool, kSlots> written{}; // the key is in the file
    int header = -1;                    // the line of the first [hbl_config]
};

Slots ReadSlots(const std::vector<Line>& lines) {
    Slots s;
    bool in = false;
    for (size_t i = 0; i < lines.size(); i++) {
        const std::string section = SectionOf(lines[i].text);
        if (!section.empty()) {
            in = section == "hbl_config";
            if (in && s.header < 0) s.header = int(i);
            continue;
        }
        std::string name, value;
        size_t at = 0;
        if (!in || !Pair(lines[i].text, name, value, at)) continue;
        if (const int n = SlotOf(name, "program_id"); n >= 0) {
            s.program[size_t(n)] = std::strtoull(value.c_str(), nullptr, 16);
        } else if (const int k = SlotOf(name, "override_key"); k >= 0) {
            s.key[size_t(k)] = value;
            s.written[size_t(k)] = true;
        }
    }
    return s;
}

} // namespace

AlbumHbl ReadAlbumHbl(const std::string& ini) {
    const Slots s = ReadSlots(Split(ini));
    AlbumHbl out;
    out.opens = false;
    for (size_t i = 0; i < kSlots; i++) {
        if (s.program[i] != kAlbum || s.key[i].empty()) continue;
        const bool opens = s.key[i][0] == '!';
        if (out.key.empty() || opens) out.key = opens ? s.key[i].substr(1) : s.key[i];
        out.opens = out.opens || opens;
    }
    return out;
}

std::string SetAlbumHbl(const std::string& ini, bool opens) {
    if (ReadAlbumHbl(ini).opens == opens) return ini;
    auto lines = Split(ini);
    const std::string nl = ini.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const Slots s = ReadSlots(lines);
    // the lines of the keys of the Album: the "!" put or taken
    bool in = false, changed = false;
    for (auto& l : lines) {
        const std::string section = SectionOf(l.text);
        if (!section.empty()) {
            in = section == "hbl_config";
            continue;
        }
        std::string name, value;
        size_t at = 0;
        if (!in || !Pair(l.text, name, value, at) || value.empty()) continue;
        const int k = SlotOf(name, "override_key");
        if (k < 0 || s.program[size_t(k)] != kAlbum) continue;
        const bool now = value[0] == '!';
        if (now && !opens) l.text.erase(at, 1);
        if (!now && opens) l.text.insert(at, "!");
        changed = true;
    }
    if (!s.written[0] && s.program[0] == kAlbum && (!opens || !changed)) {
        // the Album as Atmosphère has it by itself: its key in a line of its own
        const std::string text = std::string("override_key_0=") + (opens ? "!R" : "R");
        if (s.header >= 0) {
            Line& h = lines[size_t(s.header)];
            if (h.end.empty()) h.end = nl;
            lines.insert(lines.begin() + s.header + 1, Line{text, nl});
        } else {
            if (!lines.empty() && lines.back().end.empty()) lines.back().end = nl;
            lines.push_back({"[hbl_config]", nl});
            lines.push_back({text, nl});
        }
    }
    std::string out;
    for (const auto& l : lines) out += l.text + l.end;
    return out;
}

} // namespace nxdock
