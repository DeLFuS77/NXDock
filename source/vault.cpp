// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "vault.hpp"
#include <algorithm>
#include <ctime>
#include <dirent.h>

#include "defines.hpp"
#include "errors.hpp"
#include "http.hpp"
#include "i18n_more.hpp"
#include "log.hpp"
#include "memwatch.hpp"
#include "net.hpp"
#include "yati/nx/nca.hpp"
#include "zip.hpp"

#include <array>
#include <atomic>

#include <switch.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>

namespace nxdock {
namespace {

constexpr const char* kTmp = "sdmc:/switch/NXDock/tmp";
constexpr unsigned long long kMaxSave = 1024ull * 1024 * 1024;

std::string Encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// A packed error of the vault: a title and what to do, with the code when there is one.
std::string VaultError(const char* title, const char* todo, unsigned rc = 0, const std::string& what = {}) {
    ErrorText e;
    e.title = title;
    e.what = what;
    e.todo = todo;
    if (rc) e.code = ErrorCode(rc);
    return PackError(e);
}

std::string HttpError(const http::Response& r) {
    const More& m = TrM();
    if (r.status == 0) return VaultError(m.e_network_t, m.e_network_d, 0, r.error);
    char what[64];
    std::snprintf(what, sizeof(what), "HTTP %ld", r.status);
    return VaultError(m.e_refused_t, m.e_refused_d, 0, what);
}

FsSaveDataAttribute Attribute(const unsigned char uid[16], unsigned long long app_id, int kind = 0) {
    FsSaveDataAttribute attr{};
    attr.application_id = app_id;
    if (kind == 0) std::memcpy(&attr.uid, uid, sizeof(attr.uid));
    attr.save_data_type = kind == 1 ? FsSaveDataType_Device : kind == 2 ? FsSaveDataType_Bcat : FsSaveDataType_Account;
    return attr;
}

// ---- a save made when there is none, and grown when a copy does not fit (2A, B5 of 01/12) ----

// The save of a user, of the console or BCAT, by its id; 0 when the console has none.
u64 SaveIdOf(const unsigned char uid[16], unsigned long long app_id, int kind) {
    FsSaveDataInfoReader reader;
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) return 0;
    const u8 type = kind == 1 ? FsSaveDataType_Device : kind == 2 ? FsSaveDataType_Bcat : FsSaveDataType_Account;
    u64 id = 0;
    FsSaveDataInfo info[32];
    while (!id) {
        s64 n = 0;
        if (R_FAILED(fsSaveDataInfoReaderRead(&reader, info, 32, &n)) || n == 0) break;
        for (s64 i = 0; i < n && !id; i++) {
            if (info[i].application_id != app_id || info[i].save_data_type != type) continue;
            if (kind == 0 && std::memcmp(&info[i].uid, uid, 16) != 0) continue;
            id = info[i].save_data_id;
        }
    }
    fsSaveDataInfoReaderClose(&reader);
    return id;
}

// What the game asks its saves to be made with, from its control data.
bool SaveSizes(unsigned long long app_id, int kind, s64& size, s64& journal, u64& owner) {
    if (R_FAILED(nsInitialize())) return false;
    auto control = std::make_unique<NsApplicationControlData>();
    u64 got = 0;
    bool ok = false;
    for (const auto source : {NsApplicationControlSource_CacheOnly, NsApplicationControlSource_Storage}) {
        if (R_SUCCEEDED(nsGetApplicationControlData(source, app_id, control.get(), sizeof(*control), &got)) && got >= sizeof(control->nacp)) {
            ok = true;
            break;
        }
    }
    nsExit();
    if (!ok) return false;
    const NacpStruct& n = control->nacp;
    owner = n.save_data_owner_id ? n.save_data_owner_id : app_id;
    if (kind == 1) {
        size = s64(n.device_save_data_size);
        journal = s64(n.device_save_data_journal_size);
    } else if (kind == 2) {
        size = s64(n.bcat_delivery_cache_storage_size);
        journal = s64(n.bcat_delivery_cache_storage_size);
        owner = 0x010000000000000CULL; // BCAT saves belong to bcat
    } else {
        size = s64(n.user_account_save_data_size);
        journal = s64(n.user_account_save_data_journal_size);
    }
    return size > 0;
}

// Room for `need` bytes and a little more, in whole MiB (saves grow in blocks).
s64 RoomFor(unsigned long long need, s64 at_least) {
    const s64 mib = 1 << 20;
    const s64 want = s64(need + need / 8) + mib;
    return std::max(at_least, (want + mib - 1) / mib * mib);
}

// The save made empty, with the sizes the game asks for (larger when the copy needs it).
Result MakeSave(const unsigned char uid[16], unsigned long long app_id, int kind, unsigned long long need) {
    s64 size = 0, journal = 0;
    u64 owner = 0;
    R_UNLESS(SaveSizes(app_id, kind, size, journal, owner), Result_UnknownContainer);
    if (u64(size) < need) size = RoomFor(need, size);
    FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    FsSaveDataCreationInfo info{};
    info.save_data_size = size;
    info.journal_size = journal;
    info.available_size = 0x4000;
    info.owner_id = owner;
    info.save_data_space_id = FsSaveDataSpaceId_User;
    FsSaveDataMetaInfo meta{};
    if (kind != 2) {
        // the thumbnail of the HOME menu's data management, as the system makes it
        meta.size = 0x40060;
        meta.type = FsSaveDataMetaType_Thumbnail;
    }
    const Result rc = fsCreateSaveDataFileSystem(&attr, &info, &meta);
    log_write("[NXDock] save of %016llX made (kind %d, %lld bytes): 0x%X\n", app_id, kind, (long long)size, rc);
    return rc;
}

// A save too small for a copy grows to hold it (only ever larger).
Result GrowSave(const unsigned char uid[16], unsigned long long app_id, int kind, unsigned long long need) {
    FsFileSystem fs;
    const FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    if (R_FAILED(fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &attr))) R_SUCCEED(); // none: made elsewhere
    s64 room = 0;
    char root[FS_MAX_PATH] = "/";
    const bool known = R_SUCCEEDED(fsFsGetTotalSpace(&fs, root, &room));
    fsFsClose(&fs);
    if (!known || need <= u64(room)) R_SUCCEED();
    const u64 id = SaveIdOf(uid, app_id, kind);
    R_UNLESS(id != 0, Result_NotEnoughSpace);
    s64 size = 0, journal = 0;
    u64 owner = 0;
    if (!SaveSizes(app_id, kind, size, journal, owner)) journal = s64(need);
    const s64 grown = RoomFor(need, room);
    const Result rc = fsExtendSaveDataFileSystem(FsSaveDataSpaceId_User, id, grown, std::max<s64>(journal, grown / 4));
    log_write("[NXDock] save of %016llX grown to %lld bytes: 0x%X\n", app_id, (long long)grown, rc);
    return rc;
}

