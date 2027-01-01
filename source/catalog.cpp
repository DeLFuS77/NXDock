// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "catalog.hpp"

#ifdef __SWITCH__
#include <switch.h>
#include "errors.hpp"
#include "perf.hpp"
#include "i18n_more.hpp"
#include "log.hpp"
#include "space.hpp"
#endif

#include <yyjson.h>
#include <algorithm>
#include <utility>
#include <cstring>
#include <sys/stat.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "http.hpp"
#include "i18n.hpp"

namespace nxdock {
namespace {

u64 ParseTitleId(const char* hex) {
    return hex ? std::strtoull(hex, nullptr, 16) : 0;
}

std::string Str(yyjson_val* obj, const char* key) {
    const char* s = yyjson_get_str(yyjson_obj_get(obj, key));
    return s ? s : "";
}

// A name for a game the app sends without one (only its update or DLC, a title titledb does not
// know): the name of its DLC, or of its file without the tags [ID][vN] and the extension; with
// nothing else, its title ID. Without it the cover showed only a "?".
std::string NameFromFiles(const std::vector<CatalogFile>& files, u64 title_id) {
    const auto trim = [](std::string s) {
        const auto a = s.find_first_not_of(" 	._-");
        const auto b = s.find_last_not_of(" 	._-");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    for (const auto& f : files) {
        if (const std::string d = trim(f.dlc_name); !d.empty()) return d;
    }
    for (const auto& f : files) {
        std::string n = f.name;
        if (const auto dot = n.rfind('.'); dot != std::string::npos && n.size() - dot <= 5) n.erase(dot);
        std::string out;
        int depth = 0;
        for (const char c : n) {
            if (c == '[') depth++;
            else if (c == ']' && depth > 0) depth--;
            else if (depth == 0) out += c;
        }
        if (const std::string t = trim(out); !t.empty()) return t;
    }
    if (!title_id) return "";
    char id[20];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(title_id));
    return id;
}

// The application a title belongs to: its updates end in 800, its DLC are one block above.
u64 ApplicationOf(u64 title_id, CatalogFile::Kind kind) {
    switch (kind) {
        case CatalogFile::Kind::Update: return title_id & ~0x800ull;
        case CatalogFile::Kind::Dlc: return (title_id - 0x1000) & ~0xFFFull;
        default: return title_id;
    }
}


#ifdef __SWITCH__
// The version of its game a DLC asks for: in its extended header, after the header of 8 bytes and
// the ID of its game (0: unknown or any).
u32 DlcRequired(NcmContentMetaDatabase* db, const NcmContentMetaKey& key) {
    u8 meta[0x40] = {};
    u64 size = 0;
    if (R_FAILED(ncmContentMetaDatabaseGet(db, &key, &size, meta, sizeof(meta))) || size < 20) return 0;
    u32 v = 0;
    std::memcpy(&v, meta + 16, sizeof(v));
    return v;
}
#endif

} // namespace

const CatalogFile* Game::Base() const {
    for (const auto& f : files) {
        if (f.kind == CatalogFile::Kind::Game) return &f;
    }
    return nullptr;
}

const CatalogFile* Game::NewestUpdate() const {
    const CatalogFile* newest = nullptr;
    for (const auto& f : files) {
        if (f.kind == CatalogFile::Kind::Update && (!newest || f.version > newest->version)) newest = &f;
    }
    return newest;
}

std::vector<const CatalogFile*> Game::Dlc() const {
    std::vector<const CatalogFile*> out;
    for (const auto& f : files) {
        if (f.kind == CatalogFile::Kind::Dlc) out.push_back(&f);
    }
    return out;
}

size_t Game::DlcCount() const {
    size_t n = 0;
    for (const auto& f : files) n += f.kind == CatalogFile::Kind::Dlc;
    return n;
}

bool Game::UpdateAvailable() const {
    const CatalogFile* update = NewestUpdate();
    return installed.base && update && update->version > installed.Version();
}

bool Game::MissingDlc() const {
    if (!installed.base) return false;
    for (const auto& f : files) {
        if (f.kind == CatalogFile::Kind::Dlc && !installed.dlc.count(f.title_id)) return true;
    }
    return false;
}

u64 Game::SizeOfAll() const {
    u64 total = 0;
    const auto* b = Base();
    if (b) total += b->size;
    // a game that holds its update (merged, optimized) takes no other unless it is newer
    if (const auto* u = NewestUpdate(); u && (!b || u->version > b->version)) total += u->size;
    for (const auto& f : files) {
        if (f.kind == CatalogFile::Kind::Dlc) total += f.size;
    }
    return total;
}

std::vector<char> PicksOf(const Game& g, int pick) {
    std::vector<char> picks(g.files.size(), 0);
    const CatalogFile* newest = g.NewestUpdate();
    // the version it will have with the game marked: above 0, its update comes inside it
    u32 version = g.installed.Version();
    if (const auto* base = g.Base(); base && !g.installed.base) version = std::max(version, base->version);
    for (size_t i = 0; i < g.files.size(); i++) {
        const CatalogFile& f = g.files[i];
        switch (f.kind) {
            case CatalogFile::Kind::Game: picks[i] = !g.installed.base; break;
            case CatalogFile::Kind::Update: picks[i] = pick != 1 && &f == newest && f.version > version; break;
            case CatalogFile::Kind::Dlc: picks[i] = pick == 0 && !g.installed.dlc.count(f.title_id); break;
        }
    }
    return picks;
}

bool ParseCatalog(const std::string& json, std::vector<Game>& out, bool* names_later, std::string* wake) {
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) {
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (names_later) {
        // "language": "" — the library is still reading the names of the language asked (#16)
        const char* lang = yyjson_get_str(yyjson_obj_get(root, "language"));
        *names_later = lang && !*lang;
    }
    if (wake) {
        // the MAC address of the computer of the app, to wake it; an older app, or one in a
        // container, says none
        const char* mac = yyjson_get_str(yyjson_obj_get(root, "wake"));
        *wake = mac && std::strlen(mac) == 17 ? mac : "";
    }
    yyjson_val* games = yyjson_obj_get(root, "games");
    if (!yyjson_is_arr(games)) {
        yyjson_doc_free(doc);
        return false;
    }
    out.clear();
    size_t i, max;
    yyjson_val* g;
    yyjson_arr_foreach(games, i, max, g) {
        Game game;
        game.key = Str(g, "key");
        game.name = Str(g, "name");
        game.cover = Str(g, "cover");
        game.added = (long long)yyjson_get_uint(yyjson_obj_get(g, "added"));
        game.title_id = ParseTitleId(yyjson_get_str(yyjson_obj_get(g, "titleId")));
        size_t j, jmax;
        yyjson_val* f;
        yyjson_arr_foreach(yyjson_obj_get(g, "files"), j, jmax, f) {
            CatalogFile file;
            file.id = Str(f, "id");
            file.name = Str(f, "name");
            file.dlc_name = Str(f, "dlcName");
            file.format = Str(f, "format");
            file.storage = Str(f, "storage");
            file.url = Str(f, "url");
            const std::string kind = Str(f, "kind");
            file.kind = kind == "update" ? CatalogFile::Kind::Update : kind == "dlc" ? CatalogFile::Kind::Dlc : CatalogFile::Kind::Game;
            file.title_id = ParseTitleId(yyjson_get_str(yyjson_obj_get(f, "titleId")));
            file.version = u32(yyjson_get_uint(yyjson_obj_get(f, "version")));
            file.size = yyjson_get_uint(yyjson_obj_get(f, "size"));
            file.required_system = u32(yyjson_get_uint(yyjson_obj_get(f, "requiredSystem")));
            if (!file.id.empty() && !file.url.empty()) {
                game.files.push_back(std::move(file));
            }
        }
        if (game.title_id == 0) {
            // a game whose base is not in the library: its application from an update or a DLC
            for (const auto& file : game.files) {
                if (file.title_id) {
                    game.title_id = ApplicationOf(file.title_id, file.kind);
                    break;
                }
            }
        }
        if (game.name.find_first_not_of(" 	") == std::string::npos) game.name = NameFromFiles(game.files, game.title_id);
        if (!game.files.empty()) {
            out.push_back(std::move(game));
        }
    }
    yyjson_doc_free(doc);
    return true;
}

bool ParsePush(const std::string& json, std::vector<PushItem>& out) {
    out.clear();
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) {
        return false;
    }
    yyjson_val* items = yyjson_obj_get(yyjson_doc_get_root(doc), "items");
    if (!yyjson_is_arr(items)) {
        yyjson_doc_free(doc);
        return false;
    }
    size_t i, max;
    yyjson_val* v;
    yyjson_arr_foreach(items, i, max, v) {
        PushItem p;
        p.id = Str(v, "id");
        p.file_id = Str(v, "fileId");
        p.url = Str(v, "url");
        p.game = Str(v, "game");
        p.kind = Str(v, "kind");
        p.format = Str(v, "format");
        p.name = Str(v, "name");
        p.from = Str(v, "from");
        p.title_id = ParseTitleId(yyjson_get_str(yyjson_obj_get(v, "titleId")));
        p.version = u32(yyjson_get_uint(yyjson_obj_get(v, "version")));
        p.size = yyjson_get_uint(yyjson_obj_get(v, "size"));
        p.asked = yyjson_get_bool(yyjson_obj_get(v, "asked"));
        const std::string action = Str(v, "action");
        if (!action.empty()) p.action = action;
        if (p.id.empty()) continue;
        if (p.Remove()) {
            // a game to remove: its application, also when an update or a DLC of it is named
            if (!p.title_id) continue;
            const u64 low = p.title_id & 0xFFF;
            p.title_id = ApplicationOf(p.title_id, low == 0 ? CatalogFile::Kind::Game : low == 0x800 ? CatalogFile::Kind::Update : CatalogFile::Kind::Dlc);
            out.push_back(std::move(p));
        } else if (p.action == "verify-all" || p.action == "verify-stop" || p.action == "prepare") {
            out.push_back(std::move(p)); // check every game and stop it (P5), get this console ready (P3) of 01/12
        } else if (p.action == "repair") {
            if (p.title_id) out.push_back(std::move(p));
        } else if (p.action == "install" && p.url.size() > 1 && p.url[0] == '/' && p.url[1] != '/') {
            // only a file of the app: a path on it, never another address
            out.push_back(std::move(p));
        }
    }
    yyjson_doc_free(doc);
    return true;
}

