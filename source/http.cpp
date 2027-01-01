// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "tls_pin.hpp"
#include "http.hpp"
#include "cable_http.hpp"

#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace nxdock::http {
namespace {


constexpr size_t kMaxBody = 64 * 1024;

struct Sink {
    std::string* body;
    size_t max;
};

size_t OnBody(char* data, size_t size, size_t count, void* user) {
    auto* sink = static_cast<Sink*>(user);
    const size_t n = size * count;
    return AppendCapped(*sink->body, data, n, sink->max) ? n : 0;
}

} // namespace

bool AppendCapped(std::string& body, const char* data, size_t n, size_t max) {
    if (body.size() + n > max) return false;
    try {
        body.append(data, n);
    } catch (...) {
        return false;
    }
    return true;
}

namespace {

// The header `name` (lower case, with its colon) of a line of headers: its value without spaces
// and the line end, or false when the line is another header.
bool HeaderValue(const char* data, size_t n, const char* name, size_t len, std::string& value) {
    if (n <= len) return false;
    for (size_t i = 0; i < len; i++) {
        if (std::tolower(static_cast<unsigned char>(data[i])) != name[i]) return false;
    }
    size_t a = len, b = n;
    while (a < b && (data[a] == ' ' || data[a] == '\t')) a++;
    while (b > a && (data[b - 1] == '\r' || data[b - 1] == '\n' || data[b - 1] == ' ')) b--;
    value.assign(data + a, b - a);
    return true;
}

// Retry-After of a 503 that asks to come back later (the library preparing its catalog), and
// Location of a redirect (a shop that sends to its login page), kept for the shop's log.
size_t OnHeader(char* data, size_t size, size_t count, void* user) {
    auto* r = static_cast<Response*>(user);
    const size_t n = size * count;
    static constexpr char kRetry[] = "retry-after:", kLocation[] = "location:";
    std::string value;
    if (HeaderValue(data, n, kRetry, sizeof(kRetry) - 1, value)) {
        const long v = std::strtol(value.c_str(), nullptr, 10);
        r->retry_after = std::clamp(v, 0L, 120L);
    } else if (HeaderValue(data, n, kLocation, sizeof(kLocation) - 1, value)) {
        r->location = value.substr(0, 256);
    }
    return n;
}

// The same requests to the library on the USB cable (cable_http.hpp).
cable::Request OnCable(const std::string& url, const std::string& key, Response& r) {
    cable::Request q;
    q.url = url;
    if (!key.empty()) SplitKey(key, q.user, q.pass);
    q.header = [&r](char* data, size_t n) { OnHeader(data, 1, n, &r); };
    return q;
}

std::atomic<bool> g_closed{false};

// asked by curl at least once a second, also while nothing comes
int OnCancel(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const auto* cancel = static_cast<const std::atomic<bool>*>(user);
    return g_closed.load() || (cancel && cancel->load()) ? 1 : 0;
}

Response Request(const std::string& url, const std::string* json, const std::string& key, long timeout_ms, size_t max_bytes = kMaxBody,
                 const std::atomic<bool>* cancel = nullptr, const char* method = nullptr) {
    Response r;
    Sink sink{&r.body, max_bytes};
    if (cable::Over(url)) {
        auto q = OnCable(url, key, r);
        q.method = method ? method : json ? "POST" : "GET";
        q.headers = {"Accept: application/json"};
        size_t at = 0;
        if (json) {
            q.headers.push_back("Content-Type: application/json");
            q.sends = true;
            q.size = json->size();
            q.read = [json, &at](char* to, size_t max) {
                const size_t n = json->copy(to, max, at);
                at += n;
                return long(n);
            };
        }
        q.body = [&sink](char* data, size_t n) { return OnBody(data, 1, n, &sink) == n; };
        q.stop = [cancel] { return g_closed.load() || (cancel && cancel->load()); };
        q.connect_ms = std::min(timeout_ms, 3000L);
        q.total_ms = timeout_ms;
        const auto answer = cable::Ask(q);
        r.error = answer.error;
        if (r.error.empty()) r.status = answer.status;
        return r;
    }
    CURL* curl = curl_easy_init();
    if (!curl) {
        r.error = "curl";
        return r;
    }
    curl_slist* headers = nullptr;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    tls::Apply(curl, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, OnBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, std::min(timeout_ms, 3000L));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "NXDock/" NXDOCK_VERSION);
    // gzip and deflate when the app offers them: a catalog of thousands of games is a tenth of its size
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, OnHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &r);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, OnCancel);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    if (!key.empty()) {
        static thread_local std::string user, pass;
        SplitKey(key, user, pass);
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_BASIC);
        curl_easy_setopt(curl, CURLOPT_USERNAME, user.c_str());
        curl_easy_setopt(curl, CURLOPT_PASSWORD, pass.c_str());
    }
    headers = curl_slist_append(headers, "Accept: application/json");
    if (json) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json->c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, long(json->size()));
    }
    if (method) curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    const CURLcode res = curl_easy_perform(curl);
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &r.status);
    } else {
        r.error = curl_easy_strerror(res);
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return r;
}

