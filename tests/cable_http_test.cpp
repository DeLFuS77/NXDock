// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The requests to the library over the USB cable, against a web server made up here at the other
// end of a pretend one: what is sent and read, bodies with a length, in chunks and until the end,
// answers cut or that are none, a key refused before all is sent, waiting, stopping and the cable
// pulled out. Then the same through http.cpp and the network source, as the program uses them.
#include "cable_http.hpp"
#include "cable_pretend.hpp"
#include "http.hpp"
#include "http_source.hpp"

#include <curl/curl.h>
#include <string>

using namespace nxdock;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

extern "C" void log_write(const char*, ...) {}

static std::string Pattern(size_t from, size_t size) {
    std::string s(size, '\0');
    for (size_t i = 0; i < size; i++) s[i] = char(((from + i) * 31 + ((from + i) >> 8)) & 0xFF);
    return s;
}

static constexpr size_t kGame = 9000001;

// The library: it answers a request once it is whole, with the bytes `Answer` gives for it.
struct Library {
    Cable cable;
    Computer computer{cable};
    cable::Session session;
    std::thread thread;
    std::map<uint16_t, std::string> asked;
    std::map<uint16_t, bool> answered;
    std::mutex mutex;
    std::vector<std::string> heads; // of the requests, as they came
    std::string last_body;
    std::atomic<int> cuts = 0; // how many answers of a game are cut half way

    Library() {
        computer.own = [this](Kind kind, uint16_t id, const Bytes& data) {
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
            const bool refused = head.find(" /refused ") != std::string::npos;
            if (!refused && request.size() < end + 4 + size) return true;
            {
                std::lock_guard lock(mutex);
                heads.push_back(head);
                last_body = request.substr(end + 4);
            }
            const std::string answer = Answer(head, request.substr(end + 4));
            if (answer.empty()) return true; // it never does
            computer.waiting[id].assign(answer.begin(), answer.end());
            computer.ending[id] = answered[id] = true;
            computer.Give(id);
            return true;
        };
        computer.Start();
        thread = std::thread([this] { session.Run(cable, {1, 2, 3}); });
        cable::Use(&session);
    }
    ~Library() {
        cable.Stop();
        thread.join();
        cable::Use(nullptr);
    }

    std::string Answer(const std::string& head, const std::string& body) {
        const auto is = [&](const char* path) { return head.find(std::string(" ") + path + " ") != std::string::npos; };
        const auto whole = [](const std::string& b, const char* status = "200 OK", const std::string& more = "") {
            return std::string("HTTP/1.1 ") + status + "\r\nContent-Length: " + std::to_string(b.size()) + "\r\n" + more + "\r\n" + b;
        };
        if (is("/hello")) return whole("{\"app\":1}", "200 OK", "Retry-After: 7\r\nlocation: /there\r\n");
        if (is("/echo")) return "HTTP/1.1 100 Continue\r\n\r\n" + whole(body, "201 Created");
        if (is("/empty")) return whole("");
        if (is("/none")) return "HTTP/1.1 204 No Content\r\n\r\n";
        if (is("/chunks")) return "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6;x=y\r\n cable\r\n0\r\nAfter: 1\r\n\r\n";
        if (is("/chunkcut")) return "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhel";
        if (is("/badchunk")) return "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\nhello\r\n0\r\n\r\n";
        if (is("/end")) return "HTTP/1.1 200 OK\r\n\r\n" + Pattern(0, 300000);
        if (is("/cut")) return "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nshort";
        if (is("/garbage")) return "SSH-2.0-nothing\r\n\r\n";
        if (is("/badlength")) return "HTTP/1.1 200 OK\r\nContent-Length: -5\r\n\r\n";
        if (is("/endless")) return "HTTP/1.1 200 OK\r\nX: " + std::string(100000, 'a');
        if (is("/refused")) return whole("no", "401 Unauthorized");
        if (is("/missing")) return whole("a page that says so", "404 Not Found");
        if (is("/game")) {
            if (head.find("Authorization: Basic bnhkb2NrOmtleQ==\r\n") == std::string::npos) return whole("", "401 Unauthorized");
            const size_t at = head.find("Range: bytes=");
            if (at == std::string::npos) return whole(Pattern(0, kGame));
            size_t from = 0, to = 0;
            std::sscanf(head.c_str() + at, "Range: bytes=%zu-%zu", &from, &to);
            auto answer = whole(Pattern(from, to - from + 1), "206 Partial Content",
                "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" + std::to_string(kGame) + "\r\n");
            if (cuts > 0) cuts--, answer.resize(answer.size() / 2);
            return answer;
        }
        return "";
    }
    std::string Head() {
        std::lock_guard lock(mutex);
        return heads.empty() ? "" : heads.back();
    }
};