std::string PushAnswerJson(const std::string& id, bool accepted, const std::string& result) {
    std::string out = "{\"id\":" + http::JsonQuote(id) + ",\"accepted\":" + (accepted ? "true" : "false");
    if (!result.empty()) out += ",\"result\":" + http::JsonQuote(result);
    return out + "}";
}

std::string InventoryJson(const std::vector<InstalledContent>& items, const ConsoleFacts* console, const std::vector<PlayEntry>* play) {
    std::string out = "{\"items\":[";
    char entry[200];
    for (size_t i = 0; i < items.size(); i++) {
        const auto& c = items[i];
        const char* type = c.type == 0x81 ? "update" : c.type == 0x82 ? "dlc" : "game";
        std::snprintf(entry, sizeof(entry), "%s{\"titleId\":\"%016llX\",\"type\":\"%s\",\"version\":%u,\"storage\":\"%s\"}",
                      i ? "," : "", (unsigned long long)c.title_id, type, c.version, c.nand ? "nand" : "sd");
        out += entry;
    }
    out += "]";
    if (console) {
        // sizes in bytes; one not read goes as 0
        const auto bytes = [](long long v) { return v > 0 ? v : 0ll; };
        out += ",\"console\":{\"firmware\":" + http::JsonQuote(console->firmware) + ",\"atmosphere\":" + http::JsonQuote(console->atmosphere);
        std::snprintf(entry, sizeof(entry), ",\"emummc\":%s,\"sdFree\":%lld,\"sdTotal\":%lld,\"nandFree\":%lld,\"nandTotal\":%lld",
                      console->emummc == 1 ? "true" : "false", bytes(console->sd_free), bytes(console->sd_total), bytes(console->nand_free),
                      bytes(console->nand_total));
        out += entry;
        out += ",\"sigpatches\":" + http::JsonQuote(console->sigpatches) + "}";
    }
    if (play) {
        out += ",\"play\":[";
        for (size_t i = 0; i < play->size(); i++) {
            const auto& p = (*play)[i];
            std::snprintf(entry, sizeof(entry), "%s{\"titleId\":\"%016llX\",\"minutes\":%lld,\"launches\":%lld,\"lastPlayed\":%lld}", i ? "," : "",
                          (unsigned long long)p.title_id, std::max(0ll, p.minutes), std::max(0ll, p.launches), std::max(0ll, p.last_played));
            out += entry;
        }
        out += "]";
    }
    return out + "}";
}

