// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// A pretend USB port, and a computer made up here at the other end of it.
#pragma once

#include "cable.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>

using namespace nxdock::cable;
using Bytes = std::vector<unsigned char>;

static std::atomic<int> failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

// one way of the cable
struct Way {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<unsigned char> bytes;
    bool over = false;
    size_t lose = 0; // the byte that is dropped, counted from here on; 0: none

    bool Put(const unsigned char* p, size_t n) {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return over || bytes.size() < 512 * 1024; });
        if (over) return false;
        for (size_t i = 0; i < n; i++) {
            if (lose && --lose == 0) continue;
            bytes.push_back(p[i]);
        }
        changed.notify_all();
        return true;
    }
    size_t Take(void* to, size_t size) {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return over || !bytes.empty(); });
        if (over) return 0;
        const size_t n = std::min(size, bytes.size());
        std::copy_n(bytes.begin(), n, static_cast<unsigned char*>(to));
        bytes.erase(bytes.begin(), bytes.begin() + long(n));
        changed.notify_all();
        return n;
    }
    void End() {
        std::lock_guard lock(mutex);
        over = true;
        changed.notify_all();
    }
};

struct Cable final : Port {
    Way to_console, to_computer;
    bool Read(void* buf, size_t size, size_t* got) override {
        CHECK(reinterpret_cast<uintptr_t>(buf) % 0x1000 == 0 && size % 1024 == 0);
        return (*got = to_console.Take(buf, size)) != 0;
    }
    bool Write(const void* buf, size_t size) override {
        CHECK(size % 64 != 0);
        return to_computer.Put(static_cast<const unsigned char*>(buf), size);
    }
    void Stop() override {
        to_console.End();
        to_computer.End();
    }
};

static uint32_t U32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
static Bytes Le(uint32_t v) { return {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24)}; }

// The computer: it answers each stream with the bytes that came, and ends it when it is ended.
struct Computer {
    static constexpr uint32_t kTheirs = 32 * 1024;
    Cable& cable;
    std::function<bool(Kind, uint16_t, const Bytes&)> own; // true: it was answered there
    std::map<uint16_t, Bytes> waiting; // for credit
    std::map<uint16_t, uint32_t> credit;
    std::map<uint16_t, bool> ending;
    std::atomic<int> sessions = 0;
    bool greeted = false;
    std::thread thread;

    explicit Computer(Cable& c) : cable(c) {}
    ~Computer() { if (thread.joinable()) thread.join(); }
    void Start() { thread = std::thread([this] { Run(); }); }

    void Say(Kind kind, uint16_t id, const Bytes& data) {
        Bytes out;
        AppendFrame(out, kind, id, data.data(), data.size());
        cable.to_console.Put(out.data(), out.size());
    }
    void Give(uint16_t id) {
        auto& w = waiting[id];
        while (!w.empty() && credit[id]) {
            const size_t n = std::min<size_t>({w.size(), credit[id], 40000});
            Say(Kind::Data, id, Bytes(w.begin(), w.begin() + long(n)));
            w.erase(w.begin(), w.begin() + long(n));
            credit[id] -= uint32_t(n);
        }
        if (w.empty() && ending[id]) {
            Say(Kind::Close, id, {});
            waiting.erase(id);
            credit.erase(id);
            ending.erase(id);
        }
    }
    void Welcome(const Bytes& hello) {
        Bytes w(hello.begin(), hello.begin() + 16);
        for (const auto& part : {Bytes{1, 0, 12, 0}, Le(kTheirs), Le(65536)}) w.insert(w.end(), part.begin(), part.end());
        waiting.clear(), credit.clear(), ending.clear();
        greeted = true;
        sessions++;
        Say(Kind::Welcome, 0, w);
    }
    void Run() {
        Bytes in, piece(100000);
        for (size_t n; (n = cable.to_computer.Take(piece.data(), piece.size()));) {
            in.insert(in.end(), piece.begin(), piece.begin() + long(n));
            size_t at = 0;
            while (in.size() - at >= kHeader) {
                const auto p = in.data() + at;
                const uint32_t size = U32(p + 8);
                if (std::memcmp(p, "NXCB", 4) != 0) {
                    at++;
                    continue;
                }
                if (in.size() - at < kHeader + size) break;
                const Bytes data(p + kHeader, p + kHeader + size);
                CHECK(Crc(Crc(0, p, 12), data.data(), size) == U32(p + 12));
                Take(Kind(p[4]), uint16_t(p[6] | p[7] << 8), data);
                at += kHeader + size;
            }
            in.erase(in.begin(), in.begin() + long(at));
        }
    }
    void Take(Kind kind, uint16_t id, const Bytes& data) {
        if (own && own(kind, id, data)) return;
        if (kind == Kind::Hello) return Welcome(data);
        if (!greeted) return;
        switch (kind) {
        case Kind::Open:
            credit[id] = 256 * 1024;
            break;
        case Kind::Data:
            CHECK(credit.count(id));
            waiting[id].insert(waiting[id].end(), data.begin(), data.end());
            Say(Kind::Credit, id, Le(uint32_t(data.size())));
            Give(id);
            break;
        case Kind::Credit:
            if (credit.count(id)) credit[id] += U32(data.data()), Give(id);
            break;
        case Kind::Close:
            ending[id] = true;
            Give(id);
            break;
        case Kind::Ping:
            Say(Kind::Pong, 0, data);
            break;
        default:
            break;
        }
    }
};