// set once, as NXDock closes (Vault::Close)
std::atomic<bool> g_closing{false};

// The save made for a restore that then failed goes away again.
void DropMadeSave(const unsigned char uid[16], unsigned long long app_id, int kind) {
    const FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    fsDeleteSaveDataFileSystemBySaveDataAttribute(FsSaveDataSpaceId_User, &attr);
}

// Every file and folder of a save, with its path from the root ("/").
Result Walk(FsFileSystem* fs, const std::string& dir, std::vector<std::pair<std::string, s64>>& out) {
    FsDir d;
    char path[FS_MAX_PATH];
    std::snprintf(path, sizeof(path), "%s", dir.c_str());
    R_TRY(fsFsOpenDirectory(fs, path, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &d));
    std::vector<FsDirectoryEntry> entries(64);
    std::vector<std::string> subdirs;
    while (true) {
        s64 n = 0;
        if (R_FAILED(fsDirRead(&d, &n, entries.size(), entries.data())) || n == 0) break;
        for (s64 i = 0; i < n; i++) {
            const std::string p = (dir == "/" ? "/" : dir + "/") + entries[i].name;
            if (entries[i].type == FsDirEntryType_Dir) {
                out.push_back({p + "/", -1});
                subdirs.push_back(p);
            } else {
                out.push_back({p, entries[i].file_size});
            }
        }
    }
    fsDirClose(&d);
    for (const auto& s : subdirs) R_TRY(Walk(fs, s, out));
    R_SUCCEED();
}

// The save to a zip on the SD card.
Result SaveToZip(const unsigned char uid[16], unsigned long long app_id, const std::string& zip_path,
                 const std::function<void(unsigned long long, unsigned long long)>& progress, int kind = 0) {
    FsFileSystem fs;
    const FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    R_TRY(fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &attr));
    ON_SCOPE_EXIT(fsFsClose(&fs));
    std::vector<std::pair<std::string, s64>> items;
    R_TRY(Walk(&fs, "/", items));
    unsigned long long total = 0, done = 0;
    for (const auto& i : items) total += i.second > 0 ? u64(i.second) : 0;
    R_UNLESS(total <= kMaxSave, Result_NotEnoughSpace);
    zip::Writer w;
    R_UNLESS(w.Open(zip_path), Result_NotEnoughSpace);
    for (const auto& [path, size] : items) {
        R_UNLESS(!g_closing, Result_TransferCancelled);
        const std::string name = path.substr(1);
        if (size < 0) {
            R_UNLESS(w.AddFolder(name), Result_NotEnoughSpace);
            continue;
        }
        FsFile f;
        char p[FS_MAX_PATH];
        std::snprintf(p, sizeof(p), "%s", path.c_str());
        R_TRY(fsFsOpenFile(&fs, p, FsOpenMode_Read, &f));
        const bool ok = w.AddFile(name, u64(size), [&](uint64_t off, void* buf, size_t n) {
            u64 got = 0;
            return !g_closing && R_SUCCEEDED(fsFileRead(&f, s64(off), buf, n, FsReadOption_None, &got)) && got == n;
        });
        fsFileClose(&f);
        R_UNLESS(ok, g_closing ? Result_TransferCancelled : Result_NotEnoughSpace);
        done += u64(size);
        progress(done, total);
    }
    R_UNLESS(w.Close(), Result_NotEnoughSpace);
    R_SUCCEED();
}

