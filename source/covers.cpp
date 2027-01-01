// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "covers.hpp"

#include <chrono>

#include <sys/stat.h>
#include <cstdio>
#include <algorithm>
#include <functional>
#include "http.hpp"
#include "net.hpp"
#include "perf.hpp"
#include <switch.h>
#include <cstdlib>
#include <memory>
#include <iterator>

// stb_image (public domain / MIT, by Sean Barrett), only for the JPEG and PNG covers the app gives.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
// the NEON paths of stb_image (IDCT and colour conversion) are left out on ARM unless asked for
#define STBI_NEON
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stb_image.h>
#pragma GCC diagnostic pop

namespace nxdock {
namespace {

// threads reading covers kept on the SD card (fast); the others are downloaded by threads of their own,
// so a slow download never holds up the ones already on the card
constexpr int kDiskWorkers = 2;
// frames a cover may be off the screen before its download is dropped (scrolling past it)
constexpr unsigned long kStaleFrames = 45;
// downloads waiting at most: the newest first
constexpr size_t kMaxNet = 24;
constexpr int kUploadsPerFrame = 3;
// covers kept on the GPU at once (288 x 288, ~330 KB each): several screens, so going back finds them. They are slots made once
// and filled again: creating and freeing images while scrolling fast broke the memory pool of nanovg-deko3d
constexpr size_t kMaxImages = 128;
// opened from the Album NXDock has much less memory: half of them (#20)
constexpr size_t kMaxImagesApplet = 64;
// covers waiting to be fetched: scrolling fast through a large library keeps only the newest
constexpr size_t kMaxWanted = 48;
// covers decoded and waiting for the GPU (~330 KB each): the readers of the SD card decode faster
// than the frames upload, so scrolling fast kept piling them up; a screen of them at most (~16 MB),
// past that the oldest go and are asked again if they are still on screen
constexpr size_t kMaxDecoded = 48;
constexpr size_t kMaxDecodedApplet = 24;

bool Applet() {
    static const bool applet = net::IsAppletMode();
    return applet;
}

// A picture is decoded whole before it is scaled: 4 MB for one of 1024 px, 16 MB for one of
// 2048. Opened from the Album, one at a time: five readers decoding at once took up to 80 MB,
// asked for and freed again and again, and cut the little memory there is into pieces (#20).
std::mutex g_decode;
std::unique_lock<std::mutex> DecodeTurn() {
    return Applet() ? std::unique_lock(g_decode) : std::unique_lock<std::mutex>{};
}
// the largest picture decoded (16 MB of pixels): it is drawn at kMaxSide
constexpr int kMaxDecodeSide = 2048;
// every cover is cut to a square (it is drawn as one) and scaled to this side, whatever its size
constexpr int kMaxSide = 288;
// frames a slot must not have been drawn in before it takes another cover: the GPU may still be drawing it
constexpr unsigned long kReuseFrames = 4;
constexpr const char* kCacheDir = "sdmc:/switch/NXDock/covers";

// failed downloads of a cover before it is taken as having none (until NXDock is opened again)
constexpr int kMaxFailures = 6;

// True when the bytes are a picture stb_image can read, of a size it is drawn at.
bool Decodes(const std::vector<unsigned char>& bytes) {
    int w = 0, h = 0, comp = 0;
    return !bytes.empty() && stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &comp) && w > 0 && h > 0 && w <= kMaxDecodeSide &&
           h <= kMaxDecodeSide;
}

// The file a cover is kept in: its address hashed, so any name of the app is a safe file name.
// The cover made small (kThumb a side, each pixel the average of the ones it covers) and blurred
// twice: stretched across the screen it is a soft light of the cover's colours.
std::vector<unsigned char> MakeThumb(const std::vector<unsigned char>& rgba) {
    constexpr int n = Covers::kThumb, block = kMaxSide / n;
    std::vector<unsigned char> small(size_t(n) * n * 4);
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            unsigned sum[4] = {0, 0, 0, 0};
            for (int sy = y * block; sy < (y + 1) * block; sy++) {
                const unsigned char* row = rgba.data() + (size_t(sy) * kMaxSide + size_t(x) * block) * 4;
                for (int sx = 0; sx < block; sx++) {
                    for (int c = 0; c < 4; c++) sum[c] += row[sx * 4 + c];
                }
            }
            for (int c = 0; c < 4; c++) small[(size_t(y) * n + x) * 4 + c] = static_cast<unsigned char>(sum[c] / (block * block));
        }
    }
    std::vector<unsigned char> tmp(small.size());
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < n; y++) {
            for (int x = 0; x < n; x++) {
                unsigned sum[4] = {0, 0, 0, 0};
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        const int sx = std::clamp(x + dx, 0, n - 1), sy = std::clamp(y + dy, 0, n - 1);
                        for (int c = 0; c < 4; c++) sum[c] += small[(size_t(sy) * n + sx) * 4 + c];
                    }
                }
                for (int c = 0; c < 4; c++) tmp[(size_t(y) * n + x) * 4 + c] = static_cast<unsigned char>(sum[c] / 9);
            }
        }
        small.swap(tmp);
    }
    for (size_t i = 3; i < small.size(); i += 4) small[i] = 255; // all of it shows
    return small;
}