#ifdef __SWITCH__
// What the console has, by application. A record of ns is not enough: ns keeps the record and
// its metas of an archived game, or of one whose contents were removed, so a content counts only
// when the meta database of its storage (SD card or internal memory) holds it.
std::map<u64, InstalledState> ReadInstalled(std::vector<InstalledContent>* list) {
    std::map<u64, InstalledState> installed;
    if (R_FAILED(nsInitialize())) {
        return installed;
    }
    const bool ncm = R_SUCCEEDED(ncmInitialize());
    NcmContentMetaDatabase sd_db{}, nand_db{};
    const bool sd_open = ncm && R_SUCCEEDED(ncmOpenContentMetaDatabase(&sd_db, NcmStorageId_SdCard));
    const bool nand_open = ncm && R_SUCCEEDED(ncmOpenContentMetaDatabase(&nand_db, NcmStorageId_BuiltInUser));
    // the contents themselves: another tool may remove them and leave their meta behind
    NcmContentStorage sd_cs{}, nand_cs{};
    const bool sd_cs_open = sd_open && R_SUCCEEDED(ncmOpenContentStorage(&sd_cs, NcmStorageId_SdCard));
    const bool nand_cs_open = nand_open && R_SUCCEEDED(ncmOpenContentStorage(&nand_cs, NcmStorageId_BuiltInUser));
    const auto present = [&](const NsApplicationContentMetaStatus& m) {
        NcmContentMetaDatabase* db = nullptr;
        if (m.storageID == NcmStorageId_SdCard && sd_open) db = &sd_db;
        if (m.storageID == NcmStorageId_BuiltInUser && nand_open) db = &nand_db;
        if (!sd_open && !nand_open) {
            // ncm did not answer: fall back to what ns says
            return m.storageID == NcmStorageId_SdCard || m.storageID == NcmStorageId_BuiltInUser;
        }
        if (!db) {
            return false; // no storage (archived), a game card, or a database that did not open
        }
        NcmContentMetaKey key{};
        key.id = m.application_id;
        key.version = m.version;
        key.type = m.meta_type;
        key.install_type = NcmContentInstallType_Full;
        bool has = false;
        if (R_FAILED(ncmContentMetaDatabaseHas(db, &has, &key)) || !has) return false;
        // a meta whose program (or data, for a DLC) is gone from the storage is not installed
        NcmContentStorage* cs = db == &sd_db ? (sd_cs_open ? &sd_cs : nullptr) : (nand_cs_open ? &nand_cs : nullptr);
        if (!cs) return true;
        NcmContentId id{};
        const NcmContentType type = m.meta_type == NcmContentMetaType_AddOnContent ? NcmContentType_Data : NcmContentType_Program;
        if (R_FAILED(ncmContentMetaDatabaseGetContentIdByType(db, &id, &key, type))) return true; // not told: as it was
        bool there = false;
        return R_FAILED(ncmContentStorageHas(cs, &there, &id)) || there;
    };
    std::vector<NsApplicationRecord> records(64);
    s32 offset = 0;
    while (true) {
        s32 count = 0;
        if (R_FAILED(nsListApplicationRecord(records.data(), s32(records.size()), offset, &count)) || count <= 0) {
            break;
        }
        for (s32 i = 0; i < count; i++) {
            const u64 app = records[i].application_id;
            InstalledState state;
            // a game with its update and many DLC takes more than one page: only the first was read, and
            // the Library called the rest missing (#25)
            NsApplicationContentMetaStatus page[32];
            const auto ask = [app](int from, NsApplicationContentMetaStatus* to, int room, int* given) {
                return R_SUCCEEDED(nsListApplicationContentMetaStatus(app, from, to, room, given));
            };
            EachOfPages(page, ask, [&](const NsApplicationContentMetaStatus& meta) {
                if (!present(meta)) {
                    return;
                }
                if (list && (meta.meta_type == NcmContentMetaType_Application || meta.meta_type == NcmContentMetaType_Patch ||
                             meta.meta_type == NcmContentMetaType_AddOnContent)) {
                    list->push_back({meta.application_id, meta.meta_type, meta.version,
                                     meta.storageID == NcmStorageId_BuiltInUser});
                }
                switch (meta.meta_type) {
                    case NcmContentMetaType_Application:
                        state.base = true;
                        state.version = std::max(state.version, meta.version);
                        state.base_nand = meta.storageID == NcmStorageId_BuiltInUser;
                        break;
                    case NcmContentMetaType_Patch: state.patch = std::max(state.patch, meta.version); break;
                    case NcmContentMetaType_AddOnContent: {
                        state.dlc.insert(meta.application_id);
                        NcmContentMetaDatabase* db = meta.storageID == NcmStorageId_SdCard && sd_open          ? &sd_db
                                                     : meta.storageID == NcmStorageId_BuiltInUser && nand_open ? &nand_db
                                                                                                               : nullptr;
                        if (db) {
                            NcmContentMetaKey key{};
                            key.id = meta.application_id;
                            key.version = meta.version;
                            key.type = meta.meta_type;
                            key.install_type = NcmContentInstallType_Full;
                            state.dlc_needs = std::max(state.dlc_needs, DlcRequired(db, key));
                        }
                        break;
                    }
                    default: break;
                }
            });
            if (state.base || state.patch || !state.dlc.empty()) {
                installed[app] = state;
            }
        }
        offset += count;
        if (count < s32(records.size())) {
            break;
        }
    }
    if (sd_cs_open) ncmContentStorageClose(&sd_cs);
    if (nand_cs_open) ncmContentStorageClose(&nand_cs);
    if (sd_open) ncmContentMetaDatabaseClose(&sd_db);
    if (nand_open) ncmContentMetaDatabaseClose(&nand_db);
    if (ncm) ncmExit();
    nsExit();
    return installed;
}