// A zip over the save: everything in it goes, the zip's files come, then it is committed. With
// `before` (the zip of the save it replaces), the restore is marked first (RestoreMark) and the mark
// goes when it ends well; a failure leaves it to the one who puts `before` back.
Result ZipToSave(const unsigned char uid[16], unsigned long long app_id, const std::string& zip_path,
                 const std::function<void(unsigned long long, unsigned long long)>& progress, int kind = 0,
                 const std::string& before = {}) {
    zip::Reader r;
    R_UNLESS(r.Open(zip_path), Result_UnknownContainer);
    unsigned long long total = 0, done = 0;
    // the whole zip checked before the save is touched: names, sizes and every file read once
    for (const auto& e : r.Entries()) {
        R_UNLESS(zip::SafeName(e.name) && e.name.size() + 1 < FS_MAX_PATH, Result_UnknownContainer);
        total += e.size;
        R_UNLESS(total <= kMaxSave, Result_NotEnoughSpace);
        if (!e.Folder()) R_UNLESS(r.Extract(e, [](const void*, size_t) { return true; }), Result_UnknownContainer);
    }
    // a zip with no file in it would leave the save empty and say it was restored
    R_UNLESS(zip::AnyFile(r.Entries()), Result_UnknownContainer);
    // a save too small for the copy grows first (B5 of 01/12)
    R_TRY(GrowSave(uid, app_id, kind, total));
    FsFileSystem fs;
    const FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    R_TRY(fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &attr));
    ON_SCOPE_EXIT(fsFsClose(&fs));
    char root[FS_MAX_PATH] = "/";
    // the save must hold it all once emptied
    s64 room = 0;
    if (R_SUCCEEDED(fsFsGetTotalSpace(&fs, root, &room))) R_UNLESS(total <= u64(room), Result_NotEnoughSpace);
    if (!before.empty()) {
        RestoreMark mark;
        std::memcpy(mark.uid, uid, sizeof(mark.uid));
        mark.app_id = app_id;
        mark.kind = kind;
        mark.before = before;
        FILE* f = std::fopen(RestoreMarkPath().c_str(), "wb");
        const std::string line = FormatRestoreMark(mark) + "\n";
        const bool marked = f && std::fwrite(line.data(), 1, line.size(), f) == line.size();
        if (f && std::fclose(f) != 0) R_THROW(Result_NotEnoughSpace);
        R_UNLESS(marked, Result_NotEnoughSpace);
    }
    R_TRY(fsFsCleanDirectoryRecursively(&fs, root));
    for (const auto& e : r.Entries()) {
        char p[FS_MAX_PATH];
        std::snprintf(p, sizeof(p), "/%s", e.name.c_str());
        // every folder on the way
        for (char* s = std::strchr(p + 1, '/'); s; s = std::strchr(s + 1, '/')) {
            *s = 0;
            fsFsCreateDirectory(&fs, p);
            *s = '/';
        }
        if (e.Folder()) continue;
        fsFsDeleteFile(&fs, p);
        R_TRY(fsFsCreateFile(&fs, p, s64(e.size), 0));
        FsFile f;
        R_TRY(fsFsOpenFile(&fs, p, FsOpenMode_Write, &f));
        s64 off = 0;
        const bool ok = r.Extract(e, [&](const void* data, size_t n) {
            const bool w = R_SUCCEEDED(fsFileWrite(&f, off, data, n, FsWriteOption_None));
            off += s64(n);
            return w;
        });
        fsFileClose(&f);
        R_UNLESS(ok, Result_UnknownContainer);
        // a commit for each file keeps the journal of the save small
        R_TRY(fsFsCommit(&fs));
        done += e.size;
        progress(done, total);
    }
    R_TRY(fsFsCommit(&fs));
    if (!before.empty()) std::remove(RestoreMarkPath().c_str());
    R_SUCCEED();
}

// Sends a zip of the SD card to the vault of the library.
http::Response Upload(const std::string& url, const std::string& key, const std::string& zip_path,
                      const std::function<void(unsigned long long, unsigned long long)>& progress) {
    FILE* f = std::fopen(zip_path.c_str(), "rb");
    if (!f) return {0, {}, "zip"};
    std::fseek(f, 0, SEEK_END);
    const unsigned long long size = (unsigned long long)ftello(f);
    std::fseek(f, 0, SEEK_SET);
    const auto r = http::Send("POST", url, key, size, [f](char* buf, size_t max) { return long(std::fread(buf, 1, max, f)); },
                              [&](uint64_t done) {
                                  progress(done, size);
                                  return !g_closing;
                              });
    std::fclose(f);
    return r;
}

} // namespace

constexpr const char* kSdSaves = "sdmc:/switch/NXDock/saves";

// The name of a copy on the SD card: when, the kind, the start of the user's ID, the version, and
// whether it was automatic; its note and who it is of beside it in a .txt.
std::string SdName(int kind, const unsigned char uid[16], unsigned version, bool automatic) {
    char name[96];
    std::snprintf(name, sizeof(name), "%lld-%d-%02x%02x%02x%02x-v%u%s.zip", (long long)std::time(nullptr), kind, kind == 0 ? uid[0] : 0,
                  kind == 0 ? uid[1] : 0, kind == 0 ? uid[2] : 0, kind == 0 ? uid[3] : 0, version, automatic ? "-a" : "");
    return name;
}

std::string SdFolder(unsigned long long app_id) {
    mkdir(kSdSaves, 0777);
    const std::string folder = std::string(kSdSaves) + "/" + TitleHex(app_id);
    mkdir(folder.c_str(), 0777);
    return folder;
}

const char* AccountOf(int kind, const std::string& name) {
    static thread_local std::string out;
    out = kind == 1 ? "device" : kind == 2 ? "bcat" : name;
    return out.c_str();
}

bool SaveZipTo(const unsigned char uid[16], unsigned long long app_id, int kind, const std::string& zip_path) {
    const bool ok = R_SUCCEEDED(SaveToZip(uid, app_id, zip_path, [](unsigned long long, unsigned long long) {}, kind));
    if (!ok) std::remove(zip_path.c_str());
    return ok;
}

Vault::Vault() {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/NXDock", 0777);
    mkdir(kTmp, 0777);
}

Vault::~Vault() {
    if (m_thread.joinable()) m_thread.join();
}

