// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

// The first bytes of a stream that can only go forward (MTP), kept to be read again: what kind
// of file it is is told from its first bytes, and then the container reads its header from 0
// once more (#6). Only the start is kept, so the memory stays small whatever the size of the file.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace nxdock {

class StreamHead {
public:
    static constexpr size_t kKeep = 64 * 1024; // the header of a PFS0 or an XCI, and its tables

    // the bytes [off, off + size) that were kept: copied to out, how many (0 when off is past them)
    size_t Serve(int64_t off, void* out, size_t size) const {
        if (off < 0 || uint64_t(off) >= m_bytes.size()) return 0;
        const size_t n = std::min(size, m_bytes.size() - size_t(off));
        std::memcpy(out, m_bytes.data() + off, n);
        return n;
    }

    // bytes read from the stream at off: kept while they follow what is kept and are in its start
    void Keep(int64_t off, const void* data, size_t size) {
        if (off < 0 || uint64_t(off) != m_bytes.size() || m_bytes.size() >= kKeep) return;
        const size_t n = std::min(size, kKeep - m_bytes.size());
        const auto* p = static_cast<const unsigned char*>(data);
        m_bytes.insert(m_bytes.end(), p, p + n);
    }

    size_t Size() const { return m_bytes.size(); }

private:
    std::vector<unsigned char> m_bytes;
};

} // namespace nxdock
