// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace nxdock {

// A copy of a save kept in the library app (GET /install/saves).
struct LibrarySave {
    std::string title_id, game, id, note, account, console;
    long long when = 0;
    unsigned version = 0;
    unsigned long long size = 0;
    bool pinned = false;
};

// The answer of GET /install/saves, newest first. Tested on the computer.
std::vector<LibrarySave> ParseSaves(const std::string& json);
// "0100000000010000" from a title id, and back.
std::string TitleHex(unsigned long long id);

// The saves of every user of the console for a game, copied to the library with a note, before
// a change to the game (18A): an update, a repair, a removal or going back to an older version.
// With no `url` (no library linked), to the SD card instead (3A of 14/11).
// On the caller's thread. Empty when it went well or there was nothing to copy; else the error,
// packed (errors.hpp). `current` is the version installed now, kept with the copy.
std::string CopySavesBefore(const std::string& url, const std::string& key, unsigned long long app_id, unsigned current,
                            const std::string& note, const std::function<void(unsigned long long, unsigned long long)>& progress);

// The save of a game as a zip on the SD card (MTP 8A, the saves 9A): of a user (`kind` 0), of the
// console (1, device) or BCAT (2); `uid` is not read for 1 and 2. False when there is none or it
// could not be written.
bool SaveZipTo(const unsigned char uid[16], unsigned long long app_id, int kind, const std::string& zip_path);

// A zip of the SD card over the save of a game (MTP 18), on the caller's thread, as StartRestoreSd
// does it: the save it replaces goes to the SD card first (`who` and `before_note` beside it), and
// back over the save if the restore fails half way. Empty when it went well; else the error,
// packed (errors.hpp).
std::string RestoreSdZip(const unsigned char uid[16], const std::string& who, int kind, unsigned long long app_id, const std::string& zip,
                         const std::string& before_note);

// A restore cut half way (the console went off, NXDock closed) leaves the save emptied and part
// written, already committed. Before the save is emptied a mark is written down: the save, and
// the zip of the save it replaces. It goes once the restore ends, either way. Tested on the
// computer.
struct RestoreMark {
    unsigned char uid[16] = {};
    unsigned long long app_id = 0;
    int kind = 0;
    std::string before; // the zip of the save before
};
std::string FormatRestoreMark(const RestoreMark& m);
// A save of a user by a name of its own, to go on with a copy of all of them that was cut, and where
// to go on in the list of now: 0, all of them, when it is not there any more (or `from` is empty).
std::string SaveKey(const unsigned char uid[16], unsigned long long app_id);
size_t SavesFrom(const std::vector<std::string>& keys, const std::string& from);
bool ParseRestoreMark(const std::string& line, RestoreMark& out);
// sdmc:/switch/NXDock/restore-pending.txt
std::string RestoreMarkPath();

// The vault of saves (6A): the saves of a user of the console, copied to the library app as a
// zip with a note, and a copy brought back. Restoring always asks first and sends a copy of the
// save it replaces to the library before.
class Vault {
public:
    struct User {
        unsigned char uid[16];
        std::string name;
    };
    struct Save {
        unsigned long long app_id = 0;
        unsigned long long size = 0;
        std::string name; // the game, from the console
        bool none = false; // no save on the console yet, but a copy to make it from (2A of 01/12)
    };
    // Whether the console has this save (2A of 01/12): without one, restoring makes it first.
    static bool SaveExists(const unsigned char uid[16], unsigned long long app_id, int kind);
    enum class Stage { Idle, Reading, Copying, Sending, Receiving, Restoring, Deleting };
    struct View {
        Stage stage = Stage::Idle;
        unsigned long long done = 0, total = 0;
        std::string error;   // packed (errors.hpp); empty when it went well
        int finished = 0;    // counts the ends: the screen notices a new one
        bool last_restore = false;
        bool listed = false; // the copies of the library were read
        int copied = 0;      // saves copied by the last Copy all
        std::string left;    // the first it did not copy, when closing NXDock cut it (SaveKey)
        bool last_delete = false;
        // the last Delete copies (#7): how many went, were pinned in the library, could not be
        // deleted, and whether the library is too old to delete them from the console
        bool last_copies = false, copies_old = false;
        int copies_gone = 0, copies_pinned = 0, copies_failed = 0;
        std::vector<LibrarySave> library;
        unsigned list_version = 0;
    };