std::vector<Vault::User> Vault::Users(bool again) {
    // read once: opening the account service on every change of the screen is slow (#7)
    if (m_users_read && !again && !m_users.empty()) return m_users;
    std::vector<User> out;
    // the application service; some systems answer only to the system one
    if (R_FAILED(accountInitialize(AccountServiceType_Application)) && R_FAILED(accountInitialize(AccountServiceType_System))) return out;
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 n = 0;
    if (R_SUCCEEDED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &n))) {
        for (s32 i = 0; i < n; i++) {
            User u;
            std::memcpy(u.uid, &uids[i], sizeof(u.uid));
            AccountProfile profile;
            AccountProfileBase base{};
            if (R_SUCCEEDED(accountGetProfile(&profile, uids[i]))) {
                if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) u.name = base.nickname;
                accountProfileClose(&profile);
            }
            out.push_back(u);
        }
    }
    if (out.empty()) {
        accountExit();
        if (R_SUCCEEDED(accountInitialize(AccountServiceType_System))) {
            if (R_SUCCEEDED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &n))) {
                for (s32 i = 0; i < n; i++) {
                    User u;
                    std::memcpy(u.uid, &uids[i], sizeof(u.uid));
                    AccountProfile profile;
                    AccountProfileBase base{};
                    if (R_SUCCEEDED(accountGetProfile(&profile, uids[i]))) {
                        if (R_SUCCEEDED(accountProfileGet(&profile, nullptr, &base))) u.name = base.nickname;
                        accountProfileClose(&profile);
                    }
                    out.push_back(u);
                }
            }
        }
    }
    accountExit();
    m_users = out;
    m_users_read = true;
    return out;
}

void Vault::KnowNames(const std::map<unsigned long long, std::string>& names) {
    for (const auto& [app, name] : names) {
        if (!name.empty()) m_names.emplace(app, name);
    }
}

std::vector<Vault::Save> Vault::Saves(const User& user, int kind) {
    std::vector<Save> out;
    FsSaveDataInfoReader reader;
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) return out;
    FsSaveDataInfo info[32];
    while (true) {
        s64 n = 0;
        if (R_FAILED(fsSaveDataInfoReaderRead(&reader, info, 32, &n)) || n == 0) break;
        for (s64 i = 0; i < n; i++) {
            const u8 type = kind == 1 ? FsSaveDataType_Device : kind == 2 ? FsSaveDataType_Bcat : FsSaveDataType_Account;
            if (info[i].save_data_type != type || !info[i].application_id) continue;
            if (kind == 0 && std::memcmp(&info[i].uid, user.uid, 16) != 0) continue;
            out.push_back({info[i].application_id, info[i].size, {}});
        }
    }
    fsSaveDataInfoReaderClose(&reader);
    // the names: those known already, and the console asked once for the rest (#7)
    bool missing = false;
    for (auto& s : out) {
        const auto it = m_names.find(s.app_id);
        if (it != m_names.end()) s.name = it->second;
        else missing = true;
    }
    if (missing && R_SUCCEEDED(nsInitialize())) {
        auto control = std::make_unique<NsApplicationControlData>();
        for (auto& s : out) {
            if (!s.name.empty()) continue;
            u64 size = 0;
            // the cache of the console first (fast), then the game itself
            for (const auto source : {NsApplicationControlSource_CacheOnly, NsApplicationControlSource_Storage}) {
                if (R_FAILED(nsGetApplicationControlData(source, s.app_id, control.get(), sizeof(*control), &size))) continue;
                NacpLanguageEntry* lang = nullptr;
                sphaira::nca::UncompressNacpNames(&control->nacp);
                if (R_SUCCEEDED(nacpGetLanguageEntry(&control->nacp, &lang)) && lang && lang->name[0]) {
                    s.name = lang->name;
                    break;
                }
            }
            // a game without a name is asked again next time (it may be installed by then)
            if (!s.name.empty()) m_names[s.app_id] = s.name;
        }
        nsExit();
    }
    for (auto& s : out) {
        if (s.name.empty()) s.name = TitleHex(s.app_id);
    }
    return out;
}

void Vault::Close() {
    g_closing = true;
}

std::string Vault::Finish() {
    if (m_thread.joinable()) m_thread.join();
    std::lock_guard lock(m_mutex);
    return m_view.left;
}

bool Vault::Busy() {
    std::lock_guard lock(m_mutex);
    return m_busy;
}

Vault::View Vault::Snapshot() {
    std::lock_guard lock(m_mutex);
    return m_view;
}

void Vault::Run(std::function<void()> work) {
    if (m_thread.joinable()) m_thread.join();
    m_busy = true;
    m_view.error.clear();
    m_view.last_delete = false;
    m_view.last_copies = false;
    m_thread = std::thread([work = std::move(work)] {
        net::Awake awake; // a save sent to or brought from the library: no sleep in between
        memwatch::Task memory("saves");
        work();
    });
}

void Vault::Done(const std::string& error, bool restore) {
    std::lock_guard lock(m_mutex);
    m_view.stage = Stage::Idle;
    m_view.error = error;
    m_view.last_restore = restore;
    m_view.finished++;
    m_busy = false;
}

void Vault::Progress(unsigned long long done, unsigned long long total, Stage stage) {
    std::lock_guard lock(m_mutex);
    m_view.stage = stage;
    m_view.done = done;
    m_view.total = total;
}

bool Vault::StartList(const std::string& url, const std::string& key) {
    if (Busy()) return false;
    Run([this, url, key] {
        const auto r = http::GetLarge(url + "/install/saves", key, 8000, 4 * 1024 * 1024);
        std::lock_guard lock(m_mutex);
        if (r.status == 200) {
            m_view.library = ParseSaves(r.body);
            m_view.listed = true;
            m_view.list_version++;
        }
        m_busy = false;
    });
    return true;
}