std::string CachePath(const std::string& path) {
    char name[64];
    std::snprintf(name, sizeof(name), "%s/%016zx.img", kCacheDir, std::hash<std::string>{}(path));
    return name;
}

bool ReadFile(const std::string& file, std::vector<unsigned char>& bytes) {
    FILE* f = std::fopen(file.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    bool ok = size > 0 && size < 8 * 1024 * 1024;
    if (ok) {
        bytes.resize(size_t(size));
        ok = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();
    }
    std::fclose(f);
    return ok;
}

void WriteFile(const std::string& file, const std::vector<unsigned char>& bytes) {
    const std::string temp = file + ".tmp";
    FILE* f = std::fopen(temp.c_str(), "wb");
    if (!f) return;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (std::fclose(f) == 0 && ok) {
        std::rename(temp.c_str(), file.c_str());
    } else {
        std::remove(temp.c_str());
    }
}

} // namespace

void Covers::Start(const std::string& base_url, const std::string& key) {
    Stop();
    m_url = base_url;
    m_key = key;
    m_stop = false;
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/NXDock", 0777);
    mkdir(kCacheDir, 0777);
    StartWorkers();
}

void Covers::StartWorkers() {
    for (int i = 0; i < kDiskWorkers; i++) m_threads.emplace_back(&Covers::Work, this, -1);
    for (int i = 0; i < kNetWorkers; i++) m_threads.emplace_back(&Covers::Work, this, i);
}

void Covers::Stop() {
    m_stop = true;
    for (auto& cancel : m_net_cancel) cancel = true;
    m_wake.notify_all();
    m_net_wake.notify_all();
    for (auto& t : m_threads) {
        t.join();
    }
    m_threads.clear();
    std::lock_guard lock(m_mutex);
    m_wanted.clear();
    m_net.clear();
    // what was asked and not ready is asked again by the next workers
    for (auto it = m_asked.begin(); it != m_asked.end();) {
        it = m_images.count(*it) ? std::next(it) : m_asked.erase(it);
    }
}

int Covers::Get(const std::string& path) {
    if (path.empty()) {
        return 0;
    }
    std::lock_guard lock(m_mutex);
    m_seen[path] = m_frame;
    const auto it = m_images.find(path);
    if (it != m_images.end()) {
        if (it->second) m_used[path] = m_frame;
        return it->second;
    }
    if (const auto retry = m_retry.find(path); retry != m_retry.end()) {
        // its download failed a moment ago: asked again after a short wait, not every frame
        if (std::chrono::steady_clock::now() < retry->second) return 0;
        m_retry.erase(retry);
    }
    if (m_threads.empty() && path.rfind("ns:", 0) == 0) {
        // the icons of the console need no library: the workers start for them too
        m_stop = false;
        StartWorkers();
    }
    if (!m_asked.count(path) && !m_threads.empty()) {
        m_asked.insert(path);
        // the newest asked first: what is on screen now
        m_wanted.push_front(path);
        while (m_wanted.size() > kMaxWanted) {
            // gone from the screen before it was fetched: asked again if it comes back
            m_asked.erase(m_wanted.back());
            m_wanted.pop_back();
        }
        m_wake.notify_one();
    }
    return 0;
}