// A web server on the computer: it answers a request once it is whole, with the bytes `answer` gives
// for it; none: it never does.
struct Web {
    Computer& computer;
    std::function<std::string(const std::string& head, const std::string& body)> answer;
    std::map<uint16_t, std::string> asked;
    std::map<uint16_t, bool> answered;
    std::mutex mutex;
    std::vector<std::string> heads; // of the requests, as they came
    std::string last_body;

    Web(Computer& c, std::function<std::string(const std::string&, const std::string&)> a) : computer(c), answer(std::move(a)) {
        computer.own = [this](Kind kind, uint16_t id, const Bytes& data) { return Take(kind, id, data); };
    }
    std::string Head() {
        std::lock_guard lock(mutex);
        return heads.empty() ? "" : heads.back();
    }
    bool Take(Kind kind, uint16_t id, const Bytes& data) {
        if (kind == Kind::Open) {
            asked[id].clear();
            answered[id] = false;
            return false;
        }
        if (kind == Kind::Close) {
            // the console goes: what was left to give it is not
            computer.waiting.erase(id);
            computer.credit.erase(id);
            computer.ending.erase(id);
            if (!std::exchange(answered[id], true)) computer.Say(Kind::Close, id, {});
            return true;
        }
        if (kind != Kind::Data) return false;
        if (answered[id]) return true; // on its way when it was closed here
        computer.Say(Kind::Credit, id, Le(uint32_t(data.size())));
        auto& request = asked[id];
        request.append(data.begin(), data.end());
        const size_t end = request.find("\r\n\r\n");
        if (end == std::string::npos) return true;
        const std::string head = request.substr(0, end + 2);
        const size_t at = head.find("Content-Length: ");
        const size_t size = at == std::string::npos ? 0 : std::stoul(head.substr(at + 16));
        const bool refused = head.find(" /refused ") != std::string::npos; // before all of it came
        if (!refused && request.size() < end + 4 + size) return true;
        {
            std::lock_guard lock(mutex);
            heads.push_back(head);
            last_body = request.substr(end + 4);
        }
        const std::string out = answer(head, request.substr(end + 4));
        if (out.empty()) return true;
        computer.waiting[id].assign(out.begin(), out.end());
        computer.ending[id] = answered[id] = true;
        computer.Give(id);
        return true;
    }
};

struct Pair {
    Cable cable;
    Computer computer{cable};
    Session session;
    std::thread thread;
    Pair() = default;
    void Start() {
        computer.Start();
        thread = std::thread([this] { session.Run(cable, {1, 2, 3}); });
    }
    ~Pair() {
        cable.Stop();
        thread.join();
    }
};
