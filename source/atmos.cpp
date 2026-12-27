// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "atmos.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace nxdock::atmos {
namespace {

std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) a++;
    while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

// The lines of a text, each with its own end ("\n", "\r\n" or none for the last).
struct Line {
    std::string body, end;
};
std::vector<Line> Lines(const std::string& text) {
    std::vector<Line> out;
    size_t i = 0;
    while (i < text.size()) {
        const size_t nl = text.find('\n', i);
        if (nl == std::string::npos) {
            out.push_back({text.substr(i), ""});
            break;
        }
        size_t body_end = nl;
        std::string end = "\n";
        if (body_end > i && text[body_end - 1] == '\r') {
            body_end--;
            end = "\r\n";
        }
        out.push_back({text.substr(i, body_end - i), end});
        i = nl + 1;
    }
    return out;
}

std::string Join(const std::vector<Line>& lines) {
    std::string out;
    for (const auto& l : lines) out += l.body + l.end;
    return out;
}

// The line end the file uses (CRLF if its first line has one).
std::string EndOf(const std::vector<Line>& lines) {
    for (const auto& l : lines) {
        if (!l.end.empty()) return l.end;
    }
    return "\n";
}

// "[name]" → "name"; anything else → empty
std::string SectionOf(const std::string& body) {
    const std::string t = Trim(body);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']') return {};
    return Lower(Trim(t.substr(1, t.size() - 2)));
}

// "key = value" → key (in small letters); anything else → empty
std::string KeyOf(const std::string& body, std::string* value = nullptr) {
    const std::string t = Trim(body);
    if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') return {};
    const size_t eq = t.find('=');
    if (eq == std::string::npos) return {};
    if (value) *value = Trim(t.substr(eq + 1));
    return Lower(Trim(t.substr(0, eq)));
}

constexpr const char* kBlockBegin = "# NXDock: the servers of Nintendo blocked (taken away by NXDock in Settings)";
constexpr const char* kBlockEnd = "# NXDock: end";

} // namespace

const std::vector<Language>& Languages() {
    static const std::vector<Language> all = {
        {0, "en-US", "English (US)"},          {1, "en-GB", "English (UK)"},     {2, "ja", "日本語"},
        {3, "fr", "Français"},                 {4, "de", "Deutsch"},             {5, "es-419", "Español (Latinoamérica)"},
        {6, "es", "Español"},                  {7, "it", "Italiano"},            {8, "nl", "Nederlands"},
        {9, "fr-CA", "Français (Canada)"},     {10, "pt", "Português"},          {11, "ru", "Русский"},
        {12, "ko", "한국어"},                  {13, "zh-Hant", "繁體中文"},      {14, "zh-Hans", "简体中文"},
        {15, "pt-BR", "Português (Brasil)"},
    };
    return all;
}

const Language* LanguageByCode(const std::string& code) {
    for (const auto& l : Languages()) {
        if (Lower(code) == Lower(l.code)) return &l;
    }
    return nullptr;
}

std::vector<int> GameLanguages(unsigned supported) {
    std::vector<int> out;
    for (const auto& l : Languages()) {
        if (!supported || (supported >> l.index) & 1) out.push_back(l.index);
    }
    return out;
}

std::string IniGet(const std::string& text, const std::string& section, const std::string& key) {
    std::string in;
    for (const auto& l : Lines(text)) {
        const std::string sec = SectionOf(l.body);
        if (!sec.empty()) {
            in = sec;
            continue;
        }
        std::string value;
        if (in == Lower(section) && KeyOf(l.body, &value) == Lower(key)) return value;
    }
    return {};
}

