// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// A computer at the other end of a fake cable, for the tests of MTP: it sends commands to the
// responder, one by one, and reads what it answers.
#pragma once

#include "mtp_proto.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

using namespace nxdock::mtp;

inline int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

struct FakeCable : Transport {
    std::deque<std::vector<uint8_t>> in;   // transfers from the computer
    std::vector<std::vector<uint8_t>> out; // transfers to it
    int ends = 0;
    size_t packet = 512;
    // reads made while the next command was waited for, and inside a command (a data phase)
    bool waiting = false;
    int reads_waiting = 0, reads_in_command = 0;
    void Waiting(bool for_command) override { waiting = for_command; }
    std::vector<size_t> sizes; // of every read
    bool Read(void* buf, size_t size, size_t* got) override {
        (waiting ? reads_waiting : reads_in_command)++;
        sizes.push_back(size);
        if (in.empty()) return false;
        auto& t = in.front();
        // as the hardware: a read that is not whole packets fails when a full packet comes
        if (size % packet && t.size() > size) return false;
        const size_t n = std::min(size, t.size());
        if (n) std::memcpy(buf, t.data(), n); // a transfer of no bytes has no data to copy
        *got = n;
        if (n == t.size()) in.pop_front();
        else t.erase(t.begin(), t.begin() + long(n));
        return true;
    }
    int answers_before_zlp = 0; // answers written while a transfer of no bytes waited to be read
    bool Write(const void* buf, size_t size) override {
        const auto* p = static_cast<const uint8_t*>(buf);
        if (size >= 12 && p[4] == 3 && !in.empty() && in.front().empty()) answers_before_zlp++;
        out.emplace_back(p, p + size);
        return true;
    }
    bool WriteEnd() override {
        ends++;
        return true;
    }
    size_t PacketSize() const override { return packet; }
};

inline uint32_t tid = 1;

// The handles of every responder here, as mtp.cpp has one for all its connections.
inline Handles given(0x9A3C51F0);

inline std::vector<uint8_t> Container(uint16_t type, uint16_t code, std::vector<uint32_t> params, const std::vector<uint8_t>& data = {},
                                      uint32_t length = 0) {
    Writer w;
    w.U32(length ? length : uint32_t(12 + 4 * params.size() + data.size()));
    w.U16(type);
    w.U16(code);
    w.U32(tid);
    for (auto p : params) w.U32(p);
    w.Bytes().insert(w.Bytes().end(), data.begin(), data.end());
    return w.Bytes();
}

// Sends a command (and a data phase), serves it, and gives the data phase and the response back.
struct Answer {
    std::vector<uint8_t> data;
    uint16_t code = 0;
    std::vector<uint32_t> params;
};

inline Answer Ask(Responder& r, FakeCable& c, uint16_t op, std::vector<uint32_t> params, const std::vector<std::vector<uint8_t>>& data = {}) {
    // a data phase is made before its command takes the next transaction: it is given it here,
    // as a computer does (one made with another on purpose keeps it)
    const uint32_t made = tid++;
    c.out.clear();
    c.in.push_back(Container(1, op, params));
    for (auto d : data) {
        if (d.size() >= 12 && d[4] == 2 && d[5] == 0 && uint32_t(d[8] | d[9] << 8 | d[10] << 16 | d[11] << 24) == made) {
            for (int i = 0; i < 4; i++) d[8 + i] = uint8_t(tid >> (8 * i));
        }
        c.in.push_back(d);
    }
    Answer a;
    if (!r.Serve()) return a;
    // join the transfers: a data phase (type 2), then the response (type 3)
    std::vector<uint8_t> all;
    for (auto& t : c.out) all.insert(all.end(), t.begin(), t.end());
    size_t at = 0;
    while (at + 12 <= all.size()) {
        uint32_t len = uint32_t(all[at] | all[at + 1] << 8 | all[at + 2] << 16 | all[at + 3] << 24);
        const uint16_t type = uint16_t(all[at + 4] | all[at + 5] << 8);
        const uint16_t code = uint16_t(all[at + 6] | all[at + 7] << 8);
        if (type == 2) {
            if (len == 0xFFFFFFFF) len = uint32_t(all.size() - at); // not in these tests
            a.data.assign(all.begin() + long(at) + 12, all.begin() + long(at) + len);
        } else if (type == 3) {
            a.code = code;
            for (size_t p = at + 12; p + 4 <= at + len; p += 4) a.params.push_back(uint32_t(all[p] | all[p + 1] << 8 | all[p + 2] << 16 | all[p + 3] << 24));
        }
        at += len;
    }
    return a;
}

inline std::string ReadName(const std::vector<uint8_t>& info) {
    // the file name of an ObjectInfo dataset, after its fixed part
    Reader r(info.data(), info.size());
    std::string name;
    r.Skip(52);
    r.Str(name);
    return name;
}

inline void Write(const std::string& path, const std::string& data) {
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
}

inline std::string ReadFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "<none>";
    std::string s;
    char b[4096];
    size_t n;
    while ((n = std::fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    std::fclose(f);
    return s;
}

// The ObjectInfo dataset of SendObjectInfo: a folder or a file of `size` bytes named `name`.
inline std::vector<uint8_t> InfoOf(const std::string& name, uint16_t format, uint32_t size) {
    Writer w;
    w.U32(0);
    w.U16(format);
    w.U16(0);
    w.U32(size);
    for (int i = 0; i < 40; i++) w.U8(0);
    w.Str(name);
    w.Str("");
    w.Str("");
    w.Str("");
    return w.Bytes();
}

// The names in a folder of the computer's view, in order.
inline std::vector<std::string> Names(Responder& r, FakeCable& c, uint32_t storage, uint32_t parent) {
    std::vector<std::string> names;
    const auto list = Ask(r, c, OpGetObjectHandles, {storage, 0, parent});
    Reader rd(list.data.data(), list.data.size());
    uint32_t n = 0;
    rd.U32(n);
    std::vector<uint32_t> handles(n);
    for (auto& h : handles) rd.U32(h);
    for (auto h : handles) names.push_back(ReadName(Ask(r, c, OpGetObjectInfo, {h}).data));
    std::sort(names.begin(), names.end());
    return names;
}

inline Writer NameProps(const std::string& name) {
    Writer props;
    props.U32(1);
    props.U32(0);
    props.U16(PropObjectFileName);
    props.U16(0xFFFF);
    props.Str(name);
    return props;
}

// The handles of a folder of the computer's view, by name.
inline std::map<std::string, uint32_t> HandlesOf(Responder& r, FakeCable& c, uint32_t storage, uint32_t parent) {
    std::map<std::string, uint32_t> out;
    const auto list = Ask(r, c, OpGetObjectHandles, {storage, 0, parent});
    Reader rd(list.data.data(), list.data.size());
    uint32_t n = 0;
    rd.U32(n);
    std::vector<uint32_t> handles(n);
    for (auto& h : handles) rd.U32(h);
    for (auto h : handles) out[ReadName(Ask(r, c, OpGetObjectInfo, {h}).data)] = h;
    return out;
}

inline Answer RenameTo(Responder& r, FakeCable& c, uint32_t handle, const std::string& name) {
    Writer w;
    w.Str(name);
    return Ask(r, c, OpSetObjectPropValue, {handle, PropObjectFileName}, {Container(2, OpSetObjectPropValue, {}, w.Bytes())});
}
