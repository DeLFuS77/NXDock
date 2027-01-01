// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "vault.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cstdio>

namespace nxdock {
namespace {

std::string Str(yyjson_val* obj, const char* key) {
    const char* s = yyjson_get_str(yyjson_obj_get(obj, key));
    return s ? s : "";
}

unsigned long long Num(yyjson_val* obj, const char* key) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (yyjson_is_uint(v)) return yyjson_get_uint(v);
    if (yyjson_is_sint(v)) return (unsigned long long)std::max<long long>(0, yyjson_get_sint(v));
    if (yyjson_is_real(v)) return (unsigned long long)std::max(0.0, yyjson_get_real(v));
    return 0;
}

} // namespace

std::string RestoreMarkPath() {
    return "sdmc:/switch/NXDock/restore-pending.txt";
}

std::string SaveKey(const unsigned char uid[16], unsigned long long app_id) {
    std::string out;
    char t[24];
    for (int i = 0; i < 16; i++) {
        std::snprintf(t, sizeof(t), "%02X", uid[i]);
        out += t;
    }
    std::snprintf(t, sizeof(t), ":%016llX", app_id);
    return out + t;
}

size_t SavesFrom(const std::vector<std::string>& keys, const std::string& from) {
    const auto it = from.empty() ? keys.end() : std::find(keys.begin(), keys.end(), from);
    return it == keys.end() ? 0 : size_t(it - keys.begin());
}

std::string FormatRestoreMark(const RestoreMark& m) {
    std::string out;
    char t[40];
    for (unsigned char b : m.uid) {
        std::snprintf(t, sizeof(t), "%02X", b);
        out += t;
    }
    std::snprintf(t, sizeof(t), " %016llX %d ", m.app_id, m.kind);
    return out + t + m.before;
}

bool ParseRestoreMark(const std::string& line, RestoreMark& out) {
    // <uid, 32 hex> <title ID, 16 hex> <kind> <path of the zip>
    std::string s = line;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    if (s.size() < 32 + 1 + 16 + 3 + 1 || s[32] != ' ' || s[49] != ' ' || s[51] != ' ') return false;
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    RestoreMark m;
    for (int i = 0; i < 16; i++) {
        const int hi = hex(s[size_t(i * 2)]), lo = hex(s[size_t(i * 2 + 1)]);
        if (hi < 0 || lo < 0) return false;
        m.uid[i] = (unsigned char)(hi * 16 + lo);
    }
    for (int i = 33; i < 49; i++) {
        const int v = hex(s[size_t(i)]);
        if (v < 0) return false;
        m.app_id = m.app_id * 16 + unsigned(v);
    }
    if (s[50] < '0' || s[50] > '2') return false;
    m.kind = s[50] - '0';
    m.before = s.substr(52);
    // only a zip NXDock writes: on the SD card, in its own folder
    if (m.before.rfind("sdmc:/switch/NXDock/", 0) != 0 || m.before.find("..") != std::string::npos) return false;
    out = m;
    return true;
}

std::string TitleHex(unsigned long long id) {
    char t[20];
    std::snprintf(t, sizeof(t), "%016llX", id);
    return t;
}

std::vector<LibrarySave> ParseSaves(const std::string& json) {
    std::vector<LibrarySave> out;
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return out;
    yyjson_val* list = yyjson_obj_get(yyjson_doc_get_root(doc), "saves");
    size_t i, n;
    yyjson_val* item;
    yyjson_arr_foreach(list, i, n, item) {
        LibrarySave s;
        s.title_id = Str(item, "title_id");
        for (auto& c : s.title_id) c = char(c >= 'a' && c <= 'f' ? c - 32 : c);
        s.game = Str(item, "game");
        s.id = Str(item, "id");
        s.note = Str(item, "note");
        s.account = Str(item, "account");
        s.console = Str(item, "console");
        s.when = (long long)Num(item, "when");
        s.version = unsigned(Num(item, "version"));
        s.size = Num(item, "size");
        s.pinned = yyjson_get_bool(yyjson_obj_get(item, "pinned"));
        if (!s.title_id.empty() && !s.id.empty()) out.push_back(std::move(s));
    }
    yyjson_doc_free(doc);
    std::stable_sort(out.begin(), out.end(), [](const LibrarySave& a, const LibrarySave& b) { return a.when > b.when; });
    return out;
}

} // namespace nxdock