std::string IniSet(const std::string& text, const std::string& section, const std::string& key, const std::string& value) {
    auto lines = Lines(text);
    const std::string end = EndOf(lines);
    const std::string want = Lower(section), k = Lower(key);
    std::string in;
    int section_at = -1, last_of_section = -1;
    for (size_t i = 0; i < lines.size(); i++) {
        const std::string sec = SectionOf(lines[i].body);
        if (!sec.empty()) {
            in = sec;
            if (sec == want && section_at < 0) {
                section_at = int(i);
                last_of_section = int(i);
            }
            continue;
        }
        if (in != want) continue;
        if (!Trim(lines[i].body).empty()) last_of_section = int(i);
        if (KeyOf(lines[i].body) == k) {
            lines[i].body = key + "=" + value;
            return Join(lines);
        }
    }
    if (section_at < 0) {
        // a new section at the end, after an empty line when the file has something
        if (!lines.empty() && lines.back().end.empty()) lines.back().end = end;
        if (!lines.empty() && !Trim(lines.back().body).empty()) lines.push_back({"", end});
        lines.push_back({"[" + section + "]", end});
        lines.push_back({key + "=" + value, end});
        return Join(lines);
    }
    // after the last line of the section
    if (lines[size_t(last_of_section)].end.empty()) lines[size_t(last_of_section)].end = end;
    lines.insert(lines.begin() + last_of_section + 1, Line{key + "=" + value, end});
    return Join(lines);
}

std::string IniRemove(const std::string& text, const std::string& section, const std::string& key) {
    auto lines = Lines(text);
    const std::string want = Lower(section), k = Lower(key);
    std::string in;
    std::vector<Line> out;
    for (const auto& l : lines) {
        const std::string sec = SectionOf(l.body);
        if (!sec.empty()) in = sec;
        else if (in == want && KeyOf(l.body) == k) continue;
        out.push_back(l);
    }
    return Join(out);
}

bool IniEmpty(const std::string& text) {
    for (const auto& l : Lines(text)) {
        const std::string t = Trim(l.body);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (!SectionOf(l.body).empty()) continue;
        return false;
    }
    return true;
}

// "[Game 1.0.2 TID: 0100… BID: 1234…]"
static bool HeaderOfCheats(const std::string& line) {
    std::string up = line;
    for (char& c : up) c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
    const size_t close = up.find(']');
    return std::min(up.find("BID:"), up.find("TID:")) < close;
}

std::vector<std::string> CheatNames(const std::string& text) {
    std::vector<std::string> out;
    for (const auto& l : Lines(text)) {
        const std::string t = Trim(l.body);
        if (t.size() < 2 || t.front() != '[') continue;
        const size_t close = t.find(']');
        if (close == std::string::npos) continue;
        std::string name = t.substr(1, close - 1);
        // Atmosphère keeps 63 bytes of a name
        if (name.size() > 63) name.resize(63);
        // nor is the line that names the game, its version and its build, first in many files
        if (HeaderOfCheats(t)) continue;
        if (!name.empty()) out.push_back(name);
    }
    return out;
}

std::string TogglesText(const std::vector<std::pair<std::string, bool>>& cheats) {
    std::string out;
    for (const auto& [name, on] : cheats) out += "[" + name + "]\n" + (on ? "true\n" : "false\n");
    return out;
}

std::string MergeToggles(const std::string& old, const std::vector<std::pair<std::string, bool>>& cheats) {
    std::vector<std::pair<std::string, std::string>> entries; // a name and its value as written
    std::string name;
    for (const auto& l : Lines(old)) {
        const std::string t = Trim(l.body);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']') {
            name = t.substr(1, t.size() - 2);
            continue;
        }
        if (name.empty()) continue;
        entries.push_back({name, t});
        name.clear();
    }
    for (const auto& [n, on] : cheats) {
        bool found = false;
        for (auto& e : entries) {
            if (e.first == n) {
                e.second = on ? "true" : "false";
                found = true;
            }
        }
        if (!found) entries.push_back({n, on ? "true" : "false"});
    }
    std::string out;
    for (const auto& [n, v] : entries) out += "[" + n + "]\n" + v + "\n";
    return out;
}