u32 DlcNeedsOnConsole(u64 app, u32* have) {
    u32 needs = 0, game = 0;
    if (R_FAILED(ncmInitialize())) return 0;
    for (const auto storage : {NcmStorageId_SdCard, NcmStorageId_BuiltInUser}) {
        NcmContentMetaDatabase db{};
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, storage))) continue;
        // the game, its update (…800) and its DLC (…1000 to …1FFF); a second read when more are there
        std::vector<NcmContentMetaKey> keys(32);
        s32 total = 0, written = 0;
        Result rc = ncmContentMetaDatabaseList(&db, &total, &written, keys.data(), s32(keys.size()), NcmContentMetaType_Unknown, 0, app,
                                               app + 0x1FFF, NcmContentInstallType_Full);
        if (R_SUCCEEDED(rc) && total > s32(keys.size())) {
            keys.resize(size_t(total));
            rc = ncmContentMetaDatabaseList(&db, &total, &written, keys.data(), s32(keys.size()), NcmContentMetaType_Unknown, 0, app,
                                            app + 0x1FFF, NcmContentInstallType_Full);
        }
        for (s32 i = 0; R_SUCCEEDED(rc) && i < written && i < s32(keys.size()); i++) {
            const auto& k = keys[size_t(i)];
            if (k.id < app || k.id > app + 0x1FFF) continue; // ncm does not filter by ID on every firmware
            if (k.type == NcmContentMetaType_Application || k.type == NcmContentMetaType_Patch) game = std::max(game, k.version);
            if (k.type == NcmContentMetaType_AddOnContent) needs = std::max(needs, DlcRequired(&db, k));
        }
        ncmContentMetaDatabaseClose(&db);
    }
    ncmExit();
    if (have) *have = game;
    return needs;
}