int Covers::Peek(const std::string& path) {
    if (path.empty()) return 0;
    std::lock_guard lock(m_mutex);
    const auto it = m_images.find(path);
    if (it == m_images.end() || !it->second) return 0;
    m_used[path] = m_frame;
    return it->second;
}

int Covers::Upload(NVGcontext* vg) {
    {
        std::lock_guard lock(m_mutex);
        m_frame++;
        // the covers seen once and not for a long while (about a minute), and not on the GPU nor
        // asked: forgotten, so the map does not hold every cover of the library for the session
        if (m_frame % 600 == 0) {
            for (auto it = m_seen.begin(); it != m_seen.end();) {
                const bool old = it->second + 3600 < m_frame && !m_images.count(it->first) && !m_asked.count(it->first);
                it = old ? m_seen.erase(it) : std::next(it);
            }
        }
        // downloads of covers scrolled past are dropped
        for (size_t i = 0; i < size_t(kNetWorkers); i++) {
            const std::string& busy = m_net_path[i];
            if (!busy.empty() && m_seen[busy] + kStaleFrames < m_frame) m_net_cancel[i] = true;
        }
    }
    int done = 0;
    for (int i = 0; i < kUploadsPerFrame; i++) {
        Decoded d;
        int slot = 0;
        {
            std::lock_guard lock(m_mutex);
            // covers scrolled past while they waited are not uploaded: asked again if they come back
            while (!m_decoded.empty()) {
                const auto seen = m_seen.find(m_decoded.front().path);
                if (seen != m_seen.end() && seen->second + kStaleFrames >= m_frame) break;
                m_asked.erase(m_decoded.front().path);
                m_decoded.pop_front();
            }
            if (m_decoded.empty()) return done;
            if (!m_free.empty()) {
                slot = m_free.back();
                m_free.pop_back();
            } else if (m_slots.size() < (Applet() ? kMaxImagesApplet : kMaxImages)) {
                slot = -1; // a new slot
            } else {
                // the slot not drawn for longest, if it has not been drawn for a few frames
                auto oldest = m_used.end();
                for (auto it = m_used.begin(); it != m_used.end(); ++it) {
                    if (oldest == m_used.end() || it->second < oldest->second) oldest = it;
                }
                if (oldest == m_used.end() || oldest->second + kReuseFrames > m_frame) return done;
                slot = m_images[oldest->first];
                m_images.erase(oldest->first);
                m_asked.erase(oldest->first);
                m_used.erase(oldest);
            }
            d = std::move(m_decoded.front());
            m_decoded.pop_front();
        }
        if (slot < 0) {
            slot = nvgCreateImageRGBA(vg, kMaxSide, kMaxSide, 0, d.rgba.data());
            if (!slot) {
                // the GPU had no room for it now: asked again when it is on screen again, not
                // left as the placeholder until NXDock is opened again
                std::lock_guard lock(m_mutex);
                m_asked.erase(d.path);
                return done;
            }
            m_slots.push_back(slot);
        } else {
            nvgUpdateImage(vg, slot, d.rgba.data());
        }
        std::lock_guard lock(m_mutex);
        if (const auto old = m_images.find(d.path); old != m_images.end() && old->second && old->second != slot) {
            // decoded twice: the older slot is free again
            m_used.erase(d.path);
            m_free.push_back(old->second);
        }
        m_images[d.path] = slot;
        m_used[d.path] = m_frame;
        done++;
    }
    return done;
}

