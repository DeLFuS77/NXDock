// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "cable_http.hpp"
#include "cable.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <shared_mutex>
#include <string_view>
#include <strings.h>

namespace nxdock::cable {
namespace {

using Clock = std::chrono::steady_clock;

constexpr int kStep = 100;             // ms between two looks at `stop`
constexpr size_t kPiece = 64 * 1024;   // read and written at once
constexpr size_t kLongestLine = 16 * 1024;
constexpr size_t kMostHeaders = 64 * 1024;

std::shared_mutex g_mutex; // held to read during a request
Session* g_session = nullptr;
std::atomic<bool> g_cut{false}; // the session is about to change: nobody waits for it any more

std::string Base64(const std::string& in) {
    static constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        uint32_t v = uint32_t((unsigned char)in[i]) << 16;
        if (i + 1 < in.size()) v |= uint32_t((unsigned char)in[i + 1]) << 8;
        if (i + 2 < in.size()) v |= (unsigned char)in[i + 2];
        out += kLetters[v >> 18];
        out += kLetters[v >> 12 & 63];
        out += i + 1 < in.size() ? kLetters[v >> 6 & 63] : '=';
        out += i + 2 < in.size() ? kLetters[v & 63] : '=';
    }
    return out;
}

// a line of a header never holds the end of another
bool OneLine(const std::string& text) {
    return text.find_first_of(std::string_view("\r\n\0", 3)) == std::string::npos;
}

class Exchange {
public:
    Exchange(const Request& request, Session& session) : m_request(request), m_session(session), m_began(Clock::now()), m_moved(m_began) {}
    ~Exchange() {
        if (m_id >= 0) m_session.Close(m_id);
    }

    Answer Run() {
        m_buffer.reset(new (std::nothrow) char[kPiece]);
        if (!m_buffer) return Fail("no memory");
        if (Open() && SendAll() && ReadHeaders() && ReadBody()) m_answer.error.clear();
        else if (m_answer.error.empty()) m_answer.error = "the library on the cable did not answer";
        return m_answer;
    }

private:
    Answer Fail(const char* why) {
        if (m_answer.error.empty()) m_answer.error = why;
        return m_answer;
    }
    bool No(const char* why) {
        Fail(why);
        return false;
    }

    // whether to go on waiting
    bool Patient() {
        if (g_cut) return No("the cable was let go");
        if (m_request.stop && m_request.stop()) return No("stopped");
        const auto now = Clock::now();
        if (m_request.total_ms > 0 && now - m_began > std::chrono::milliseconds(m_request.total_ms)) return No("it took too long");
        if (m_request.silent_ms > 0 && now - m_moved > std::chrono::milliseconds(m_request.silent_ms)) return No("the cable is silent");
        return true;
    }