struct Stream {
    const std::function<long(char*, size_t)>* read = nullptr;
    const std::function<bool(const char*, size_t)>* write = nullptr;
    const std::function<bool(uint64_t)>* progress = nullptr;
    uint64_t done = 0, max = 0;
    std::string* body = nullptr; // a short answer to a send
};

size_t OnRead(char* data, size_t size, size_t count, void* user) {
    auto* s = static_cast<Stream*>(user);
    const long n = (*s->read)(data, size * count);
    if (n < 0) return CURL_READFUNC_ABORT;
    s->done += uint64_t(n);
    if (s->progress && *s->progress && !(*s->progress)(s->done)) return CURL_READFUNC_ABORT;
    return size_t(n);
}

size_t OnWrite(char* data, size_t size, size_t count, void* user) {
    auto* s = static_cast<Stream*>(user);
    const size_t n = size * count;
    if (s->body) {
        if (s->body->size() + n <= kMaxBody) s->body->append(data, n);
        return n;
    }
    if (s->done + n > s->max || !(*s->write)(data, n)) return 0;
    s->done += n;
    if (s->progress && *s->progress && !(*s->progress)(s->done)) return 0;
    return n;
}

CURL* Prepare(const std::string& url, const std::string& key) {
    CURL* curl = curl_easy_init();
    if (!curl) return nullptr;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    tls::Apply(curl, url);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "NXDock/" NXDOCK_VERSION);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 512L * 1024);
    // cut when NXDock closes, also while the other side answers nothing
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, OnCancel);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, nullptr);
    if (!key.empty()) {
        static thread_local std::string user, pass;
        SplitKey(key, user, pass);
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_BASIC);
        curl_easy_setopt(curl, CURLOPT_USERNAME, user.c_str());
        curl_easy_setopt(curl, CURLOPT_PASSWORD, pass.c_str());
    }
    return curl;
}

Response NoCurl() {
    Response r;
    r.error = "curl";
    return r;
}

void Finish(CURL* curl, CURLcode res, Response& r) {
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &r.status);
    } else {
        r.error = curl_easy_strerror(res);
        // a 4xx or 5xx that ended the transfer: its code is the answer (401 and 403 ask for a
        // user); any other failure stays without one, even after a 200 (a transfer cut halfway)
        if (res == CURLE_HTTP_RETURNED_ERROR) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &r.status);
    }
    curl_easy_cleanup(curl);
}

} // namespace

void Close() {
    g_closed = true;
}

void SplitKey(const std::string& key, std::string& user, std::string& pass) {
    const auto sep = key.find('');
    if (sep == std::string::npos) {
        user = "nxdock";
        pass = key;
    } else {
        user = key.substr(0, sep);
        pass = key.substr(sep + 1);
    }
}

Response Send(const std::string& method, const std::string& url, const std::string& key, uint64_t size,
              const std::function<long(char*, size_t)>& read, const std::function<bool(uint64_t)>& progress, const char* type) {
    std::string body;
    Stream s;
    s.read = &read;
    s.progress = &progress;
    s.body = &body;
    if (cable::Over(url)) {
        Response r;
        auto q = OnCable(url, key, r);
        q.method = method;
        q.headers = {std::string("Content-Type: ") + type};
        q.sends = true;
        q.size = size;
        q.read = [&s](char* to, size_t max) {
            const size_t n = OnRead(to, 1, max, &s);
            return n == CURL_READFUNC_ABORT ? -1L : long(n);
        };
        q.body = [&s](char* data, size_t n) { return OnWrite(data, 1, n, &s) == n; };
        q.stop = [&] { return g_closed.load() || (progress && !progress(s.done)); }; // also while nothing moves
        const auto answer = cable::Ask(q);
        r.error = answer.error;
        if (r.error.empty()) r.status = answer.status;
        r.body = std::move(body);
        return r;
    }
    CURL* curl = Prepare(url, key);
    if (!curl) return NoCurl();
    curl_easy_setopt(curl, CURLOPT_READFUNCTION, OnRead);
    curl_easy_setopt(curl, CURLOPT_READDATA, &s);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, OnWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    curl_slist* headers = curl_slist_append(nullptr, (std::string("Content-Type: ") + type).c_str());
    headers = curl_slist_append(headers, "Expect:");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    if (method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, curl_off_t(size));
    } else {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(size));
    }
    const CURLcode res = curl_easy_perform(curl);
    curl_slist_free_all(headers);
    Response r;
    Finish(curl, res, r);
    r.body = std::move(body);
    return r;
}

