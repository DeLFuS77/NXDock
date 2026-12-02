// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include "catalog.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nxdock {

// Shops of the kind of Tinfoil and Ownfoil (9A): an index of files, plain JSON or packed in a
// "TINFOIL" header with zstd or zlib, opened as another library. An encrypted index is told
// apart and explained: it is encrypted with Tinfoil's key, which only Tinfoil has.
struct ShopConfig {
    std::string name, url, user, pass; // the password is typed on the console and kept on the SD
    std::string pin; // https: the key of the shop's certificate, kept the first time it opens
    std::string away; // an address from outside home: tried when the first one does not answer (7A of 01/12)
    // the key of the certificate of the address away from home: often another one (a proxy with
    // its own certificate), so each address keeps its own
    std::string away_pin;
};

std::vector<ShopConfig> LoadShops(const std::string& path);
bool SaveShops(const std::string& path, const std::vector<ShopConfig>& shops);
const char* ShopsPath(); // sdmc:/config/NXDock/shops.ini

struct ShopFile {
    std::string url, name;
    unsigned long long size = 0;
    unsigned long long title_id = 0;
    unsigned version = 0;
};

// KeyChanged: an https shop answered with another key than the one kept the first time;
// Server: the shop answered with its own reason in place of the index ({"error": "…"})
enum class ShopError { None, Encrypted, NotIndex, Auth, Network, Empty, KeyChanged, Server };

// The bytes of an index to its JSON (unpacking a TINFOIL header); Encrypted or NotIndex.
ShopError UnpackIndex(const std::string& bytes, std::string& json);
// The files of the JSON, with their addresses made whole against `base`, and the directories
// it points to.
std::vector<ShopFile> ParseIndex(const std::string& json, const std::string& base, std::vector<std::string>* directories = nullptr);
// The files as games of a library: the game, its updates and DLC together.
std::vector<Game> ShopGames(const std::vector<ShopFile>& files);
// The user and password of a shop as one key for the install core (a unit separator between).
std::string ShopKey(const ShopConfig& shop);

// The headers of a request for an index (#9). Ownfoil gives its index only to the clients it
// knows, and to anything else its web page or a redirect to its login: NXDock asks as CyberFoil
// does, which gets the plain JSON index (Tinfoil's may come encrypted). Hauth and Uauth go
// empty: over https Ownfoil compares Hauth with the one it keeps, and an empty one is never kept.
// Other shops ignore them.
const std::vector<std::string>& ShopIndexHeaders();
// What an answer to the request for an index means: None for 200, Auth for 401 and 403 and for
// a redirect to a login page, NotIndex for another redirect or 404, KeyChanged for an https
// certificate that is not the one kept, Network for the rest.
ShopError ShopStatusError(long status, const std::string& error, const std::string& location);
// The reason a shop gives in place of an index ({"error": "…"} without "files"), on one line and
// cut to a short text; empty when the JSON is an index.
std::string ShopServerError(const std::string& json);
// A line of shop.log for one request: the address without user, password or query, the code,
// curl's reason, where a redirect points, the files read (-1: not an index) and then the start
// of the answer. Never a password nor a header of the request.
std::string ShopLogLine(const std::string& url, long status, const std::string& error, const std::string& location, long files,
                        const std::string& body);

// Reads a shop on a thread.
class ShopLoader {
public:
    ~ShopLoader();
    void Start(const ShopConfig& shop);
    bool Busy();
    // once, when it ends; `pin` the key of an https shop read the first time (to keep), or empty
    // `message` the shop's own reason, with ShopError::Server
    bool Take(ShopError& error, std::vector<ShopFile>& files, std::string& pin, std::string& message);

private:
    std::thread m_thread;
    std::atomic<bool> m_stop{false}; // closing: a download of an index ends at once
    std::mutex m_mutex;
    bool m_busy = false, m_done = false;
    ShopError m_error = ShopError::None;
    std::string m_pin, m_message;
    std::vector<ShopFile> m_files;
};

} // namespace nxdock