    // A copy kept on the SD card when there is no library (9A): sdmc:/switch/NXDock/saves/<title ID>/.
    struct SdCopy {
        std::string path, note, who;
        long long when = 0;
        unsigned version = 0;
        int kind = 0; // 0 a user's, 1 the console's, 2 BCAT
        bool automatic = false;
        unsigned long long size = 0;
    };
    static std::vector<SdCopy> SdCopies(unsigned long long app_id, int kind);
    // The games with a folder of copies on the SD card: one listing of the folder, not one per game.
    static std::set<unsigned long long> SdTitles();
    // What a copy of the library is for (its account): a user's, the console's or BCAT.
    static int KindOf(const LibrarySave& copy);

    Vault();
    ~Vault();
    // NXDock closes: the copies being made or sent stop where they are, and nothing waits for the
    // rest (#25). What writes in a save ends: it is never left half restored.
    static void Close();
    // Waits for the thread, and gives the first save the last Copy all left; empty when it ended.
    std::string Finish();

    // The users of the console, read once and kept; `again` reads them anew.
    std::vector<User> Users(bool again = false);
    // The saves of a kind: 0 of `user`, 1 of the console (device), 2 BCAT. The names of the games
    // are kept: the console is asked only for those not known yet, all in one go.
    std::vector<Save> Saves(const User& user, int kind = 0);
    // Names of games already read elsewhere (Space), so the console is not asked for them.
    void KnowNames(const std::map<unsigned long long, std::string>& names);

    // On a thread; false while something else runs.
    bool StartList(const std::string& url, const std::string& key);
    // Copies deleted (#7): one of the SD card with its note, one of the library with a DELETE,
    // which never deletes a pinned one. One after the other, on the thread of the vault.
    struct CopyRef {
        bool sd = false;
        std::string path;         // of the SD card
        std::string title_id, id; // of the library
    };
    bool StartDeleteCopies(const std::string& url, const std::string& key, std::vector<CopyRef> copies);
    // An empty `url` copies to the SD card (9A).
    bool StartBackup(const std::string& url, const std::string& key, const User& user, unsigned long long app_id, unsigned version,
                     const std::string& note, int kind = 0);
    bool StartRestore(const std::string& url, const std::string& key, const User& user, unsigned long long app_id,
                      const LibrarySave& copy, const std::string& before_note, int kind = 0);
    // A copy of the SD card over the save; the one it replaces goes to the SD card first.
    bool StartRestoreSd(const User& user, int kind, unsigned long long app_id, const std::string& zip, const std::string& before_note);
    // Every save given, one after the other; `automatic` copies on the SD card keep the newest three.
    struct Item {
        User user;
        int kind = 0;
        unsigned long long app_id = 0;
        unsigned version = 0;
    };
    bool StartBackupAll(const std::string& url, const std::string& key, std::vector<Item> items, const std::string& note, bool automatic);
    // A copy first (the library, or the SD card), then the save is deleted; a failed copy deletes nothing.
    bool StartDelete(const std::string& url, const std::string& key, const User& user, int kind, unsigned long long app_id, unsigned version,
                     const std::string& note);
    View Snapshot();
    bool Busy();
    // At start: a restore cut half way the last time gets the save from before put back, on the
    // thread of the vault. False when there is none.
    bool StartRecover();

private:
    void Run(std::function<void()> work);
    void Done(const std::string& error, bool restore = false);
    void Progress(unsigned long long done, unsigned long long total, Stage stage);
    std::thread m_thread;
    std::mutex m_mutex;
    View m_view;
    bool m_busy = false;
    // kept while NXDock runs; on the thread of the screen only
    std::vector<User> m_users;
    bool m_users_read = false;
    std::map<unsigned long long, std::string> m_names;
};

} // namespace nxdock