bool Vault::StartDeleteCopies(const std::string& url, const std::string& key, std::vector<CopyRef> copies) {
    if (Busy() || copies.empty()) return false;
    Run([this, url, key, copies = std::move(copies)] {
        int gone = 0, pinned = 0, failed = 0;
        bool old = false;
        std::set<std::string> went; // ids of the library, taken off the list at once
        for (size_t i = 0; i < copies.size() && !g_closing; i++) {
            Progress(i, copies.size(), Stage::Deleting);
            const CopyRef& c = copies[i];
            if (c.sd) {
                // the zip, then its note; one already gone counts as deleted
                struct stat st{};
                if (std::remove(c.path.c_str()) == 0 || stat(c.path.c_str(), &st) != 0) {
                    std::remove((c.path.substr(0, c.path.size() - 4) + ".txt").c_str());
                    gone++;
                } else {
                    failed++;
                }
                continue;
            }
            if (url.empty() || old) {
                failed++;
                continue;
            }
            const auto r = http::Delete(url + "/install/saves/" + c.title_id + "/" + c.id, key);
            if (r.status == 200 || r.status == 404) { // 404: gone already
                gone++;
                went.insert(c.id);
            }
            else if (r.status == 409) pinned++;              // pinned in the library
            else if (r.status == 403 || r.status == 405) old = true; // a library before 2.0.40
            else failed++;
            if (old) failed++;
        }
        {
            std::lock_guard lock(m_mutex);
            m_view.last_copies = true;
            m_view.copies_old = old;
            m_view.copies_gone = gone;
            m_view.copies_pinned = pinned;
            m_view.copies_failed = failed;
            if (!went.empty()) {
                auto& l = m_view.library;
                l.erase(std::remove_if(l.begin(), l.end(), [&](const LibrarySave& s) { return went.count(s.id) > 0; }), l.end());
                m_view.list_version++;
            }
        }
        Done("");
    });
    return true;
}

std::set<unsigned long long> Vault::SdTitles() {
    std::set<unsigned long long> out;
    DIR* d = opendir(kSdSaves);
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        if (std::strlen(e->d_name) != 16) continue;
        char* end = nullptr;
        const unsigned long long id = std::strtoull(e->d_name, &end, 16);
        if (end && !*end && id) out.insert(id);
    }
    closedir(d);
    return out;
}

std::vector<Vault::SdCopy> Vault::SdCopies(unsigned long long app_id, int kind) {
    std::vector<SdCopy> out;
    const std::string folder = std::string(kSdSaves) + "/" + TitleHex(app_id);
    DIR* d = opendir(folder.c_str());
    if (!d) return out;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.size() < 5 || name.substr(name.size() - 4) != ".zip") continue;
        SdCopy c;
        long long when = 0;
        int k = 0;
        unsigned version = 0;
        char uid[16] = {};
        if (std::sscanf(name.c_str(), "%lld-%d-%8[0-9a-f]-v%u", &when, &k, uid, &version) < 4 || k != kind) continue;
        c.path = folder + "/" + name;
        c.when = when;
        c.kind = k;
        c.version = version;
        c.automatic = name.find("-a.zip") != std::string::npos;
        struct stat st{};
        if (stat(c.path.c_str(), &st) == 0) c.size = (unsigned long long)st.st_size;
        // its note and who it is of
        FILE* f = std::fopen((c.path.substr(0, c.path.size() - 4) + ".txt").c_str(), "r");
        if (f) {
            char line[512];
            if (std::fgets(line, sizeof(line), f)) c.who = line;
            if (std::fgets(line, sizeof(line), f)) c.note = line;
            std::fclose(f);
            for (auto* s : {&c.who, &c.note}) {
                while (!s->empty() && (s->back() == '\n' || s->back() == '\r')) s->pop_back();
            }
        }
        out.push_back(std::move(c));
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const SdCopy& a, const SdCopy& b) { return a.when > b.when; });
    return out;
}

int Vault::KindOf(const LibrarySave& copy) { return copy.account == "device" ? 1 : copy.account == "bcat" ? 2 : 0; }