int LowerDlcRequired(u64 app, u64 only) {
    u32 game = 0;
    DlcNeedsOnConsole(app, &game);
    if (R_FAILED(ncmInitialize())) return 0;
    int written = 0;
    for (const auto storage : {NcmStorageId_SdCard, NcmStorageId_BuiltInUser}) {
        NcmContentMetaDatabase db{};
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, storage))) continue;
        std::vector<NcmContentMetaKey> keys(32);
        s32 total = 0, listed = 0;
        Result rc = ncmContentMetaDatabaseList(&db, &total, &listed, keys.data(), s32(keys.size()), NcmContentMetaType_AddOnContent, 0,
                                               app + 0x1000, app + 0x1FFF, NcmContentInstallType_Full);
        if (R_SUCCEEDED(rc) && total > s32(keys.size())) {
            keys.resize(size_t(total));
            rc = ncmContentMetaDatabaseList(&db, &total, &listed, keys.data(), s32(keys.size()), NcmContentMetaType_AddOnContent, 0,
                                            app + 0x1000, app + 0x1FFF, NcmContentInstallType_Full);
        }
        bool changed = false;
        for (s32 i = 0; R_SUCCEEDED(rc) && i < listed && i < s32(keys.size()); i++) {
            const auto& k = keys[size_t(i)];
            if (k.type != NcmContentMetaType_AddOnContent || k.id < app + 0x1000 || k.id > app + 0x1FFF || (only && k.id != only)) continue;
            // the record: its header of 8 bytes, then its extended header, whose version of the game is
            // after the ID of the game
            std::vector<u8> meta(0x1000);
            u64 size = 0;
            if (R_FAILED(ncmContentMetaDatabaseGet(&db, &k, &size, meta.data(), meta.size())) || size < 20 || size > meta.size()) continue;
            u32 needs = 0;
            std::memcpy(&needs, meta.data() + 16, sizeof(needs));
            if (needs <= game) continue;
            std::memcpy(meta.data() + 16, &game, sizeof(game));
            const Result set = ncmContentMetaDatabaseSet(&db, &k, meta.data(), size);
            log_write("[NXDock] DLC %016lX asked for version %u of its game, the console has %u: recorded as %u: 0x%X\n", k.id, needs, game,
                      game, set);
            if (R_SUCCEEDED(set)) {
                changed = true;
                written++;
            }
        }
        if (changed) ncmContentMetaDatabaseCommit(&db);
        ncmContentMetaDatabaseClose(&db);
    }
    ncmExit();
    return written;
}

