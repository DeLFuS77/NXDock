// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The pipe of a file arriving over MTP: while the install is behind, Room says so and small
// pieces are still taken, up to a limit; past it a write waits. How long it was behind and how
// long a write waited is kept for the log.
#include "mtp_pipe.hpp"

#include <cstdio>
#include <thread>
#include <vector>

using nxdock::Pipe;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main() {
    const size_t mb = 1024 * 1024;
    std::vector<unsigned char> block(mb);
    for (size_t i = 0; i < block.size(); i++) block[i] = (unsigned char)(i * 7);

    {
        Pipe p;
        CHECK(p.Room(0) == Pipe::kMax);
        for (int i = 0; i < 16; i++) CHECK(p.Push(block.data(), block.size()));
        // full: the install is behind, after waiting a little for it
        CHECK(p.Room(0) == 0);
        CHECK(p.Room(30) == 0);
        // small pieces are still taken, and come out in order
        std::vector<unsigned char> small(2048);
        for (int i = 0; i < 100; i++) {
            for (size_t j = 0; j < small.size(); j++) small[j] = (unsigned char)(i + j);
            CHECK(p.Push(small.data(), small.size()));
        }
        std::vector<unsigned char> out(mb);
        for (int i = 0; i < 16; i++) {
            size_t got = 0;
            while (got < mb) got += p.Pop(out.data() + got, mb - got);
            CHECK(out == block);
        }
        CHECK(p.Room(0) > 0);
        for (int i = 0; i < 100; i++) {
            size_t got = 0;
            while (got < small.size()) got += p.Pop(out.data() + got, small.size() - got);
            bool same = true;
            for (size_t j = 0; j < small.size(); j++) same = same && out[j] == (unsigned char)(i + j);
            CHECK(same);
        }
        const auto w = p.Waited();
        CHECK(w.behind_count == 1);
        CHECK(w.behind_longest_ms >= 20 && w.behind_total_ms == w.behind_longest_ms);
        CHECK(w.slow_bytes == 100 * 2048);
        CHECK(w.count == 0); // no write had to wait
    }

    {
        // past the 16 MB more, a write waits until the install takes some
        Pipe p;
        for (size_t i = 0; i < (Pipe::kMax + Pipe::kSlowMax) / mb; i++) CHECK(p.Push(block.data(), block.size()));
        std::thread reader([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            std::vector<unsigned char> out(mb);
            size_t got = 0;
            while (got < mb) got += p.Pop(out.data() + got, mb - got);
        });
        CHECK(p.Push(block.data(), 2048));
        reader.join();
        const auto w = p.Waited();
        CHECK(w.count == 1 && w.longest_ms >= 50);
    }

    {
        // an install that ended well with the file still arriving: the rest is taken and dropped
        Pipe p;
        for (int i = 0; i < 16; i++) CHECK(p.Push(block.data(), block.size()));
        CHECK(p.Room(0) == 0);
        p.Finish();
        CHECK(p.Room(1000) == SIZE_MAX);
        for (int i = 0; i < 40; i++) CHECK(p.Push(block.data(), block.size())); // past every limit, no wait
        CHECK(p.Received() == 56 * mb);
        unsigned char b[16];
        CHECK(p.Pop(b, sizeof(b)) == 0);
        CHECK(!p.Broken());
        // a failed install breaks it, and finishing does not mend it
        Pipe q;
        q.Break();
        q.Finish();
        CHECK(!q.Push(block.data(), 10));
    }

    {
        // broken: room for anything, and a write fails at once
        Pipe p;
        for (int i = 0; i < 16; i++) p.Push(block.data(), block.size());
        p.Break();
        CHECK(p.Room(1000) == SIZE_MAX);
        CHECK(!p.Push(block.data(), 10));
    }

    if (failures) {
        std::printf("mtp_pipe_test: %d failures\n", failures);
        return 1;
    }
    std::printf("mtp_pipe_test: ok\n");
    return 0;
}