static cable::Answer Get(const char* path, std::string& body, long silent_ms = 3000) {
    cable::Request q;
    q.url = std::string(cable::kAddress) + path;
    q.silent_ms = silent_ms;
    q.body = [&](char* p, size_t n) { body.append(p, n); return true; };
    return cable::Ask(q);
}

int main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    CHECK(cable::Over("http://cable") && cable::Over("http://cable/") && cable::Over("http://cable/install?x=1"));
    CHECK(!cable::Over("http://cable.example.com/") && !cable::Over("http://cable:80/") && !cable::Over("https://cable/") && !cable::Over(""));
    {
        // nothing plugged in
        std::string body;
        CHECK(Get("/hello", body).error == "no library on the cable");
    }
    {
        Library library;
        CHECK(library.session.WaitReady(3000));
        const int sessions = library.computer.sessions; // hello is said again until it is answered
        // what is asked, and the first line and the headers of the answer
        std::string body, headers;
        cable::Request q;
        q.url = "http://cable/hello#there";
        q.user = "nxdock";
        q.pass = "key";
        q.headers = {"Accept: application/json", "Expect:", "X-Empty;", "Bad: a\r\nInjected: b"};
        q.header = [&](char* p, size_t n) { headers.append(p, n); };
        q.body = [&](char* p, size_t n) { body.append(p, n); return true; };
        auto a = cable::Ask(q);
        CHECK(a.error.empty() && a.status == 200 && body == "{\"app\":1}");
        CHECK(headers == "HTTP/1.1 200 OK\r\nContent-Length: 9\r\nRetry-After: 7\r\nlocation: /there\r\n");
        CHECK(library.Head() == "GET /hello HTTP/1.1\r\nHost: cable\r\nConnection: close\r\nUser-Agent: NXDock/test\r\n"
                                "Authorization: Basic bnhkb2NrOmtleQ==\r\nAccept: application/json\r\nX-Empty:\r\n");
        q.url = "http://cable/a\r\nHost: b";
        CHECK(cable::Ask(q).error == "not an address");

        // the bodies
        CHECK(Get("/empty", body = "").error.empty() && body.empty());
        CHECK(Get("/none", body = "").status == 204 && body.empty());
        CHECK(Get("/chunks", body = "").error.empty() && body == "hello cable");
        CHECK(Get("/end", body = "").error.empty() && body == Pattern(0, 300000));
        for (const char* path : {"/cut", "/chunkcut"}) {
            a = Get(path, body = "");
            CHECK(a.status == 200 && a.error == "the answer was cut");
        }
        for (const char* path : {"/garbage", "/badlength", "/badchunk", "/endless"}) CHECK(Get(path, body = "").error == "not an answer");
        CHECK(library.computer.sessions == sessions);

        // nobody answers: the time goes by, or it is stopped
        auto from = Clock::now();
        CHECK(Get("/never", body = "", 300).error == "the cable is silent");
        CHECK(Clock::now() - from < 2s);
        std::atomic<bool> stop = false;
        std::thread stopper([&] { std::this_thread::sleep_for(150ms); stop = true; });
        cable::Request waits;
        waits.url = "http://cable/never";
        waits.stop = [&] { return stop.load(); };
        from = Clock::now();
        CHECK(cable::Ask(waits).error == "stopped");
        CHECK(Clock::now() - from < 2s);
        stopper.join();
        waits.stop = nullptr;
        waits.total_ms = 250;
        CHECK(cable::Ask(waits).error == "it took too long");

        // through http.cpp: JSON, what is sent from a file, and answers that say no
        auto r = http::Get("http://cable/hello", "key", 5000);
        CHECK(r.status == 200 && r.body == "{\"app\":1}" && r.error.empty() && r.retry_after == 7);
        r = http::PostJson("http://cable/echo", "{\"a\":2}", "key", 5000);
        CHECK(r.status == 201 && r.body == "{\"a\":2}");
        CHECK(library.Head().starts_with("POST /echo HTTP/1.1\r\n") && library.Head().find("Content-Type: application/json\r\n") != std::string::npos);
        r = http::Delete("http://cable/none", "key");
        CHECK(r.status == 204 && library.Head().starts_with("DELETE /none HTTP/1.1\r\n"));
        r = http::GetLarge("http://cable/end", "key", 5000, 1000);
        CHECK(r.status == 0 && !r.error.empty()); // more than was taken
        std::atomic<bool> cancel = true;
        CHECK(!http::GetLarge("http://cable/never", "key", 5000, 1000, &cancel).error.empty());
        const std::string save = Pattern(5, 700000);
        for (const char* path : {"/echo", "/refused"}) {
            size_t at = 0, told = 0;
            r = http::Send("POST", std::string("http://cable") + path, "key", save.size(),
                [&](char* to, size_t max) { const size_t n = save.copy(to, max, at); at += n; return long(n); },
                [&](uint64_t done) { told = size_t(done); return true; }, "application/zip");
            if (path[1] == 'e') {
                std::lock_guard lock(library.mutex);
                CHECK(r.status == 201 && library.last_body == save && told == save.size());
            } else {
                CHECK(r.status == 401 && at < save.size());
            }
        }
        std::string got;
        const auto write = [&](const char* p, size_t n) { got.append(p, n); return true; };
        r = http::Receive("http://cable/end", "key", 1 << 20, write);
        CHECK(r.status == 200 && r.error.empty() && got == Pattern(0, 300000));
        got.clear();
        r = http::Receive("http://cable/missing", "key", 1 << 20, write);
        CHECK(r.status == 404 && r.error == "HTTP 404" && got.empty());

        // cancelled while nothing moves
        const auto began = Clock::now();
        r = http::Receive("http://cable/never", "key", 1 << 20, write, [&](uint64_t) { return Clock::now() - began < 200ms; });
        CHECK(!r.error.empty() && Clock::now() - began < 2s);

        // a game, by several connections at once, with answers cut half way and asked again
        library.cuts = 3;
        HttpSource::Options options;
        options.connections = 4;
        options.piece = 1 << 20;
        options.give_up_seconds = 10;
        sphaira::ui::ProgressBox box;
        HttpSource source("http://cable/game", "key", options, &box);
        CHECK(R_SUCCEEDED(source.Open()) && source.Size() == s64(kGame));
        source.HintRange(0, s64(kGame));
        std::string game(kGame, '\0');
        for (size_t at = 0; at < kGame;) {
            const size_t n = std::min<size_t>(3000000, kGame - at);
            u64 read = 0;
            if (R_FAILED(source.Read(game.data() + at, s64(at), s64(n), &read)) || read == 0) break;
            at += read;
        }
        CHECK(game == Pattern(0, kGame));
        CHECK(library.cuts == 0 && library.computer.sessions == sessions);
    }
    {
        // the cable is pulled out while something waits
        Library library;
        std::thread pull([&] { std::this_thread::sleep_for(100ms); library.cable.Stop(); });
        std::string body;
        const auto from = Clock::now();
        CHECK(!Get("/never", body, 20000).error.empty());
        CHECK(Clock::now() - from < 3s);
        pull.join();
    }
    std::printf(failures ? "%d failed\n" : "all right\n", failures.load());
    return failures ? 1 : 0;
}