std::vector<bool> ReadToggles(const std::string& toggles, const std::vector<std::string>& names, bool fallback) {
    std::vector<bool> out(names.size(), fallback);
    const auto lines = Lines(toggles);
    std::string name;
    for (const auto& l : lines) {
        const std::string t = Trim(l.body);
        if (t.empty()) continue;
        if (t.front() == '[' && t.back() == ']') {
            name = t.substr(1, t.size() - 2);
            continue;
        }
        if (name.empty()) continue;
        const std::string v = Lower(t);
        const int on = v == "1" || v == "true" || v == "on" ? 1 : v == "0" || v == "false" || v == "off" ? 0 : -1;
        if (on >= 0) {
            for (size_t i = 0; i < names.size(); i++) {
                if (names[i] == name) out[i] = on == 1;
            }
        }
        name.clear();
    }
    return out;
}

const char* HostsBlockLines() {
    // as the guides of emuMMC give them: the console thinks it is online (its connection test goes
    // to 90DNS), and nothing else of Nintendo is reached
    return "127.0.0.1 *nintendo.*\n"
           "127.0.0.1 *nintendo-europe.com\n"
           "127.0.0.1 *nintendoswitch.*\n"
           "95.216.149.205 *conntest.nintendowifi.net\n"
           "95.216.149.205 *ctest.cdn.nintendo.net\n";
}

bool HostsHasBlock(const std::string& text) {
    return text.find(kBlockBegin) != std::string::npos;
}

std::string HostsWithBlock(const std::string& text) {
    if (HostsHasBlock(text)) return text;
    auto lines = Lines(text);
    const std::string end = EndOf(lines);
    if (!lines.empty() && lines.back().end.empty()) lines.back().end = end;
    std::string out = Join(lines);
    if (!out.empty() && !Trim(lines.back().body).empty()) out += end;
    out += std::string(kBlockBegin) + end;
    for (const auto& l : Lines(HostsBlockLines())) out += l.body + end;
    out += std::string(kBlockEnd) + end;
    return out;
}

std::string HostsWithoutBlock(const std::string& text) {
    auto lines = Lines(text);
    std::vector<Line> out;
    bool in = false;
    for (const auto& l : lines) {
        if (Trim(l.body) == kBlockBegin) {
            in = true;
            // the empty line put before it goes too
            if (!out.empty() && Trim(out.back().body).empty()) out.pop_back();
            continue;
        }
        if (in) {
            if (Trim(l.body) == kBlockEnd) in = false;
            continue;
        }
        out.push_back(l);
    }
    return Join(out);
}

HostsFiles PickHosts(const std::string& dir, bool emummc, int emummc_id, const std::function<bool(const std::string&)>& exists) {
    HostsFiles f;
    std::vector<std::string> own;
    if (emummc) {
        if (emummc_id >= 0) {
            char name[40];
            std::snprintf(name, sizeof(name), "emummc_%04x.txt", unsigned(emummc_id) & 0xFFFF);
            own.push_back(dir + "/" + name);
        }
        own.push_back(dir + "/emummc.txt");
    } else {
        own.push_back(dir + "/sysmmc.txt");
    }
    for (const auto& p : own) {
        if (exists(p)) {
            f.read = f.write = p;
            return f;
        }
    }
    const std::string def = dir + "/default.txt";
    f.read = exists(def) ? def : std::string{};
    f.write = own.back(); // emummc.txt, or sysmmc.txt
    f.seed = !f.read.empty();
    return f;
}

int EmummcId(const std::string& ini) {
    const std::string v = IniGet(ini, "emummc", "id");
    if (v.empty()) return -1;
    char* end = nullptr;
    const long id = std::strtol(v.c_str(), &end, 0);
    if (end == v.c_str() || id < 0) return -1;
    return int(id);
}

bool MissesFirmware23Fixes(unsigned firmware, unsigned ams_major, unsigned ams_minor, unsigned ams_micro) {
    const unsigned major = firmware >> 26;
    if (major < 23) return false;
    const unsigned ams = ams_major << 16 | ams_minor << 8 | ams_micro;
    return ams < (1u << 16 | 12u << 8 | 1u);
}

} // namespace nxdock::atmos