bool Covers::Missing(const std::string& path) {
    if (path.empty()) return true;
    std::lock_guard lock(m_mutex);
    const auto it = m_images.find(path);
    return it != m_images.end() && it->second == 0;
}

bool Covers::Loading(const std::string& path) {
    if (path.empty()) return false;
    std::lock_guard lock(m_mutex);
    return !m_images.count(path) && !m_threads.empty();
}

void Covers::Free(NVGcontext* vg) {
    // the slots stay, to be filled with the covers of the next library (on leaving, the renderer frees them)
    (void)vg;
    std::lock_guard lock(m_mutex);
    m_images.clear();
    m_asked.clear();
    m_used.clear();
    m_retry.clear();
    m_failures.clear();
    m_seen.clear();
    m_net.clear();
    m_decoded.clear(); // decoded for the library just left
    m_free = m_slots;
}

void Covers::Again() {
    std::lock_guard lock(m_mutex);
    m_retry.clear();
    m_failures.clear();
    for (auto it = m_images.begin(); it != m_images.end();) {
        if (it->second) {
            ++it;
            continue;
        }
        m_asked.erase(it->first);
        it = m_images.erase(it);
    }
}

bool Covers::ReadLocal(const std::string& path, std::vector<unsigned char>& bytes) {
    // the icon a game has on the console (In the console, of the Installed tab)
    if (path.rfind("ns:", 0) == 0) {
        const u64 app = std::strtoull(path.c_str() + 3, nullptr, 16);
        if (!app || R_FAILED(nsInitialize())) return false;
        auto control = std::make_unique<NsApplicationControlData>();
        bool ok = false;
        for (const auto source : {NsApplicationControlSource_CacheOnly, NsApplicationControlSource_Storage}) {
            u64 size = 0;
            if (R_SUCCEEDED(nsGetApplicationControlData(source, app, control.get(), sizeof(*control), &size)) && size > sizeof(control->nacp)) {
                const size_t n = size_t(std::min<u64>(size - sizeof(control->nacp), sizeof(control->icon)));
                bytes.assign(control->icon, control->icon + n);
                ok = true;
                break;
            }
        }
        nsExit();
        return ok;
    }
    return ReadFile(CachePath(path), bytes);
}

bool Covers::Download(const std::string& path, std::vector<unsigned char>& bytes, bool& retry, const std::atomic<bool>* cancel) {
    retry = false;
    // a path of the app: "/…", not "//host" nor "@host", which would take the key elsewhere
    if (path.empty() || path[0] != '/' || path.rfind("//", 0) == 0 || path.find('@') != std::string::npos || path.find('\\') != std::string::npos) {
        return false;
    }
    // the app may first fetch it from the internet and make it small: time enough for that
    const auto r = http::GetLarge(m_url + path, m_key, 30000, 4 * 1024 * 1024, cancel);
    if (r.status != 200 || r.body.empty()) {
        // no answer, a busy or failing app: tried again later. A 404 is often a game without a
        // cover, but also one the app could not fetch from the internet just then: tried again a
        // few times, further apart (Work counts them)
        retry = r.status == 0 || r.status == 429 || r.status >= 500 || r.status == 404;
        return false;
    }
    bytes.assign(r.body.begin(), r.body.end());
    WriteFile(CachePath(path), bytes);
    return true;
}

