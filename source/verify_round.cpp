// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "verify_round.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace nxdock {
namespace {

constexpr const char* kFirstLine = "NXDock verify round 1";
constexpr long long kTooOld = 7 * 24 * 3600;

std::string Quote(const std::string& s) {
    std::string out = "\"";
    char t[8];
    for (const unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += char(c);
        } else if (c < 0x20) {
            std::snprintf(t, sizeof(t), "\\u%04x", c);
            out += t;
        } else {
            out += char(c);
        }
    }
    return out + "\"";
}

std::string Hex(unsigned long long id) {
    char t[20];
    std::snprintf(t, sizeof(t), "%016llX", id);
    return t;
}

// on one line, between tabs
std::string Plain(std::string s) {
    std::replace_if(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
    return s;
}

std::vector<std::string> Split(const std::string& s, char by) {
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t at; (at = s.find(by, from)) != std::string::npos; from = at + 1) out.push_back(s.substr(from, at - from));
    out.push_back(s.substr(from));
    return out;
}

bool Id(const std::string& s, unsigned long long& out) {
    if (s.size() != 16 || s.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return false;
    out = std::strtoull(s.c_str(), nullptr, 16);
    return out != 0;
}

} // namespace

std::string VerifyRoundJson(const VerifyRound& r, bool running, const char* stopped) {
    std::string bad;
    for (const auto& [app, b] : r.bad) {
        std::string parts;
        for (const auto& p : b.parts) parts += (parts.empty() ? "" : ",") + Quote(p);
        bad += (bad.empty() ? "{\"titleId\":\"" : ",{\"titleId\":\"") + Hex(app) + "\",\"name\":" + Quote(b.name) + ",\"parts\":[" + parts + "]" +
               (b.failed ? ",\"failed\":true" : "") + "}";
    }
    return "{\"done\":" + std::to_string(r.at) + ",\"total\":" + std::to_string(r.apps.size()) + ",\"running\":" + (running ? "true" : "false") +
           (stopped ? ",\"stopped\":" + Quote(stopped) : std::string{}) + ",\"bad\":[" + bad + "]}";
}

std::string FormatVerifyRound(const VerifyRound& r) {
    std::string out = std::string(kFirstLine) + "\nurl\t" + Plain(r.url) + "\nwhen\t" + std::to_string(r.when) + "\nat\t" + std::to_string(r.at) +
                      "\nasked\t" + (r.asked ? "1" : "0") + "\n";
    for (const auto app : r.apps) out += "app\t" + Hex(app) + "\n";
    for (const auto& [app, b] : r.bad) {
        out += "bad\t" + Hex(app) + "\t" + (b.failed ? "1" : "0") + "\t" + Plain(b.name);
        for (const auto& p : b.parts) out += "\t" + Plain(p);
        out += "\n";
    }
    return out + "end\n"; // one written halfway is not read
}

bool ParseVerifyRound(const std::string& text, const std::string& url, long long now, VerifyRound& out) {
    const auto lines = Split(text, '\n');
    if (lines.size() < 3 || lines[0] != kFirstLine || lines[lines.size() - 2] != "end") return false;
    VerifyRound r;
    for (const auto& line : lines) {
        const auto f = Split(line, '\t');
        unsigned long long app = 0;
        if (f.size() < 2) continue;
        if (f[0] == "url") r.url = f[1];
        else if (f[0] == "when") r.when = std::atoll(f[1].c_str());
        else if (f[0] == "at") r.at = std::strtoul(f[1].c_str(), nullptr, 10);
        else if (f[0] == "asked") r.asked = f[1] == "1";
        else if (f[0] == "app" && Id(f[1], app)) r.apps.push_back(app);
        else if (f[0] == "bad" && f.size() >= 4 && Id(f[1], app)) r.bad[app] = {f[3], {f.begin() + 4, f.end()}, f[2] == "1"};
    }
    // a clock put back is not taken for an old one
    if (!r.Left() || r.url != Plain(url) || now - r.when > kTooOld) return false;
    out = std::move(r);
    return true;
}

bool SaveVerifyRound(const std::string& path, const VerifyRound& r) {
    const std::string text = FormatVerifyRound(r), beside = path + ".new";
    FILE* f = std::fopen(beside.c_str(), "wb");
    if (!f) return false;
    const bool written = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0 || !written) {
        std::remove(beside.c_str());
        return false;
    }
    std::remove(path.c_str()); // the card does not rename over a file
    return std::rename(beside.c_str(), path.c_str()) == 0;
}

void ForgetVerifyRound(const std::string& path) {
    std::remove(path.c_str());
    std::remove((path + ".new").c_str());
}

bool LoadVerifyRound(const std::string& path, const std::string& url, long long now, VerifyRound& out) {
    // the one beside it too: cut between the two
    for (const auto& name : {path, path + ".new"}) {
        FILE* f = std::fopen(name.c_str(), "rb");
        if (!f) continue;
        std::string text;
        char part[4096];
        for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0 && text.size() < 4u * 1024 * 1024;) text.append(part, n);
        std::fclose(f);
        if (ParseVerifyRound(text, url, now, out)) return true;
    }
    return false;
}

} // namespace nxdock
