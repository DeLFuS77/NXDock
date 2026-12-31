// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The connections to the library over the USB cable, with a pretend port and a computer made up
// here: the bytes of the frames, that are the ones of the tests of SLMW (internal/cable), many
// streams at once, a reader that is slow, bytes lost on the way and what is no frame.
#include "cable_pretend.hpp"

#include <random>

using namespace std::chrono_literals;

extern "C" void log_write(const char*, ...) {}

static std::string Hex(const Bytes& b) {
    std::string s;
    char two[3];
    for (const auto c : b) std::snprintf(two, 3, "%02x", c), s += two;
    return s;
}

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