void Covers::Work(int net) {
    while (true) {
        std::string path;
        {
            std::unique_lock lock(m_mutex);
            auto& line = net < 0 ? m_wanted : m_net;
            auto& wake = net < 0 ? m_wake : m_net_wake;
            while (true) {
                wake.wait(lock, [&] { return m_stop || !line.empty(); });
                if (m_stop) return;
                path = line.front();
                line.pop_front();
                if (m_seen[path] + kStaleFrames >= m_frame) break;
                m_asked.erase(path); // scrolled past before its turn: asked again if it comes back
            }
            if (net >= 0) {
                m_net_path[size_t(net)] = path;
                m_net_cancel[size_t(net)] = false;
            }
        }
        std::vector<unsigned char> bytes;
        Decoded d;
        d.path = path;
        int w = 0, h = 0, comp = 0;
        // a small file may say it is a huge picture: those are left out before decoding
        bool retry = false, dropped = false, found = false;
        if (net < 0) {
            found = ReadLocal(path, bytes);
            if (found && path.rfind("ns:", 0) != 0 && !Decodes(bytes)) {
                // a file on the card that is not a picture (cut, or an answer that was not one):
                // thrown away and fetched again, instead of no cover for ever
                std::remove(CachePath(path).c_str());
                found = false;
            }
            if (!found && path.rfind("ns:", 0) != 0) {
                // not on the card: to the downloads, newest first
                std::lock_guard lock(m_mutex);
                m_net.push_front(path);
                while (m_net.size() > kMaxNet) {
                    m_asked.erase(m_net.back());
                    m_net.pop_back();
                }
                m_net_wake.notify_one();
                continue;
            }
        } else {
            found = Download(path, bytes, retry, &m_net_cancel[size_t(net)]);
            if (found && !Decodes(bytes)) {
                std::remove(CachePath(path).c_str()); // not kept: it would be no cover on every start
                found = false;
            }
            std::lock_guard lock(m_mutex);
            dropped = m_net_cancel[size_t(net)];
            m_net_path[size_t(net)].clear();
        }
#ifdef NXDOCK_PERF
        static const char* kOnCore[] = {"cover decode on core 0", "cover decode on core 1", "cover decode on core 2", "cover decode on core 3"};
        perf::Timer timer(kOnCore[svcGetCurrentProcessorNumber() & 3]);
#endif
        if (found && stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &comp) && w > 0 && h > 0 && w <= kMaxDecodeSide &&
            h <= kMaxDecodeSide) {
            const auto turn = DecodeTurn();
            int channels = 0;
            unsigned char* pixels = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &channels, 4);
            if (pixels) {
                // the centre square (covers are drawn as squares), scaled to kMaxSide: each new pixel is the
                // average of the source pixels it covers
                const int side = std::min(w, h);
                const int ox = (w - side) / 2, oy = (h - side) / 2;
                d.width = d.height = kMaxSide;
                d.rgba.resize(size_t(kMaxSide) * kMaxSide * 4);
                for (int y = 0; y < kMaxSide; y++) {
                    const int y0 = oy + y * side / kMaxSide;
                    const int y1 = std::max(y0 + 1, oy + (y + 1) * side / kMaxSide);
                    for (int x = 0; x < kMaxSide; x++) {
                        const int x0 = ox + x * side / kMaxSide;
                        const int x1 = std::max(x0 + 1, ox + (x + 1) * side / kMaxSide);
                        unsigned sum[4] = {0, 0, 0, 0};
                        for (int sy = y0; sy < y1; sy++) {
                            const unsigned char* row = pixels + (size_t(sy) * w + size_t(x0)) * 4;
                            for (int sx = 0; sx < x1 - x0; sx++) {
                                for (int c = 0; c < 4; c++) sum[c] += row[sx * 4 + c];
                            }
                        }
                        const unsigned n = unsigned((y1 - y0) * (x1 - x0));
                        unsigned char* out = d.rgba.data() + (size_t(y) * kMaxSide + x) * 4;
                        for (int c = 0; c < 4; c++) out[c] = static_cast<unsigned char>(sum[c] / n);
                    }
                }
                stbi_image_free(pixels);
            }
        }
        // made here, outside the lock: the drawing thread never waits for it
        std::vector<unsigned char> thumb;
        if (!d.rgba.empty()) thumb = MakeThumb(d.rgba);
        std::lock_guard lock(m_mutex);
        if (d.rgba.empty() && dropped) {
            // left the screen while downloading: asked again at once if it comes back
            m_asked.erase(path);
        } else if (d.rgba.empty() && retry && ++m_failures[path] <= kMaxFailures) {
            // the download failed (often while scrolling fast): asked again when it is on screen
            // again, a little later each time
            m_asked.erase(path);
            const int n = m_failures[path];
            m_retry[path] = std::chrono::steady_clock::now() + std::chrono::seconds(n <= 2 ? 2 : n <= 4 ? 15 : 60);
        } else if (d.rgba.empty()) {
            // no cover: remembered as none, the placeholder stays
            m_images[path] = 0;
        } else {
            // the small soft picture of it, for the light behind the game in focus (1A)
            if (!m_thumbs.count(path)) {
                m_thumbs[path] = std::move(thumb);
                m_thumb_order.push_back(path);
                while (m_thumb_order.size() > kMaxThumbs) {
                    m_thumbs.erase(m_thumb_order.front());
                    m_thumb_order.pop_front();
                }
            }
            m_decoded.push_back(std::move(d));
            while (m_decoded.size() > (Applet() ? kMaxDecodedApplet : kMaxDecoded)) {
                m_asked.erase(m_decoded.front().path);
                m_decoded.pop_front();
            }
        }
    }
}

