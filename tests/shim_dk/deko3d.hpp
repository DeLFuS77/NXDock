// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once
// A deko3d that only counts the blocks of memory it is asked for, for mem_pool_test.
#include <cstdint>
#include <cstdlib>

using DkGpuAddr = std::uint64_t;
constexpr DkGpuAddr DK_GPU_ADDR_INVALID = ~DkGpuAddr(0);
constexpr std::uint32_t DK_MEMBLOCK_ALIGNMENT = 0x1000, DK_CMDMEM_ALIGNMENT = 4, DK_SHADER_CODE_UNUSABLE_SIZE = 1024;
enum : std::uint32_t { DkMemBlockFlags_CpuUncached = 1, DkMemBlockFlags_GpuCached = 2, DkMemBlockFlags_Code = 4 };

namespace dk {

struct Device {};

struct MemBlock {
    static inline int s_blocks = 0;
    static inline std::uint64_t s_bytes = 0;
    void* mem = nullptr;
    explicit operator bool() const { return mem; }
    void* getCpuAddr() const { return mem; }
    DkGpuAddr getGpuAddr() const { return DkGpuAddr(reinterpret_cast<std::uintptr_t>(mem)); }
    void destroy() { std::free(mem); mem = nullptr; }
};

struct MemBlockMaker {
    std::uint32_t size;
    MemBlockMaker(Device, std::uint32_t bytes) : size(bytes) {}
    MemBlockMaker& setFlags(std::uint32_t) { return *this; }
    MemBlock create() {
        MemBlock::s_blocks++;
        MemBlock::s_bytes += size;
        return MemBlock{std::malloc(size)};
    }
};

} // namespace dk
