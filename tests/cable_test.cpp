// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The connections to the library over the USB cable, with a pretend port and a computer made up
// here: the bytes of the frames, that are the ones of the tests of SLMW (internal/cable), many
// streams at once, a reader that is slow, bytes lost on the way and what is no frame.
#include "cable.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <random>
#include <thread>

using namespace nxdock::cable;
using namespace std::chrono_literals;
using Bytes = std::vector<unsigned char>;

extern "C" void log_write(const char*, ...) {}

static std::atomic<int> failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static std::string Hex(const Bytes& b) {
    std::string s;
    char two[3];
    for (const auto c : b) std::snprintf(two, 3, "%02x", c), s += two;
    return s;
}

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
        if (reinterpret_cast<uintptr_t>(buf) % 0x1000 || size % 1024) failures++;
        return (*got = to_console.Take(buf, size)) != 0;
    }
    bool Write(const void* buf, size_t size) override {
        if (size % 64 == 0) failures++;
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

static bool Echo(Session& session, unsigned seed, size_t size, int slow_ms = 0) {
    int id = -1;
    for (int i = 0; i < 2000 && (id = session.Open()) < 0; i++) std::this_thread::sleep_for(1ms);
    if (id < 0) return false;
    std::mt19937 random(seed);
    Bytes sent(size), got;
    for (auto& b : sent) b = (unsigned char)random();
    std::thread writer([&] {
        for (size_t at = 0; at < size;) {
            const size_t n = std::min<size_t>(size - at, 1 + random() % 50000);
            if (session.Send(id, sent.data() + at, n, 20000) != long(n)) return;
            at += n;
        }
    });
    Bytes piece(30000);
    long n = 0;
    while (got.size() < size && (n = session.Receive(id, piece.data(), 1 + got.size() % piece.size(), 20000)) > 0) {
        got.insert(got.end(), piece.begin(), piece.begin() + n);
        if (slow_ms) std::this_thread::sleep_for(std::chrono::milliseconds(slow_ms));
    }
    writer.join();
    session.Close(id);
    return got == sent;
}

int main() {
    // the same bytes as in SLMW
    {
        Bytes f;
        Bytes hello(kGreeting);
        for (int i = 0; i < 16; i++) hello[size_t(i)] = (unsigned char)i;
        hello[16] = 1;
        hello[22] = 4;
        hello[26] = 1;
        AppendFrame(f, Kind::Hello, 0, hello.data(), hello.size());
        CHECK(Hex(f) == "4e584342010000001c00000037fe52cf000102030405060708090a0b0c0d0e0f010000000000040000000100");
        f.clear();
        AppendFrame(f, Kind::Data, 7, "abc", 3);
        CHECK(Hex(f) == "4e584342040007000300000048fd2317616263");
        f.clear();
        AppendFrame(f, Kind::Pad, 0, nullptr, 0);
        CHECK(Hex(f) == "4e5843420900000000000000e9125cfa");
        CHECK(Crc(0, "123456789", 9) == 0xCBF43926);
        Bytes whole(128);
        Pad(whole);
        CHECK(whole.size() == 128 + kHeader);
        Pad(whole);
        CHECK(whole.size() == 128 + kHeader);
    }
    // nobody answers yet: nothing can be opened, and what comes first is no frame
    {
        Pair p;
        const Bytes noise = {'N', 'X', 'C', 'B', 2, 0, 0, 0, 28, 0, 0, 0, 1, 2, 3, 4, 'N', 'X', 'N', 'X', 'C'};
        p.cable.to_console.Put(noise.data(), noise.size());
        CHECK(p.session.Open() == -1);
        CHECK(!p.session.WaitReady(20));
        p.Start();
        CHECK(p.session.WaitReady(3000));
        const int sessions = p.computer.sessions; // hello is said again until it is answered
        CHECK(Echo(p.session, 1, 0));
        CHECK(Echo(p.session, 2, 1));
        CHECK(Echo(p.session, 3, 3000000));
        CHECK(p.computer.sessions == sessions);
        // as many streams as the computer takes, one of them slow, and more than there is room for
        std::vector<std::thread> many;
        for (unsigned i = 0; i < 24; i++) many.emplace_back([&, i] { CHECK(Echo(p.session, 10 + i, 200000 + i * 7777, i == 5)); });
        for (auto& t : many) t.join();
        CHECK(p.computer.sessions == sessions);
        // the times and the ends
        const int id = p.session.Open();
        CHECK(id > 0);
        char c[4];
        bool readable = true, writable = false;
        CHECK(p.session.Receive(id, c, 4, 0) == Session::kLater);
        CHECK(p.session.Receive(id, c, 4, 30) == Session::kLater);
        CHECK(p.session.Wait(id, &readable, &writable, 0) && !readable && writable);
        CHECK(!p.session.Wait(id, &readable, nullptr, 20) && !readable);
        CHECK(p.session.Send(id, "hey", 3, 0) == 3);
        CHECK(p.session.Wait(id, &readable, nullptr, 3000) && readable);
        CHECK(p.session.Receive(id, c, 4, 0) == 3 && !std::memcmp(c, "hey", 3));
        p.session.Close(id);
        p.session.Close(id);
        CHECK(p.session.Receive(id, c, 4, 0) == -1);
        CHECK(p.session.Send(id, c, 4, 0) == -1);
        // the cable is pulled: who waits is told
        const int last = p.session.Open();
        std::thread pull([&] { std::this_thread::sleep_for(30ms); p.cable.Stop(); });
        CHECK(p.session.Receive(last, c, 4, -1) == -1);
        pull.join();
        CHECK(p.session.Send(last, c, 4, 0) == -1);
        CHECK(!p.session.Ready());
        p.session.Close(last);
        CHECK(p.session.Open() == -1);
    }
    // the computer closes a stream: what came before is read, then its end
    {
        Pair p;
        p.computer.own = [&](Kind kind, uint16_t id, const Bytes&) {
            if (kind != Kind::Open) return kind != Kind::Hello;
            p.computer.Say(Kind::Data, id, {'b', 'y', 'e'});
            p.computer.Say(Kind::Close, id, {});
            return true;
        };
        p.Start();
        CHECK(p.session.WaitReady(3000));
        const int id = p.session.Open();
        char c[8];
        long n = 0, all = 0;
        while ((n = p.session.Receive(id, c, 2, 3000)) > 0) all += n;
        CHECK(n == 0 && all == 3);
        CHECK(p.session.Send(id, c, 4, 0) == -1);
        p.session.Close(id);
    }
    // a byte lost on its way to the console: the stream fails, and another session begins by itself
    for (const size_t lost : {1u, 5u, 16u, 17u, 5000u, 40016u, 40017u, 123456u}) {
        Pair p;
        p.Start();
        CHECK(p.session.WaitReady(3000));
        {
            std::lock_guard lock(p.cable.to_console.mutex);
            p.cable.to_console.lose = lost;
        }
        CHECK(!Echo(p.session, 5, 400000));
        CHECK(p.session.WaitReady(300)); // at once, without waiting for the next look
        CHECK(Echo(p.session, 6, 400000));
        CHECK(p.computer.sessions == 2);
    }
    // a computer that sends more than it was given, or to a stream that is none
    for (const int wrong : {0, 1, 2, 3}) {
        Pair p;
        p.computer.own = [&](Kind kind, uint16_t id, const Bytes&) {
            if (kind != Kind::Open || p.computer.sessions > 1) return false;
            if (wrong == 0) for (int i = 0; i < 5; i++) p.computer.Say(Kind::Data, id, Bytes(65536));
            if (wrong == 1) p.computer.Say(Kind::Data, uint16_t(id + 1), Bytes(3));
            if (wrong == 2) p.computer.Say(Kind::Credit, id, Le(0xFFFFFFFF));
            if (wrong == 3) p.computer.Say(Kind::Bye, 0, {});
            return true;
        };
        p.Start();
        CHECK(p.session.WaitReady(3000));
        const int id = p.session.Open();
        char c[8];
        for (int i = 0; i < 300 && p.computer.sessions < 2; i++) std::this_thread::sleep_for(10ms);
        CHECK(p.computer.sessions == 2);
        long n;
        while ((n = p.session.Receive(id, c, 8, 100)) > 0) {}
        CHECK(n == -1);
        p.session.Close(id);
        CHECK(p.session.WaitReady(3000));
        CHECK(Echo(p.session, 7, 100000));
    }
    // bytes with no sense, and frames that are right with data that is not
    {
        std::mt19937 random(77);
        Pair p;
        p.computer.own = [&](Kind kind, uint16_t id, const Bytes&) {
            if (kind != Kind::Open || p.computer.sessions > 40) return kind != Kind::Hello && p.computer.sessions <= 40;
            Bytes noise(16 + random() % 3000);
            for (auto& b : noise) b = (unsigned char)random();
            if (p.computer.sessions % 2) {
                if (noise.size() > 256) noise.resize(random() % 256);
                p.computer.Say(Kind(random() % 12), random() % 2 ? id : 0, noise);
                p.computer.Say(Kind::Bye, 0, {});
            } else {
                p.cable.to_console.Put(noise.data(), noise.size());
            }
            return true;
        };
        p.Start();
        const auto until = std::chrono::steady_clock::now() + 20s;
        while (p.computer.sessions <= 40 && std::chrono::steady_clock::now() < until) {
            if (!p.session.WaitReady(100)) continue;
            const int id = p.session.Open();
            char c[64];
            if (id > 0) p.session.Send(id, c, 1, 0), p.session.Receive(id, c, sizeof(c), 5), p.session.Close(id);
        }
        CHECK(p.computer.sessions > 40);
        CHECK(p.session.WaitReady(3000));
        CHECK(Echo(p.session, 8, 1000000));
    }
    if (!failures) std::printf("cable: ok\n");
    return failures ? 1 : 0;
}
