// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "wake.hpp"

#include <cctype>
#include <cstring>

#ifdef __SWITCH__
#include <switch.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace nxdock::wake {

bool ParseMac(const std::string& text, std::array<unsigned char, 6>& out) {
    if (text.size() != 17) return false;
    const auto hex = [](char c) { return std::isdigit((unsigned char)c) ? c - '0' : std::tolower((unsigned char)c) - 'a' + 10; };
    bool any = false;
    for (size_t i = 0; i < 6; i++) {
        const char a = text[i * 3], b = text[i * 3 + 1];
        if (!std::isxdigit((unsigned char)a) || !std::isxdigit((unsigned char)b)) return false;
        if (i < 5 && text[i * 3 + 2] != ':' && text[i * 3 + 2] != '-') return false;
        out[i] = (unsigned char)(hex(a) * 16 + hex(b));
        any = any || out[i] != 0;
    }
    return any;
}

std::array<unsigned char, 102> MagicPacket(const std::array<unsigned char, 6>& mac) {
    std::array<unsigned char, 102> p{};
    std::memset(p.data(), 0xFF, 6);
    for (size_t i = 0; i < 16; i++) std::memcpy(p.data() + 6 + i * 6, mac.data(), 6);
    return p;
}

bool Send(const std::string& mac) {
    std::array<unsigned char, 6> m{};
    if (!ParseMac(mac, m)) return false;
#ifdef __SWITCH__
    const auto packet = MagicPacket(m);
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    // the broadcast of this network and the general one: some routers pass only one
    u32 targets[2] = {u32(INADDR_BROADCAST), 0};
    u32 ip = 0, mask = 0, gateway = 0, dns1 = 0, dns2 = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&ip, &mask, &gateway, &dns1, &dns2)) && ip && mask) targets[1] = (ip & mask) | ~mask;
    bool sent = false;
    for (int round = 0; round < 3; round++) {
        for (const u32 target : targets) {
            if (!target) continue;
            for (const unsigned short port : {9, 7}) {
                sockaddr_in to{};
                to.sin_family = AF_INET;
                to.sin_port = htons(port);
                to.sin_addr.s_addr = target;
                sent = sendto(fd, packet.data(), packet.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == ssize_t(packet.size()) || sent;
            }
        }
        if (round < 2) svcSleepThread(150'000'000);
    }
    close(fd);
    return sent;
#else
    return true;
#endif
}

} // namespace nxdock::wake
