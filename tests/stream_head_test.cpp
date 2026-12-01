// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
// The start of a stream read again (#6): over MTP the kind of a file is told from its first
// bytes, then the container reads its header from 0 again. A reader that only goes forward, as
// the one of MTP, with what StreamHead keeps.
#include "stream_head.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

using nxdock::StreamHead;

static int failed = 0;
static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        failed++;
    }
}

// as PipeSource: the start again from what is kept, the rest only forward
struct Forward {
    const std::vector<unsigned char>& data;
    size_t pos = 0; // what the stream has given
    StreamHead head;
    bool Read(void* buf, long long off, size_t size) {
        auto out = static_cast<unsigned char*>(buf);
        if (size && off < (long long)pos) {
            const size_t n = head.Serve(off, out, size);
            out += n;
            off += (long long)n;
            size -= n;
        }
        if (size && off < (long long)pos) return false; // behind what is kept: a bad seek
        while (size) {
            if (off > (long long)pos) {
                const size_t n = std::min<size_t>(size_t(off) - pos, 4096);
                head.Keep((long long)pos, data.data() + pos, n);
                pos += n;
                continue;
            }
            const size_t n = std::min<size_t>(size, 1000); // the stream gives pieces
            if (pos + n > data.size()) return false;
            std::memcpy(out, data.data() + pos, n);
            head.Keep((long long)pos, out, n);
            out += n;
            pos += n;
            off += (long long)n;
            size -= n;
        }
        return true;
    }
};

int main() {
    std::vector<unsigned char> file(300 * 1024);
    for (size_t i = 0; i < file.size(); i++) file[i] = (unsigned char)(i * 7 + i / 251);

    {
        Forward f{file, 0, {}};
        std::vector<unsigned char> kind(0x1104), header(16), table(0x2000);
        Check(f.Read(kind.data(), 0, kind.size()), "what kind of file it is, from its start");
        Check(f.Read(header.data(), 0, header.size()) && std::memcmp(header.data(), file.data(), 16) == 0,
              "the header from 0 again (it failed with 2506-0002)");
        Check(f.Read(table.data(), 16, table.size()) && std::memcmp(table.data(), file.data() + 16, table.size()) == 0,
              "a table that starts in what is kept and goes on in the stream");
        std::vector<unsigned char> later(5000);
        Check(f.Read(later.data(), 100000, later.size()) && std::memcmp(later.data(), file.data() + 100000, later.size()) == 0,
              "skipping forward, as the core does");
        Check(f.Read(header.data(), 0, header.size()) && std::memcmp(header.data(), file.data(), 16) == 0,
              "the start is still kept after skipping");
        std::vector<unsigned char> behind(100);
        Check(!f.Read(behind.data(), 90000, behind.size()), "behind the kept start: still refused");
        Check(f.head.Size() == StreamHead::kKeep, "only the first 64 KB are kept");
    }
    {
        StreamHead h;
        unsigned char b[4] = {1, 2, 3, 4};
        h.Keep(10, b, 4);
        Check(h.Size() == 0, "bytes that do not follow what is kept are not kept");
        h.Keep(0, b, 4);
        unsigned char out[8] = {};
        Check(h.Serve(2, out, 8) == 2 && out[0] == 3 && out[1] == 4, "served up to what is kept");
        Check(h.Serve(4, out, 8) == 0 && h.Serve(-1, out, 8) == 0, "nothing past it, nor before 0");
    }

    if (failed) return 1;
    std::printf("stream_head_test: ok\n");
    return 0;
}