namespace {

// A save to the SD card as a copy, with its note; automatic ones keep the newest three. `written`
// gets the path of the zip.
Result BackupToSd(const Vault::User& user, int kind, unsigned long long app_id, unsigned version, const std::string& note, bool automatic,
                  const std::function<void(unsigned long long, unsigned long long)>& progress, std::string* written = nullptr) {
    const std::string folder = SdFolder(app_id);
    const std::string zip = folder + "/" + SdName(kind, user.uid, version, automatic);
    if (const Result rc = SaveToZip(user.uid, app_id, zip, progress, kind); R_FAILED(rc)) {
        std::remove(zip.c_str());
        return rc;
    }
    if (written) *written = zip;
    FILE* f = std::fopen((zip.substr(0, zip.size() - 4) + ".txt").c_str(), "w");
    if (f) {
        std::fprintf(f, "%s\n%s\n", kind == 0 ? user.name.c_str() : AccountOf(kind, ""), note.c_str());
        std::fclose(f);
    }
    if (automatic) {
        int kept = 0;
        for (const auto& c : Vault::SdCopies(app_id, kind)) {
            if (!c.automatic || (kind == 0 && c.who != user.name)) continue;
            if (++kept > 3) {
                std::remove(c.path.c_str());
                std::remove((c.path.substr(0, c.path.size() - 4) + ".txt").c_str());
            }
        }
    }
    R_SUCCEED();
}

// The copy put back over a save whose restore failed half way (it had been emptied first).
std::string RestoreFailed(const unsigned char uid[16], unsigned long long app_id, int kind, const std::string& before, Result rc) {
    const More& m = TrM();
    log_write("[NXDock] restoring %016llX failed (0x%X): the save from before goes back\n", app_id, rc);
    if (!before.empty() && R_SUCCEEDED(ZipToSave(uid, app_id, before, [](unsigned long long, unsigned long long) {}, kind))) {
        std::remove(RestoreMarkPath().c_str());
        return VaultError(m.v_restore_failed, m.v_restore_back_d, rc);
    }
    return VaultError(m.v_restore_failed, m.v_restore_failed_d, rc);
}

// A zip of the SD card over a save: the save it replaces goes to the SD card first, and back over
// the save if the restore fails half way.
std::string RestoreFromSd(const Vault::User& user, int kind, unsigned long long app_id, const std::string& zip, const std::string& before_note,
                          const std::function<void(unsigned long long, unsigned long long)>& copying,
                          const std::function<void(unsigned long long, unsigned long long)>& restoring) {
    const More& m = TrM();
    std::string before;
    if (!Vault::SaveExists(user.uid, app_id, kind)) {
        // no save yet (2A of 01/12): made empty, the copy goes on it; if that fails it goes away
        Result rc = MakeSave(user.uid, app_id, kind, 0);
        if (R_FAILED(rc)) return VaultError(m.v_no_save, m.v_no_save_d, rc);
        rc = ZipToSave(user.uid, app_id, zip, restoring, kind);
        if (R_FAILED(rc)) DropMadeSave(user.uid, app_id, kind);
        return R_SUCCEEDED(rc) ? std::string{} : VaultError(m.v_restore_failed, m.v_restore_failed_d, rc);
    }
    Result rc = BackupToSd(user, kind, app_id, 0, before_note, false, copying, &before);
    if (R_FAILED(rc)) return VaultError(m.v_no_save, m.v_no_save_d, rc);
    // closing: not begun, and the save stays as it is. Once begun it goes to its end
    if (g_closing) return VaultError(m.v_restore_failed, m.v_restore_back_d);
    rc = ZipToSave(user.uid, app_id, zip, restoring, kind, before);
    if (R_FAILED(rc)) return RestoreFailed(user.uid, app_id, kind, before, rc);
    // the copies made before restoring, of this game, kind and user: the newest five stay (they
    // piled up with every restore). The one just made, and the copies of the user, are never taken.
    int kept = 0;
    for (const auto& c : Vault::SdCopies(app_id, kind)) {
        if (c.automatic || c.note != before_note || (kind == 0 && c.who != user.name) || c.path == before) continue;
        if (++kept > 4) {
            std::remove(c.path.c_str());
            std::remove((c.path.substr(0, c.path.size() - 4) + ".txt").c_str());
        }
    }
    return {};
}

} // namespace

std::string RestoreSdZip(const unsigned char uid[16], const std::string& who, int kind, unsigned long long app_id, const std::string& zip,
                         const std::string& before_note) {
    Vault::User user{};
    std::memcpy(user.uid, uid, sizeof(user.uid));
    user.name = who;
    const auto none = [](unsigned long long, unsigned long long) {};
    return RestoreFromSd(user, kind, app_id, zip, before_note, none, none);
}

std::string CopySavesBefore(const std::string& url, const std::string& key, unsigned long long app_id, unsigned current,
                            const std::string& note, const std::function<void(unsigned long long, unsigned long long)>& progress) {
    const More& m = TrM();
    // every save of the game: of each user, of the console (device) and BCAT
    struct Found {
        std::array<unsigned char, 16> uid{};
        int kind = 0;
    };
    std::vector<Found> found;
    FsSaveDataInfoReader reader;
    if (R_SUCCEEDED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) {
        FsSaveDataInfo info[32];
        while (true) {
            s64 n = 0;
            if (R_FAILED(fsSaveDataInfoReaderRead(&reader, info, 32, &n)) || n == 0) break;
            for (s64 i = 0; i < n; i++) {
                if (info[i].application_id != app_id) continue;
                Found f;
                if (info[i].save_data_type == FsSaveDataType_Account) {
                    std::memcpy(f.uid.data(), &info[i].uid, 16);
                } else if (info[i].save_data_type == FsSaveDataType_Device) {
                    f.kind = 1;
                } else if (info[i].save_data_type == FsSaveDataType_Bcat) {
                    f.kind = 2;
                } else {
                    continue;
                }
                found.push_back(f);
            }
        }
        fsSaveDataInfoReaderClose(&reader);
    }
    if (found.empty()) return {};
    Vault names; // its folder, and the names of the users
    const auto users = names.Users();
    const std::string zip_path = std::string(kTmp) + "/before-change.zip";
    const auto report = [&progress](u64 d, u64 t) { if (progress) progress(d, t); };
    for (const auto& f : found) {
        Vault::User user;
        std::memcpy(user.uid, f.uid.data(), 16);
        for (const auto& u : users) {
            if (f.kind == 0 && std::memcmp(u.uid, f.uid.data(), 16) == 0) user.name = u.name;
        }
        // no library linked: the copy goes to the SD card, as the copies made by hand
        if (url.empty()) {
            if (const Result rc = BackupToSd(user, f.kind, app_id, current, note, false, report); R_FAILED(rc)) {
                return VaultError(m.v_copy_failed, m.v_copy_failed_d, rc);
            }
            continue;
        }
        if (const Result rc = SaveToZip(user.uid, app_id, zip_path, report, f.kind); R_FAILED(rc)) {
            std::remove(zip_path.c_str());
            return VaultError(m.v_copy_failed, m.v_copy_failed_d, rc);
        }
        const std::string target = url + "/install/saves/" + TitleHex(app_id) + "?note=" + Encode(note) + "&version=" + std::to_string(current) +
                                   "&account=" + Encode(AccountOf(f.kind, user.name));
        const auto r = Upload(target, key, zip_path, report);
        std::remove(zip_path.c_str());
        if (r.status != 200) return HttpError(r);
    }
    return {};
}

