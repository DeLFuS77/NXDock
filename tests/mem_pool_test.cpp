// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The memory pool of nanovg-deko3d, as CMakeLists.txt leaves it: what is freed is used again.
// Taking a free piece with one child out of its tree dropped that child, and the memory of it was
// lost until NXDock was closed: 1 MB for every cover drawn.
#include <nanovg/framework/CMemPool.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

static int g_failed = 0;
static void Check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failed++;
}

int main() {
    {
        // the data pool of NXDock: the block made for the letters, and covers coming and going
        CMemPool pool{dk::Device{}, 0, 1024 * 1024};
        auto commands = pool.allocate(0x1000);
        pool.allocate(5 * 1024 * 1024 + 64 * 1024).destroy();
        auto vertices = pool.allocate(200 * 1024, 16);
        auto uniforms = pool.allocate(0x100, 0x100);
        const int before = dk::MemBlock::s_blocks;
        for (int i = 0; i < 2000; i++) {
            auto picture = pool.allocate(288 * 288 * 4, 32);
            auto copy = pool.allocate(0x1000);
            // the text of a frame makes its own come and go in between
            auto text = i % 3 ? CMemPool::Handle{} : pool.allocate(40 * 1024 + 512 * unsigned(i % 11), 16);
            copy.destroy();
            picture.destroy();
            text.destroy();
        }
        std::printf("     2000 covers: %d new blocks\n", dk::MemBlock::s_blocks - before);
        Check(dk::MemBlock::s_blocks - before <= 1, "2000 covers take no more memory than one");
        uniforms.destroy();
        vertices.destroy();
        commands.destroy();
    }
    {
        // anything, in any order: no piece given twice, and all of it back at the end
        CMemPool pool{dk::Device{}, 0, 1024 * 1024};
        std::mt19937 rng(20261224);
        struct Piece {
            CMemPool::Handle handle;
            unsigned char mark;
        };
        std::vector<Piece> live;
        std::uint64_t held = 0, most = 0;
        const std::uint64_t before = dk::MemBlock::s_bytes;
        bool whole = true;
        const auto drop = [&](size_t at) {
            auto& p = live[at];
            const auto* bytes = static_cast<const unsigned char*>(p.handle.getCpuAddr());
            for (std::uint32_t i = 0; i < p.handle.getSize(); i++) whole = whole && bytes[i] == p.mark;
            held -= p.handle.getSize();
            p.handle.destroy();
            live[at] = live.back();
            live.pop_back();
        };
        for (int i = 0; i < 40000; i++) {
            if (live.size() < 60 && (live.empty() || rng() % 2)) {
                const std::uint32_t size = 1 + rng() % (rng() % 8 ? 6000 : 300000);
                Piece p{pool.allocate(size, 1u << (rng() % 9)), static_cast<unsigned char>(i)};
                if (!p.handle) {
                    whole = false;
                    break;
                }
                std::memset(p.handle.getCpuAddr(), p.mark, p.handle.getSize());
                held += p.handle.getSize();
                most = held > most ? held : most;
                live.push_back(p);
            } else {
                drop(rng() % live.size());
            }
        }
        while (!live.empty()) drop(live.size() - 1);
        const std::uint64_t taken = dk::MemBlock::s_bytes - before;
        std::printf("     at most %.1f MB held, %.1f MB taken\n", double(most) / 1048576.0, double(taken) / 1048576.0);
        Check(whole, "no piece is given twice");
        Check(taken <= most * 3 + 2 * 1024 * 1024, "what is freed is used again");
        // everything free again: a block is one piece
        const int blocks = dk::MemBlock::s_blocks;
        auto all = pool.allocate(1024 * 1024);
        Check(all && dk::MemBlock::s_blocks == blocks, "all free again, a whole block is one piece");
        all.destroy();
    }
    std::printf("mem_pool: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed ? 1 : 0;
}