bool UpdateRequested(u64 app) {
    if (!hosversionAtLeast(2, 0, 0) || R_FAILED(nsInitialize())) return false;
    bool requested = false;
    u32 version = 0;
    if (R_FAILED(nsIsApplicationUpdateRequested(app, &requested, &version))) requested = false;
    nsExit();
    return requested;
}

int WithdrawUpdateRequests(const std::set<u64>& apps) {
    if (apps.empty() || !hosversionAtLeast(2, 0, 0) || R_FAILED(nsInitialize())) return 0;
    int taken = 0;
    for (const u64 app : apps) {
        bool requested = false;
        u32 version = 0;
        if (R_FAILED(nsIsApplicationUpdateRequested(app, &requested, &version)) || !requested) continue;
        const Result rc = nsWithdrawApplicationUpdateRequest(app);
        log_write("[NXDock] the request of an update (version %u) for %016lX taken back: 0x%X\n", version, app, rc);
        if (R_SUCCEEDED(rc)) taken++;
    }
    nsExit();
    return taken;
}

std::string ReadInventory(const SystemInfo& sys) {
    std::vector<InstalledContent> list;
    ReadInstalled(&list);
    const ConsoleFacts facts = ReadConsoleFacts(sys);
    // the play time of every game installed, once each
    std::vector<unsigned long long> apps;
    for (const auto& c : list) {
        if (c.type == NcmContentMetaType_Application && std::find(apps.begin(), apps.end(), c.title_id) == apps.end()) apps.push_back(c.title_id);
    }
    const auto stats = ReadPlayStats(apps);
    std::vector<PlayEntry> play;
    for (const auto app : apps) {
        PlayEntry e;
        e.title_id = app;
        const auto it = stats.find(app);
        if (it != stats.end()) {
            e.minutes = it->second.play_minutes;
            e.launches = it->second.launches;
            e.last_played = it->second.last_played;
        }
        play.push_back(e);
    }
    return InventoryJson(list, &facts, &play);
}
#endif