bool Vault::StartBackup(const std::string& url, const std::string& key, const User& user, unsigned long long app_id, unsigned version,
                        const std::string& note, int kind) {
    if (Busy()) return false;
    Run([this, url, key, user, app_id, version, note, kind] {
        const More& m = TrM();
        if (url.empty()) {
            // no library: to the SD card
            Progress(0, 0, Stage::Copying);
            const Result rc = BackupToSd(user, kind, app_id, version, note, false, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); });
            Done(R_SUCCEEDED(rc) ? std::string{} : VaultError(m.v_copy_failed, m.v_copy_failed_d, rc));
            return;
        }
        const std::string zip_path = std::string(kTmp) + "/save.zip";
        Progress(0, 0, Stage::Copying);
        Result rc = SaveToZip(user.uid, app_id, zip_path, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); }, kind);
        if (R_FAILED(rc)) {
            std::remove(zip_path.c_str());
            Done(VaultError(m.v_copy_failed, m.v_copy_failed_d, rc));
            return;
        }
        const std::string target = url + "/install/saves/" + TitleHex(app_id) + "?note=" + Encode(note) +
                                   "&version=" + std::to_string(version) + "&account=" + Encode(AccountOf(kind, user.name));
        const auto r = Upload(target, key, zip_path, [this](u64 d, u64 t) { Progress(d, t, Stage::Sending); });
        std::remove(zip_path.c_str());
        Done(r.status == 200 ? std::string{} : HttpError(r));
    });
    return true;
}

bool Vault::StartBackupAll(const std::string& url, const std::string& key, std::vector<Item> items, const std::string& note, bool automatic) {
    if (Busy() || items.empty()) return false;
    Run([this, url, key, items, note, automatic] {
        const More& m = TrM();
        int copied = 0;
        std::string error;
        size_t i = 0;
        for (; i < items.size() && !g_closing; i++) {
            const auto& it = items[i];
            Progress(i, items.size(), Stage::Copying);
            Result rc = 0;
            if (url.empty()) {
                rc = BackupToSd(it.user, it.kind, it.app_id, it.version, note, automatic, [](u64, u64) {});
            } else {
                const std::string zip_path = std::string(kTmp) + "/save.zip";
                rc = SaveToZip(it.user.uid, it.app_id, zip_path, [](u64, u64) {}, it.kind);
                if (R_SUCCEEDED(rc)) {
                    const std::string target = url + "/install/saves/" + TitleHex(it.app_id) + "?note=" + Encode(note) +
                                               "&version=" + std::to_string(it.version) + "&account=" + Encode(AccountOf(it.kind, it.user.name));
                    const auto r = Upload(target, key, zip_path, [](u64, u64) {});
                    if (r.status != 200 && error.empty()) error = HttpError(r);
                    if (r.status != 200) rc = 1;
                }
                std::remove(zip_path.c_str());
            }
            if (R_FAILED(rc) && g_closing) break; // cut halfway: nothing of it stays
            if (R_SUCCEEDED(rc)) copied++;
            else if (error.empty()) error = VaultError(m.v_copy_failed, m.v_copy_failed_d, rc);
        }
        {
            std::lock_guard lock(m_mutex);
            m_view.copied = copied;
            m_view.left = i < items.size() ? SaveKey(items[i].user.uid, items[i].app_id) : std::string{};
        }
        Done(copied ? std::string{} : error);
    });
    return true;
}

bool Vault::StartDelete(const std::string& url, const std::string& key, const User& user, int kind, unsigned long long app_id, unsigned version,
                        const std::string& note) {
    if (Busy()) return false;
    Run([this, url, key, user, kind, app_id, version, note] {
        const More& m = TrM();
        Progress(0, 0, Stage::Copying);
        // 1. a copy, where copies go; a copy that fails stops it all
        Result rc = 0;
        if (url.empty()) {
            rc = BackupToSd(user, kind, app_id, version, note, false, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); });
        } else {
            const std::string zip_path = std::string(kTmp) + "/save.zip";
            rc = SaveToZip(user.uid, app_id, zip_path, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); }, kind);
            if (R_SUCCEEDED(rc)) {
                const std::string target = url + "/install/saves/" + TitleHex(app_id) + "?note=" + Encode(note) +
                                           "&version=" + std::to_string(version) + "&account=" + Encode(AccountOf(kind, user.name));
                const auto r = Upload(target, key, zip_path, [this](u64 d, u64 t) { Progress(d, t, Stage::Sending); });
                std::remove(zip_path.c_str());
                if (r.status != 200) {
                    Done(HttpError(r));
                    return;
                }
            } else {
                std::remove(zip_path.c_str()); // a copy that failed half way is not left on the card
            }
        }
        if (R_FAILED(rc)) {
            Done(VaultError(m.v_copy_failed, m.v_copy_failed_d, rc));
            return;
        }
        // 2. the save goes
        const FsSaveDataAttribute attr = Attribute(user.uid, app_id, kind);
        rc = fsDeleteSaveDataFileSystemBySaveDataAttribute(FsSaveDataSpaceId_User, &attr);
        {
            std::lock_guard lock(m_mutex);
            m_view.last_delete = true;
        }
        Done(R_SUCCEEDED(rc) ? std::string{} : VaultError(m.v_restore_failed, m.v_restore_failed_d, rc));
    });
    return true;
}