bool Covers::Thumb(const std::string& path, unsigned char* out) {
    if (path.empty()) return false;
    std::lock_guard lock(m_mutex);
    const auto it = m_thumbs.find(path);
    if (it == m_thumbs.end()) return false;
    std::copy(it->second.begin(), it->second.end(), out);
    return true;
}


bool DecodePicture(const std::string& path, int max_w, int max_h, std::vector<unsigned char>& rgba, int& w, int& h, int& src_w, int& src_h) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    // a picture of more than 64 MB is not one to show here; the file is read in one go, into a
    // buffer of its size (not one that grows by doubling)
    std::vector<unsigned char> bytes;
    long size = -1;
    if (std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
    if (size <= 0 || size > long(64u << 20) || std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f);
        return false;
    }
    bytes.resize(size_t(size));
    const bool read = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();
    std::fclose(f);
    int iw = 0, ih = 0, comp = 0;
    if (!read || !stbi_info_from_memory(bytes.data(), int(bytes.size()), &iw, &ih, &comp)) return false;
    // at most 24 million pixels (96 MB once decoded, a photo of a phone): one of 16384 x 16384 took
    // 1 GB with the buffers of the decoder, more than NXDock has as an applet
    if (iw <= 0 || ih <= 0 || iw > 16384 || ih > 16384 || (long long)iw * ih > 24ll * 1000 * 1000) return false;
    const auto turn = DecodeTurn(); // after the covers being decoded, as an applet
    int channels = 0;
    unsigned char* pixels = stbi_load_from_memory(bytes.data(), int(bytes.size()), &iw, &ih, &channels, 4);
    if (!pixels) return false;
    src_w = iw;
    src_h = ih;
    // scaled down to fit, each new pixel the average of the ones it covers
    const double k = std::min({1.0, double(max_w) / iw, double(max_h) / ih});
    w = std::max(1, int(iw * k));
    h = std::max(1, int(ih * k));
    rgba.assign(size_t(w) * size_t(h) * 4, 0);
    for (int y = 0; y < h; y++) {
        const int y0 = int(y / k), y1 = std::max(y0 + 1, std::min(ih, int((y + 1) / k)));
        for (int x = 0; x < w; x++) {
            const int x0 = int(x / k), x1 = std::max(x0 + 1, std::min(iw, int((x + 1) / k)));
            unsigned sum[4] = {0, 0, 0, 0}, count = 0;
            for (int sy = y0; sy < y1; sy += std::max(1, (y1 - y0) / 4)) {
                for (int sx = x0; sx < x1; sx += std::max(1, (x1 - x0) / 4)) {
                    const unsigned char* p = pixels + (size_t(sy) * size_t(iw) + size_t(sx)) * 4;
                    for (int c = 0; c < 4; c++) sum[c] += p[c];
                    count++;
                }
            }
            unsigned char* o = rgba.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
            for (int c = 0; c < 4; c++) o[c] = (unsigned char)(sum[c] / std::max(1u, count));
        }
    }
    stbi_image_free(pixels);
    return true;
}

} // namespace nxdock