#ifdef __SWITCH__
namespace {

// The last catalog of the library, kept on the SD card: shown at once the next time, while the
// library gives the new one. The first line is the address it came from.
constexpr const char* kCatalogCache = "sdmc:/switch/NXDock/catalog-cache.json";
// a catalog of 10 000 games is some 15 MB: 64 MB is room to spare, and its copies while it is read
// (the answer, the tree of yyjson, the list) still fit beside an install as an applet
constexpr size_t kCatalogMax = 64u * 1024 * 1024;

bool ReadCatalogCache(const std::string& url, std::string& body) {
    FILE* f = std::fopen(kCatalogCache, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    bool ok = size > 0 && size_t(size) < kCatalogMax;
    std::string all;
    if (ok) {
        all.resize(size_t(size));
        ok = std::fread(all.data(), 1, all.size(), f) == all.size();
    }
    std::fclose(f);
    const size_t nl = all.find('\n');
    if (!ok || nl == std::string::npos || all.compare(0, nl, url) != 0) return false;
    all.erase(0, nl + 1); // in place: a copy would take as much again
    body = std::move(all);
    return true;
}

void WriteCatalogCache(const std::string& url, const std::string& body) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/NXDock", 0777);
    const std::string temp = std::string(kCatalogCache) + ".tmp";
    FILE* f = std::fopen(temp.c_str(), "wb");
    if (!f) return;
    bool ok = std::fwrite(url.data(), 1, url.size(), f) == url.size() && std::fputc('\n', f) != EOF &&
              std::fwrite(body.data(), 1, body.size(), f) == body.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
        std::remove(kCatalogCache);
        std::rename(temp.c_str(), kCatalogCache);
    } else {
        std::remove(temp.c_str());
    }
}

// An error of the library as the card shows it (1A): what happened, what to do, the code small.
std::string LibraryError(long status, const std::string& detail) {
    const More& m = TrM();
    ErrorText e;
    if (status == 401) {
        e = {m.le_key_t, m.le_key_w, m.le_key_d, "HTTP 401"};
    } else if (status == 404) {
        e = {m.le_off_t, m.le_off_w, m.le_off_d, "HTTP 404"};
    } else if (status == -2) {
        e = {m.le_stop_t, m.le_stop_w, m.le_stop_d, ""};
    } else if (status <= 0) {
        e = {m.le_reach_t, m.le_reach_w, m.le_reach_d, detail};
    } else {
        e = {m.le_server_t, m.le_server_w, m.le_server_d, "HTTP " + std::to_string(status)};
    }
    if (!e.code.empty()) log_write("[NXDock] library: %s\n", e.code.c_str());
    return PackError(e);
}

} // namespace

Catalog::~Catalog() {
    Stop();
}

void Catalog::Stop() {
    m_cancel = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void Catalog::Load(const std::string& url, const std::string& key) {
    if (m_state == State::Loading) {
        return;
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_cancel = false;
    m_preparing = false;
    m_names_later = false;
    m_unreachable = false;
    m_state = State::Loading;
    // the names and covers in the language of NXDock (#16); an older library ignores it
    m_thread = std::thread(&Catalog::Run, this, url, key, std::string(LanguageCode(CurrentLanguage())), m_relanguage && m_version > 0);
}

bool Catalog::Relanguage(const std::string& url, const std::string& key) {
    if (m_state == State::Loading) return false; // asked again when it ends
    // the games on screen stay until the new ones come; the copy on the SD card is replaced only
    // by them, so a failure keeps everything as it was
    m_relanguage = true;
    Load(url, key);
    m_relanguage = false;
    return true;
}

std::string Catalog::Error() {
    std::lock_guard lock(m_mutex);
    return m_error;
}

bool Catalog::TakeGames(std::vector<Game>& out) {
    std::lock_guard lock(m_mutex);
    if (!m_games_new) return false;
    m_games_new = false;
    out = std::move(m_games);
    m_games = {};
    return true;
}

std::map<u64, InstalledState> Catalog::TakeInstalled() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_installed, {});
}

void Catalog::Publish(std::vector<Game> games) {
    auto installed = ReadInstalled();
    for (auto& game : games) {
        const auto it = installed.find(game.title_id);
        if (it != installed.end()) {
            game.installed = it->second;
        }
    }
    {
        std::lock_guard lock(m_mutex);
        m_games = std::move(games);
        m_games_new = true;
        m_installed = std::move(installed);
    }
    m_version++;
}