bool Vault::StartRestoreSd(const User& user, int kind, unsigned long long app_id, const std::string& zip, const std::string& before_note) {
    if (Busy()) return false;
    Run([this, user, kind, app_id, zip, before_note] {
        // the save it replaces, to the SD card first; if the copy fails half way, it goes back
        Progress(0, 0, Stage::Copying);
        Done(RestoreFromSd(user, kind, app_id, zip, before_note, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); },
                           [this](u64 d, u64 t) { Progress(d, t, Stage::Restoring); }),
             true);
    });
    return true;
}

bool Vault::StartRecover() {
    FILE* f = std::fopen(RestoreMarkPath().c_str(), "rb");
    if (!f) return false;
    char line[1024] = {};
    const bool read = std::fgets(line, sizeof(line), f) != nullptr;
    std::fclose(f);
    RestoreMark mark;
    if (!read || !ParseRestoreMark(line, mark)) {
        log_write("[NXDock] a restore mark that cannot be read: left as it is\n");
        return false;
    }
    if (Busy()) return false;
    Run([this, mark] {
        const More& m = TrM();
        log_write("[NXDock] a restore of %016llX was cut half way: the save from before goes back\n", mark.app_id);
        const Result rc = ZipToSave(mark.uid, mark.app_id, mark.before, [this](u64 d, u64 t) { Progress(d, t, Stage::Restoring); }, mark.kind);
        if (R_SUCCEEDED(rc)) {
            std::remove(RestoreMarkPath().c_str());
            Done(VaultError(m.v_restore_failed, m.v_restore_back_d), true);
        } else {
            // the mark stays: the next start tries again, and the zip stays on the SD card
            log_write("[NXDock] the save from before could not go back: 0x%X\n", rc);
            Done(VaultError(m.v_restore_failed, m.v_restore_failed_d, rc), true);
        }
    });
    return true;
}

bool Vault::StartRestore(const std::string& url, const std::string& key, const User& user, unsigned long long app_id,
                         const LibrarySave& copy, const std::string& before_note, int kind) {
    if (Busy()) return false;
    Run([this, url, key, user, app_id, copy, before_note, kind] {
        const More& m = TrM();
        const std::string in = std::string(kTmp) + "/restore.zip", before = std::string(kTmp) + "/before.zip";
        // 1. the copy of the library, to the SD card
        FILE* f = std::fopen(in.c_str(), "wb");
        if (!f) {
            Done(VaultError(m.e_storage_t, m.e_storage_d), true);
            return;
        }
        Progress(0, copy.size, Stage::Receiving);
        const auto r = http::Receive(url + "/install/saves/" + copy.title_id + "/" + copy.id, key, kMaxSave,
                                     [f](const char* d, size_t n) { return std::fwrite(d, 1, n, f) == n; },
                                     [this, &copy](uint64_t d) {
                                         Progress(d, copy.size, Stage::Receiving);
                                         return !g_closing;
                                     });
        const bool written = std::fclose(f) == 0;
        if (r.status != 200 || !written) {
            std::remove(in.c_str());
            Done(HttpError(r), true);
            return;
        }
        // no save yet (2A of 01/12): made empty, the copy goes on it, nothing to keep from before
        if (!SaveExists(user.uid, app_id, kind)) {
            Result made = MakeSave(user.uid, app_id, kind, 0);
            if (R_FAILED(made)) {
                std::remove(in.c_str());
                Done(VaultError(m.v_no_save, m.v_no_save_d, made), true);
                return;
            }
            made = ZipToSave(user.uid, app_id, in, [this](u64 d, u64 t) { Progress(d, t, Stage::Restoring); }, kind);
            std::remove(in.c_str());
            if (R_FAILED(made)) DropMadeSave(user.uid, app_id, kind);
            Done(R_SUCCEEDED(made) ? std::string{} : VaultError(m.v_restore_failed, m.v_restore_failed_d, made), true);
            return;
        }
        // 2. the save it replaces, to the library first
        Progress(0, 0, Stage::Copying);
        Result rc = SaveToZip(user.uid, app_id, before, [this](u64 d, u64 t) { Progress(d, t, Stage::Copying); }, kind);
        if (R_FAILED(rc)) {
            std::remove(in.c_str());
            std::remove(before.c_str());
            Done(VaultError(m.v_no_save, m.v_no_save_d, rc), true);
            return;
        }
        const std::string target = url + "/install/saves/" + TitleHex(app_id) + "?note=" + Encode(before_note) + "&account=" + Encode(AccountOf(kind, user.name));
        const auto up = Upload(target, key, before, [this](u64 d, u64 t) { Progress(d, t, Stage::Sending); });
        if (up.status != 200 || g_closing) {
            // nothing was touched: the save stays as it was
            std::remove(in.c_str());
            std::remove(before.c_str());
            Done(HttpError(up), true);
            return;
        }
        // 3. the copy over the save; the one before stays on the SD card until the next restore, and
        // goes back over the save if this fails half way
        rc = ZipToSave(user.uid, app_id, in, [this](u64 d, u64 t) { Progress(d, t, Stage::Restoring); }, kind, before);
        std::remove(in.c_str());
        Done(R_SUCCEEDED(rc) ? std::string{} : RestoreFailed(user.uid, app_id, kind, before, rc), true);
    });
    return true;
}


bool Vault::SaveExists(const unsigned char uid[16], unsigned long long app_id, int kind) {
    FsFileSystem fs;
    const FsSaveDataAttribute attr = Attribute(uid, app_id, kind);
    if (R_FAILED(fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &attr))) return false;
    fsFsClose(&fs);
    return true;
}

} // namespace nxdock
