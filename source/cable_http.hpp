// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The requests to the library over the USB cable. They go straight into a stream of the session, not
// through curl nor the sockets of the console, so they need no network: airplane mode, or a console
// whose Wi-Fi is broken. The library on the cable has an address of its own, so everything that
// keeps one or compares it (the link, the origin a key belongs to) stays as it is.
namespace nxdock::cable {

class Session;

constexpr char kAddress[] = "http://cable";

// whether an address is the one of the library on the cable
bool Over(const std::string& url);

// The session the requests go through, from any thread; none: they fail at once. The one before is
// not used any more once this returns: the requests in flight fail first.
void Use(Session* session);

// whether the library answers on the cable now
bool Ready();

struct Request {
    std::string method = "GET";
    std::string url;
    std::string user, pass;           // of basic authentication; empty: none
    std::vector<std::string> headers; // whole lines, "Name: value"

    // what is sent: `size` bytes that `read(buffer, max)` gives (0 at the end, -1 on error)
    bool sends = false;
    uint64_t size = 0;
    std::function<long(char*, size_t)> read;

    // each line of the headers of the answer with its end, the first one included, as curl gives
    // them; then its body in pieces, where false stops
    std::function<void(char*, size_t)> header;
    std::function<bool(char*, size_t)> body;
    std::function<bool()> stop; // asked often: true stops

    long connect_ms = 5000;
    long silent_ms = 60000; // without a byte either way
    long total_ms = 0;      // for all of it; 0: no limit
};

struct Answer {
    long status = 0;   // of the answer, also when its body was cut
    std::string error; // why it is not whole; empty when it is
};

Answer Ask(const Request& request);

} // namespace nxdock::cable
