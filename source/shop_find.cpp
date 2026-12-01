// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "shop_find.hpp"

#include <yyjson.h>

#include <cstdio>
#include <cstring>

#ifdef __SWITCH__
#include <switch.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace nxdock {

bool ParseShopAnswer(const std::string& json, const std::string& from, FoundShop& out) {
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return false;
    yyjson_val* root = yyjson_doc_get_root(doc);
    const char* magic = yyjson_get_str(yyjson_obj_get(root, "magic"));
    yyjson_val* port = yyjson_obj_get(root, "port");
    bool ok = magic && std::strcmp(magic, "OWNFOIL") == 0 && yyjson_is_int(port) && yyjson_get_int(port) > 0 && yyjson_get_int(port) < 65536 &&
              !from.empty();
    if (ok) {
        const auto str = [&](const char* k, size_t max) {
            const char* v = yyjson_get_str(yyjson_obj_get(root, k));
            std::string s = v ? v : "";
            if (s.size() > max) s.resize(max);
            for (auto& c : s) {
                if (c == '\t' || c == '\n' || c == '\r') c = ' ';
            }
            return s;
        };
        out.name = str("name", 48);
        out.version = str("version", 24);
        out.uid = str("uid", 64);
        if (out.name.empty()) out.name = from;
        char url[96];
        std::snprintf(url, sizeof(url), "http://%s:%d/", from.c_str(), int(yyjson_get_int(port)));
        out.url = url;
        yyjson_val* pub = yyjson_obj_get(root, "public");
        out.needs_login = yyjson_is_bool(pub) && !yyjson_get_bool(pub);
    }
    yyjson_doc_free(doc);
    return ok;
}

#ifdef __SWITCH__

ShopFinder::ShopFinder() {
    m_thread = std::thread([this] { Run(); });
}

ShopFinder::~ShopFinder() {
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
}

std::vector<FoundShop> ShopFinder::Found() {
    std::lock_guard lock(m_mutex);
    return m_found;
}

void ShopFinder::Run() {
    const int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        m_done = true;
        return;
    }
    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    timeval tv{0, 250000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    // the broadcast of this network and of every network, as Sphaira asks
    std::vector<in_addr_t> to = {htonl(INADDR_BROADCAST)};
    u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)) && ip && mask) to.push_back((ip & mask) | ~mask);
    const char ask[] = "OWNFOIL_DISCOVER";
    // three rounds, a second apart, listening in between
    for (int round = 0; round < 3 && !m_quit; round++) {
        for (const auto a : to) {
            sockaddr_in dst{};
            dst.sin_family = AF_INET;
            dst.sin_port = htons(8465);
            dst.sin_addr.s_addr = a;
            sendto(sock, ask, sizeof(ask) - 1, 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst));
        }
        for (int wait = 0; wait < 4 && !m_quit; wait++) {
            char buf[4096];
            sockaddr_in src{};
            socklen_t len = sizeof(src);
            const ssize_t n = recvfrom(sock, buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&src), &len);
            if (n <= 0) continue;
            char from[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &src.sin_addr, from, sizeof(from));
            FoundShop f;
            if (!ParseShopAnswer(std::string(buf, size_t(n)), from, f)) continue;
            std::lock_guard lock(m_mutex);
            bool known = false;
            for (const auto& x : m_found) known |= x.url == f.url || (!f.uid.empty() && x.uid == f.uid);
            if (!known) m_found.push_back(f);
        }
    }
    close(sock);
    m_done = true;
}

#endif

} // namespace nxdock