    bool Open() {
        const auto until = m_began + std::chrono::milliseconds(m_request.connect_ms);
        for (;;) {
            // every stream may be taken: one is free in a moment
            if (m_session.WaitReady(kStep) && (m_id = m_session.Open()) >= 0) {
                m_moved = Clock::now();
                return true;
            }
            if (!Patient()) return false;
            if (Clock::now() > until) return No("no library on the cable");
            if (m_session.Ready()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    // false: it failed, or the answer is there before all was sent, and `early` tells which
    bool Send(const char* data, size_t size, bool& early) {
        while (size > 0) {
            bool readable = false, writable = false;
            if (!m_session.Wait(m_id, &readable, &writable, kStep)) {
                if (!Patient()) return false;
                continue;
            }
            // an answer that does not wait for what is sent: a key refused, no space
            if (readable) {
                early = true;
                return false;
            }
            const long n = m_session.Send(m_id, data, size, kStep);
            if (n == Session::kLater) {
                if (!Patient()) return false;
                continue;
            }
            if (n < 0) {
                early = true; // closed there: what it told is read
                return false;
            }
            data += n;
            size -= size_t(n);
            m_moved = Clock::now();
            if (!Patient()) return false;
        }
        return true;
    }

    bool SendAll() {
        const auto& r = m_request;
        std::string path = r.url.substr(sizeof(kAddress) - 1);
        path = path.substr(0, path.find('#'));
        if (path.empty() || path[0] != '/') path = "/" + path;
        std::string head = r.method + " " + path + " HTTP/1.1\r\nHost: cable\r\nConnection: close\r\nUser-Agent: NXDock/" NXDOCK_VERSION "\r\n";
        if (!OneLine(r.method + path)) return No("not an address");
        if (!r.user.empty() || !r.pass.empty()) head += "Authorization: Basic " + Base64(r.user + ":" + r.pass) + "\r\n";
        for (const auto& line : r.headers) {
            // "Name;" is an empty one for curl, and "Name:" one that is not sent
            if (!OneLine(line) || line.empty() || line.back() == ':') continue;
            if (line.back() == ';') head += line.substr(0, line.size() - 1) + ":\r\n";
            else head += line + "\r\n";
        }
        if (r.sends) head += "Content-Length: " + std::to_string(r.size) + "\r\n";
        head += "\r\n";
        bool early = false;
        if (!Send(head.data(), head.size(), early)) return early;
        for (uint64_t left = r.sends ? r.size : 0; left > 0;) {
            const long n = r.read(m_buffer.get(), size_t(std::min<uint64_t>(left, kPiece)));
            if (n <= 0 || uint64_t(n) > left) return No("what is sent could not be read");
            if (!Send(m_buffer.get(), size_t(n), early)) return early;
            left -= uint64_t(n);
        }
        return true;
    }

    // more of the answer into the buffer: 0 at its end, -1 when it failed
    long More() {
        for (;;) {
            const long n = m_session.Receive(m_id, m_buffer.get(), kPiece, kStep);
            if (n == Session::kLater) {
                if (!Patient()) return -1;
                continue;
            }
            if (n < 0) {
                Fail("the cable was cut");
                return -1;
            }
            m_at = 0;
            m_there = size_t(n);
            m_moved = Clock::now();
            return n;
        }
    }

    bool Line(std::string& line) {
        line.clear();
        for (;;) {
            if (m_at == m_there) {
                const long n = More();
                if (n == 0) Fail("the answer was cut");
                if (n <= 0) return false;
            }
            const char* from = m_buffer.get() + m_at;
            const auto* end = static_cast<const char*>(std::memchr(from, '\n', m_there - m_at));
            const size_t n = end ? size_t(end - from) + 1 : m_there - m_at;
            if (line.size() + n > kLongestLine) return No("not an answer");
            line.append(from, n);
            m_at += n;
            if (end) return true;
        }
    }

    static bool Header(const std::string& line, const char* name, std::string& value) {
        const size_t n = std::strlen(name);
        if (line.size() <= n || line[n] != ':' || strncasecmp(line.c_str(), name, n) != 0) return false;
        size_t a = n + 1, b = line.size();
        while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
        while (b > a && std::strchr(" \t\r\n", line[b - 1])) b--;
        value = line.substr(a, b - a);
        return true;
    }

    bool ReadHeaders() {
        std::string line, value;
        size_t all = 0;
        for (;;) {
            if (!Line(line)) return false;
            if (line.rfind("HTTP/1.", 0) != 0 || line.size() < 12 || line[8] != ' ') return No("not an answer");
            m_answer.status = std::strtol(line.c_str() + 9, nullptr, 10);
            m_left = -1;
            m_chunked = false;
            for (;;) {
                if (m_request.header) m_request.header(line.data(), line.size());
                if (!Line(line)) return false;
                if ((all += line.size()) > kMostHeaders) return No("not an answer");
                if (line == "\r\n" || line == "\n") break;
                if (Header(line, "Content-Length", value)) {
                    char* end = nullptr;
                    m_left = std::strtoll(value.c_str(), &end, 10);
                    if (value.empty() || *end || m_left < 0) return No("not an answer");
                } else if (Header(line, "Transfer-Encoding", value)) {
                    if (strcasecmp(value.c_str(), "chunked") != 0) return No("not an answer");
                    m_chunked = true;
                }
            }
            if (m_answer.status >= 200) return true; // 1xx: the answer comes after it
        }
    }

    // `size` bytes of the body; below 0, all until the end
    bool Give(long long size) {
        while (size != 0) {
            if (m_at == m_there) {
                const long n = More();
                if (n < 0) return false;
                if (n == 0) return size < 0 || No("the answer was cut");
            }
            const size_t n = size < 0 ? m_there - m_at : size_t(std::min<long long>(size, (long long)(m_there - m_at)));
            if (m_request.body && !m_request.body(m_buffer.get() + m_at, n)) return No("stopped");
            m_at += n;
            if (size > 0) size -= (long long)n;
            if (!Patient()) return false;
        }
        return true;
    }

    bool ReadBody() {
        if (m_request.method == "HEAD" || m_answer.status == 204 || m_answer.status == 304) return true;
        if (!m_chunked) return Give(m_left);
        std::string line;
        for (;;) {
            if (!Line(line)) return false;
            char* end = nullptr;
            const long long size = std::strtoll(line.c_str(), &end, 16);
            if (end == line.c_str() || size < 0 || !std::strchr("; \r\n", *end)) return No("not an answer");
            if (size == 0) break;
            if (!Give(size) || !Line(line)) return false;
            if (line != "\r\n") return No("not an answer");
        }
        do {
            if (!Line(line)) return false; // what follows the last one
        } while (line != "\r\n");
        return true;
    }

    const Request& m_request;
    Session& m_session;
    Clock::time_point m_began, m_moved;
    Answer m_answer;
    int m_id = -1;
    std::unique_ptr<char[]> m_buffer;
    size_t m_at = 0, m_there = 0;
    long long m_left = -1;
    bool m_chunked = false;
};

} // namespace

bool Over(const std::string& url) {
    constexpr size_t n = sizeof(kAddress) - 1;
    return url.compare(0, n, kAddress) == 0 && (url.size() == n || std::strchr("/?#", url[n]));
}

void Use(Session* session) {
    g_cut = true;
    std::unique_lock lock(g_mutex);
    g_session = session;
    g_cut = false;
}

bool Ready() {
    if (g_cut) return false;
    std::shared_lock lock(g_mutex);
    return g_session && g_session->Ready();
}

Answer Ask(const Request& request) {
    if (g_cut) return {0, "the cable was let go"}; // before the lock: whoever changes it waits for nobody new
    std::shared_lock lock(g_mutex);
    if (!g_session) return {0, "no library on the cable"};
    return Exchange(request, *g_session).Run();
}

} // namespace nxdock::cable
