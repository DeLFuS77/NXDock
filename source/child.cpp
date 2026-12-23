// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "child.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "yyjson.h"

namespace nxdock {

namespace {

bool Hex(const std::string& s, size_t size) {
    return s.size() == size && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c) && !std::isupper(c); });
}

std::string ToHex(const std::uint8_t* data, size_t size) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; i++) {
        out += kDigits[data[i] >> 4];
        out += kDigits[data[i] & 15];
    }
    return out;
}

std::string PinHash(const std::string& salt, const std::string& pin, Sha256Fn sha) {
    std::uint8_t digest[32];
    std::string text = salt + ":" + pin;
    sha(reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), digest);
    for (int i = 0; i < 2000; i++) sha(digest, sizeof(digest), digest);
    return ToHex(digest, sizeof(digest));
}

} // namespace

ChildPrefs ParseChild(const std::string& text) {
    ChildPrefs p;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "on") p.on = value == "1";
        else if (key == "salt" && Hex(value, 32)) p.salt = value;
        else if (key == "pin" && Hex(value, 64)) p.hash = value;
        else if (key == "ask") p.ask = value != "0";
        else if (key == "chosen") p.chosen = value == "1";
        else if (key == "fails") p.fails = std::clamp(std::atoi(value.c_str()), 0, 999);
        else if (key == "game" && value.size() == 16) {
            char* stop = nullptr;
            const unsigned long long id = std::strtoull(value.c_str(), &stop, 16);
            if (id && stop && !*stop) p.games.insert(id);
        }
    }
    if (!p.HasPin()) p.on = false;
    return p;
}

std::string ChildText(const ChildPrefs& p) {
    std::string out = std::string("on=") + (p.on && p.HasPin() ? "1" : "0") + "\n";
    if (p.HasPin()) out += "salt=" + p.salt + "\npin=" + p.hash + "\n";
    out += std::string("ask=") + (p.ask ? "1" : "0") + "\nchosen=" + (p.chosen ? "1" : "0") + "\nfails=" + std::to_string(p.fails) + "\n";
    char line[32];
    for (const auto id : p.games) {
        std::snprintf(line, sizeof(line), "game=%016llX\n", id);
        out += line;
    }
    return out;
}

bool PinGood(const std::string& pin) {
    return pin.size() == 4 && std::all_of(pin.begin(), pin.end(), [](char c) { return c >= '0' && c <= '9'; });
}

void SetPin(ChildPrefs& p, const std::string& pin, const std::uint8_t random[16], Sha256Fn sha) {
    if (!PinGood(pin)) return;
    p.salt = ToHex(random, 16);
    p.hash = PinHash(p.salt, pin, sha);
    p.fails = 0;
}

bool PinMatches(const ChildPrefs& p, const std::string& pin, Sha256Fn sha) {
    return p.HasPin() && PinGood(pin) && PinHash(p.salt, pin, sha) == p.hash;
}

bool ParseAsks(const std::string& json, std::map<unsigned long long, AskState>& out) {
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* asks = yyjson_obj_get(yyjson_doc_get_root(doc), "asks");
    const bool good = yyjson_is_arr(asks);
    if (good) {
        out.clear();
        size_t i, max;
        yyjson_val* v;
        yyjson_arr_foreach(asks, i, max, v) {
            const char* id = yyjson_get_str(yyjson_obj_get(v, "titleId"));
            const char* state = yyjson_get_str(yyjson_obj_get(v, "state"));
            if (!id || std::strlen(id) != 16 || !state) continue;
            char* stop = nullptr;
            const unsigned long long app = std::strtoull(id, &stop, 16);
            if (!app || *stop) continue;
            const std::string s = state;
            if (s == "waiting") out[app] = AskState::Waiting;
            else if (s == "accepted") out[app] = AskState::Accepted;
            else if (s == "declined") out[app] = AskState::Declined;
        }
    }
    yyjson_doc_free(doc);
    return good;
}

} // namespace nxdock