Response Receive(const std::string& url, const std::string& key, uint64_t max_bytes,
                 const std::function<bool(const char*, size_t)>& write, const std::function<bool(uint64_t)>& progress,
                 const std::vector<std::string>& headers) {
    Response r;
    Stream s;
    s.write = &write;
    s.progress = &progress;
    s.max = max_bytes;
    if (cable::Over(url)) {
        auto q = OnCable(url, key, r);
        q.headers = headers;
        // an answer of 400 or more is only its code: its body is not what was asked for
        long status = 0;
        q.header = [&r, &status](char* data, size_t n) {
            if (n > 9 && std::string(data, 5) == "HTTP/") status = std::strtol(data + 9, nullptr, 10);
            OnHeader(data, 1, n, &r);
        };
        q.body = [&s, &status](char* data, size_t n) { return status < 400 && OnWrite(data, 1, n, &s) == n; };
        q.stop = [&] { return g_closed.load() || (progress && !progress(s.done)); }; // also while nothing moves
        const auto answer = cable::Ask(q);
        r.error = answer.error;
        if (r.error.empty() || answer.status >= 400) r.status = answer.status;
        if (r.status >= 400) r.error = "HTTP " + std::to_string(r.status);
        return r;
    }
    CURL* curl = Prepare(url, key);
    if (!curl) return NoCurl();
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, OnWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, OnHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &r);
    curl_slist* list = nullptr;
    for (const auto& h : headers) list = curl_slist_append(list, h.c_str());
    if (list) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
    Finish(curl, curl_easy_perform(curl), r);
    curl_slist_free_all(list);
    return r;
}

std::string Origin(const std::string& url) {
    std::string lower;
    for (char c : url) lower += char(std::tolower(static_cast<unsigned char>(c)));
    std::string scheme, port;
    size_t at;
    if (lower.rfind("http://", 0) == 0) {
        scheme = "http";
        port = "80";
        at = 7;
    } else if (lower.rfind("https://", 0) == 0) {
        scheme = "https";
        port = "443";
        at = 8;
    } else {
        return "";
    }
    const size_t end = lower.find_first_of("/?#", at);
    std::string authority = lower.substr(at, end == std::string::npos ? std::string::npos : end - at);
    // a user in the address would send the key to another host than the one it seems
    if (authority.empty() || authority.find('@') != std::string::npos || authority.find('\\') != std::string::npos) return "";
    std::string host = authority;
    const size_t colon = authority.rfind(':');
    if (colon != std::string::npos && authority.find(']', colon) == std::string::npos) {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
        if (port.empty() || port.find_first_not_of("0123456789") != std::string::npos) return "";
    }
    return scheme + "://" + host + ":" + port;
}

bool SameOrigin(const std::string& a, const std::string& b) {
    const std::string x = Origin(a);
    return !x.empty() && x == Origin(b);
}

Response Get(const std::string& url, const std::string& key, long timeout_ms) {
    return Request(url, nullptr, key, timeout_ms);
}

Response GetLarge(const std::string& url, const std::string& key, long timeout_ms, size_t max_bytes, const std::atomic<bool>* cancel) {
    return Request(url, nullptr, key, timeout_ms, max_bytes, cancel);
}

Response PostJson(const std::string& url, const std::string& json, const std::string& key, long timeout_ms) {
    return Request(url, &json, key, timeout_ms);
}

Response PostJsonLarge(const std::string& url, const std::string& json, const std::string& key, long timeout_ms, size_t max_bytes,
                       const std::atomic<bool>* cancel) {
    return Request(url, &json, key, timeout_ms, max_bytes, cancel);
}

Response Delete(const std::string& url, const std::string& key, long timeout_ms) {
    return Request(url, nullptr, key, timeout_ms, kMaxBody, nullptr, "DELETE");
}

} // namespace nxdock::http