void Catalog::Run(std::string url, std::string key, std::string lang, bool again) {
    // 1. the list kept on the SD card, at once; not when the games are on screen already (asked
    // again in another language), it would only be read and shown again
    bool shown = again;
    // the list of the SD card, to know when the library answers the very same: its size, 0 for none
    size_t kept_size = 0, kept_hash = 0;
    bool kept_later = false;
    std::string kept_mac;
    if (!again) {
        std::string cached;
        std::vector<Game> games;
        bool ok;
        {
            perf::Timer timer("catalog: read+parse the SD copy");
            ok = ReadCatalogCache(url, cached) && ParseCatalog(cached, games, &kept_later, &kept_mac) && !games.empty();
        }
        if (ok) {
            kept_size = cached.size();
            kept_hash = std::hash<std::string>{}(cached);
            std::string().swap(cached);
            perf::Timer timer("catalog: publish (with installed)");
            Publish(std::move(games));
            shown = true;
            m_stale = true;
        }
    }
    const auto fail = [&](std::string error) {
        m_preparing = false;
        {
            std::lock_guard lock(m_mutex);
            m_error = std::move(error);
        }
        // with the kept list on screen, it stays usable; the error only tells it is not new
        if (shown) m_stale = true;
        m_state = shown ? State::Ready : State::Failed;
    };

    // 2. the catalog of the library; a large one may first be prepared: the app says so with
    // 503 and Retry-After, and is asked again until it is ready
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(15);
    const std::string ask = url + "/install/catalog?ncz=native&lang=" + lang;
    while (!m_cancel) {
        const u64 asked_at = armGetSystemTick();
        const auto r = http::GetLarge(ask, key, 180000, kCatalogMax, &m_cancel);
        perf::Took("catalog: download", perf::Ms(armGetSystemTick() - asked_at));
        if (m_cancel) break;
        if (r.status == 503 && http::JsonBool(r.body, "preparing")) {
            m_done = int(http::JsonNumber(r.body, "done", 0));
            m_total = int(http::JsonNumber(r.body, "total", 0));
            m_preparing = true;
            if (std::chrono::steady_clock::now() > deadline) {
                fail(LibraryError(-1, "503"));
                return;
            }
            const long wait_ms = std::clamp(r.retry_after > 0 ? r.retry_after : 5L, 2L, 15L) * 1000;
            for (long waited = 0; waited < wait_ms && !m_cancel; waited += 100) {
                svcSleepThread(100'000'000);
            }
            continue;
        }
        m_preparing = false;
        if (r.status == 200 && kept_size && r.body.size() == kept_size && std::hash<std::string>{}(r.body) == kept_hash) {
            // nothing changed since the last time: the list on screen is this one, and reading it
            // again would take its memory twice for nothing
            m_names_later = kept_later;
            {
                std::lock_guard lock(m_mutex);
                m_wake = kept_mac;
                m_wake_new = true;
                m_error.clear();
            }
            m_stale = false;
            m_state = State::Ready;
            return;
        }
        std::vector<Game> games;
        bool parsed;
        {
            perf::Timer timer("catalog: parse");
            bool later = false;
            std::string mac;
            parsed = r.status == 200 && ParseCatalog(r.body, games, &later, &mac);
            m_names_later = parsed && later;
            if (parsed) {
                std::lock_guard lock(m_mutex);
                m_wake = mac;
                m_wake_new = true;
            }
        }
        if (parsed) {
            {
                perf::Timer timer("catalog: write SD copy");
                WriteCatalogCache(url, r.body);
            }
            perf::Timer timer("catalog: publish (with installed)");
            Publish(std::move(games));
            {
                std::lock_guard lock(m_mutex);
                m_error.clear();
            }
            m_stale = false;
            m_state = State::Ready;
            return;
        }
        m_unreachable = r.status <= 0;
        fail(LibraryError(r.status, r.error));
        return;
    }
    fail(LibraryError(-2, ""));
}

bool Catalog::TakeWake(std::string& mac) {
    std::lock_guard lock(m_mutex);
    if (!m_wake_new) return false;
    m_wake_new = false;
    mac = m_wake;
    return true;
}

#endif

} // namespace nxdock
