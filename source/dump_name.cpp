// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "dump_name.hpp"

#include <cstdio>

namespace nxdock {
namespace {

constexpr const char* kName = "{TITLE_NAME}";
constexpr const char* kId = "{TITLE_ID}";
constexpr const char* kText = "{VERSION_TXT}";
constexpr unsigned char kUpdate = 0x81, kDlc = 0x82;
constexpr size_t kLongest = 200; // bytes: a FAT32 name has 255 characters, with what a second copy adds

bool Has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

bool Replace(std::string& s, const std::string& from, const std::string& to) {
    bool any = false;
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) {
        s.replace(at, from.size(), to);
        any = true;
    }
    return any;
}

// The signs FAT32 does not take as spaces, and never two spaces together.
std::string Clean(const std::string& s) {
    static const std::string bad = "/\\:*?\"<>|";
    std::string out;
    for (const char c : s) {
        const char put = (unsigned char)c < 0x20 || c == 0x7F || bad.find(c) != std::string::npos ? ' ' : c;
        if (put == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += put;
    }
    return out;
}

void Trim(std::string& s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    const size_t first = s.find_first_not_of(' ');
    s.erase(0, first == std::string::npos ? s.size() : first);
}

// The first `bytes` of a text, or fewer: never half a character.
std::string Cut(const std::string& s, size_t bytes) {
    if (s.size() <= bytes) return s;
    while (bytes > 0 && ((unsigned char)s[bytes] & 0xC0) == 0x80) bytes--;
    std::string out = s.substr(0, bytes);
    Trim(out);
    return out;
}

size_t BytesOf(const std::string& s, int characters) {
    size_t at = 0;
    while (at < s.size() && characters > 0) {
        at++;
        while (at < s.size() && ((unsigned char)s[at] & 0xC0) == 0x80) at++;
        characters--;
    }
    return at;
}

// The labels NXDock does not know ({REGION}, {DLC_NAME}), taken out; whether there were.
bool DropUnknown(std::string& s) {
    bool any = false;
    for (size_t at = 0; (at = s.find('{', at)) != std::string::npos;) {
        size_t end = at + 1;
        while (end < s.size() && ((s[end] >= 'A' && s[end] <= 'Z') || s[end] == '_')) end++;
        if (end < s.size() && s[end] == '}' && end > at + 1 && s.compare(at, end + 1 - at, kName) != 0) {
            s.erase(at, end + 1 - at);
            any = true;
        } else {
            at++;
        }
    }
    return any;
}

// What an empty label leaves around it: brackets with nothing in, and a dash before nothing.
void Tidy(std::string& s) {
    for (const char* empty : {"[]", "()", "[v]", "(v)"}) Replace(s, empty, "");
    s = Clean(s);
    for (const char* next : {"[", "(", "- "}) {
        while (Replace(s, std::string(" - ") + next, std::string(" ") + next)) {}
    }
    Trim(s);
    while (s.size() >= 2 && s.compare(s.size() - 2, 2, " -") == 0) {
        s.erase(s.size() - 2);
        Trim(s);
    }
    while (s.compare(0, 2, "- ") == 0) {
        s.erase(0, 2);
        Trim(s);
    }
}

} // namespace

bool DumpNameValid(const std::string& text) { return Has(text, kName) || Has(text, kId); }

bool DumpNameNeedsText(const std::string& text) { return Has(text, kText); }

int DumpNameIndex(const std::string& text) {
    for (int i = 0; i < kDumpNameCount; i++) {
        if (text == kDumpNames[i]) return i;
    }
    return kDumpNameCount;
}

std::string CleanDumpText(std::string text) {
    text = Clean(text);
    Trim(text);
    if (text.size() > 4) {
        std::string end = text.substr(text.size() - 4);
        for (char& c : end) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (end == ".nsp" || end == ".nsz") text.erase(text.size() - 4);
    }
    Trim(text);
    return text;
}

std::string DumpName(const std::string& text, const DumpNameOf& of, int game_max) {
    std::string out = DumpNameValid(text) ? text : kDumpNames[0];
    if (of.type == kDlc && !Has(out, kId)) out += std::string(" [") + kId + "]";
    char id[24];
    std::snprintf(id, sizeof(id), "%016llX", of.id);
    Replace(out, kId, of.id_text.empty() ? id : of.id_text);
    Replace(out, "{VERSION}", std::to_string(of.version));
    Replace(out, "{TYPE}", of.type == kDlc ? "DLC" : of.type == kUpdate ? "UPD" : "BASE");
    std::string shown = Clean(of.version_text);
    Trim(shown);
    const bool empty = Replace(out, kText, shown) && shown.empty();
    if (DropUnknown(out) || empty) Tidy(out);
    // the game last: its name may have brackets and dashes of its own
    std::string game = Clean(of.game);
    Trim(game);
    if (game_max > 0 && BytesOf(game, game_max) < game.size()) game = Cut(game, BytesOf(game, game_max)) + "\xE2\x80\xA6";
    if (Has(out, kName)) {
        const size_t rest = out.size() - std::string(kName).size();
        game = Cut(game, rest < kLongest ? kLongest - rest : 0);
        // no name at all: the title ID, which is always there
        Replace(out, kName, game.empty() ? id : game);
    }
    out = Clean(Cut(out, kLongest + 50));
    Trim(out);
    return out.empty() ? id : out;
}

} // namespace nxdock
