// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// What the web asks of the queue (22A), read from the answer of the library app: pause, go on and
// cancel a job; anything else, or a cancel without a job, is left out.
#include "http.hpp"
#include "queue_report.hpp"

#include <chrono>
#include <cstdio>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

// the core's log goes nowhere in the test
extern "C" void log_write(const char*, ...) {}

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main() {
    const auto c = ParseQueueCommands(R"({"commands":[{"id":"a1","action":"pause"},{"id":"a2","action":"cancel","job":3,"game":"Game"},
        {"id":"a3","action":"cancel"},{"id":"a4","action":"explode"},{"id":"a5","action":"resume"}]})");
    CHECK(c.size() == 3);
    CHECK(c.size() == 3 && c[0].action == "pause" && c[1].action == "cancel" && c[1].job == 3 && c[1].game == "Game" && c[2].action == "resume");
    CHECK(ParseQueueCommands(R"({"commands":[]})").empty());
    CHECK(ParseQueueCommands("not json").empty());

    // a library that takes the request and never answers: closing does not wait for its time limit
    const int library = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(at);
    CHECK(bind(library, reinterpret_cast<sockaddr*>(&at), len) == 0 && listen(library, 4) == 0 &&
          getsockname(library, reinterpret_cast<sockaddr*>(&at), &len) == 0);
    const std::string url = "http://127.0.0.1:" + std::to_string(ntohs(at.sin_port));
    const auto seconds = [](auto since) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count(); };
    auto closing = std::chrono::steady_clock::now();
    {
        QueueReport report;
        report.SetLink(url, "key");
        report.Live("{}");
        // a save on its way to the library and one coming from it (#25)
        long sent = -1, got = -1;
        std::thread up([&] { sent = http::Send("POST", url + "/save", "key", 1 << 20, [](char*, size_t max) { return long(max); }).status; });
        std::thread down([&] { got = http::Receive(url + "/save", "key", 1 << 20, [](const char*, size_t) { return true; }).status; });
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        closing = std::chrono::steady_clock::now();
        http::Close();
        up.join();
        down.join();
        CHECK(sent == 0 && got == 0);
    }
    CHECK(seconds(closing) < 2.5);
    // and nothing is asked any more
    closing = std::chrono::steady_clock::now();
    CHECK(http::Get(url, "", 6000).status == 0 && seconds(closing) < 1.5);
    close(library);
    std::printf(failures ? "%d failed\n" : "queue_report: all passed\n", failures);
    return failures ? 1 : 0;
}
