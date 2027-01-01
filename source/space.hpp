// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace nxdock {

// Space and dumps (8A of the visual test of phases 9 to 15). Everything that writes runs on a
// thread of its own and is asked for first on the screen; the internal memory always asks.
struct InstalledApp {
    unsigned long long app_id = 0;
    std::string name;
    unsigned long long sd_bytes = 0, nand_bytes = 0;
    bool archived = false; // a record without content: archived from the HOME menu or here
    bool hidden = false;   // installed with its game, but without a record: the HOME menu does not show it
    long long idle_minutes = -1; // since it was last played (-1: never, or unknown)
    long long play_minutes = -1; // how long it was played, all told (-1: unknown)
    int launches = -1;           // how many times it was opened (-1: unknown)
    struct Content {
        unsigned long long id = 0;
        unsigned version = 0;
        unsigned char type = 0; // NcmContentMetaType
        bool nand = false;
        unsigned long long bytes = 0;
        unsigned required = 0; // a DLC: the version of its game it needs (0: any)
    };
    std::vector<Content> contents;
    unsigned long long Bytes() const { return sd_bytes + nand_bytes; }
};

// An installed content as an NSP made as it is read (the dumps, and the Installed games folder of
// MTP, 8A of the new tools): its size and a reader. Null when it cannot be read. ncm must be open.
struct InstalledNsp {
    unsigned long long size = 0;
    std::function<bool(unsigned long long, void*, size_t)> read;
};
std::shared_ptr<InstalledNsp> OpenInstalledNsp(unsigned long long id, unsigned version, unsigned char type, bool nand);

// Where a content is.
enum class ContentPlace { Sd, Internal, Card };
// The version of an installed game or update as it shows it (1.2.0), read from its control data;
// empty when it cannot be read. For the names of the dumps.
std::string ShownVersion(unsigned long long id, unsigned version, unsigned char type, ContentPlace where);

// The game card (14A of the visual test of groups 3 and 4): whether one is in, what it holds (its
// game, and the update and DLC it brings, with their sizes) and its name; and its secure
// partition as an NSP made as it is read, to install from it. Null without a card.
bool GameCardInserted();
// The handle of the game card in: another with every card put in, 0 without one. A card taken out
// and another put in between two looks is told apart by it.
unsigned GameCardHandle();
struct GameCard {
    bool ok = false;            // read
    unsigned long long app = 0; // its game
    std::string name;
    std::vector<InstalledApp::Content> contents; // the game first, then its update, then its DLC
    unsigned long long Bytes() const;
};
GameCard ReadGameCard();
std::shared_ptr<InstalledNsp> OpenGameCardNsp();

// What "Clean leftovers" would remove: contents no title refers to, and tickets of titles that
// are not on the console in any way (archived games keep theirs).
struct Leftovers {
    int contents = 0, tickets = 0;
    int placeholders = 0; // unfinished installs of other installers (24A); never those NXDock can go on with
    int addons = 0;       // updates and DLC whose game is not on the console, nor in its records
    int personal = 0;     // of the tickets, those personal (bought with an account); saved to the SD card first
    unsigned long long bytes = 0; // all of it
    bool Any() const { return contents || tickets || placeholders || addons; }
};

// A ticket of the console (6A): its rights id, and whether it is personal (else common).
struct TicketId {
    unsigned char rights[16] = {};
    bool personal = false;
};
// Where the tickets are saved before they are deleted: sdmc:/switch/NXDock/tickets/<rights id>.tik
// (and .cert when the console gives its certificate).
constexpr const char* kTicketsDir = "sdmc:/switch/NXDock/tickets";
// Every ticket of the console, common and personal; false when it could not be read.
bool ListTickets(std::vector<TicketId>& out);
// The tickets of a game, its updates and its DLC (7A).
std::vector<TicketId> TicketsOf(unsigned long long app);
// Saves each ticket to kTicketsDir, then deletes those saved; one whose copy fails stays. How many
// went; `kept` says how many stayed.
int SaveAndDeleteTickets(const std::vector<TicketId>& tickets, int* kept = nullptr);
// The games the console has a record of (installed or archived); empty when ns does not answer.
std::set<unsigned long long> AppRecords();

// The free space of the SD card and the internal memory, and their size.
struct Storage {
    long long sd_free = -1, sd_total = -1, nand_free = -1, nand_total = -1;
};

// The games that free at least `needed` bytes of the SD card when archived: the ones played least
// lately first (never played before all), the largest first among equals. The suggestion of the
// planner ("this queue needs X GB: archive these"). Tested on the computer.
std::vector<int> PlanArchive(const std::vector<InstalledApp>& apps, unsigned long long needed, bool nand);

// How a game was played, by every user of the console (pdm): -1 (0 for last_played) when unknown.
struct PlayStats {
    long long idle_minutes = -1; // since it was last played
    long long play_minutes = -1; // how long it was played, all told
    int launches = -1;           // how many times it was opened
    long long last_played = 0;   // when it was last played, seconds since 1970 (UTC)
};
// Of each of `apps`; empty when pdm does not answer, cut short once `stop` is set. On the console.
std::map<unsigned long long, PlayStats> ReadPlayStats(const std::vector<unsigned long long>& apps, const std::atomic<bool>* stop = nullptr);

class Space {
public:
    enum class Task { None, Scan, Clean, Archive, Move, Dump, Remove, Tickets, Home };
    struct View {
        Task task = Task::None;
        bool scanned = false;
        std::vector<InstalledApp> apps;
        Leftovers leftovers;
        Storage storage;
        unsigned long long done = 0, total = 0;
        std::string current;  // what is being worked on
        std::string error;    // packed; empty when it went well
        int finished = 0;
        Task last = Task::None;
        bool card = false;    // a game card is in
        int names_done = 0, names_total = 0; // the names read after the scan (NameLater)
        std::string card_name;
        unsigned long long card_bytes = 0;
        int tickets_all = -1; // every ticket of the console, at the last scan (6A)
        int tickets_done = 0, tickets_kept = 0; // the last Tickets task: deleted, and kept as their copy failed
        int home_done = 0, home_total = 0;      // the last Home task: games put back on the HOME menu, of how many
        // a Remove task: the game at work (its saves being copied, or its contents going), which of
        // how many, and the games already gone (out of the list at once, until the next scan)
        unsigned long long remove_app = 0;
        int remove_index = 0, remove_count = 0;
        bool remove_saving = false;
        std::vector<unsigned long long> removed;
        // the last Remove task: stopped before a game (Cancel), and every game it took off
        bool remove_cancelled = false;
        std::vector<unsigned long long> removed_done;
    };

    ~Space();
    bool Busy();
    View Snapshot();

    bool StartScan();
    bool StartClean();
    bool StartArchive(std::vector<unsigned long long> apps);
    bool StartMove(unsigned long long app, bool to_nand);
    // Takes contents of a game off the console (In the console, of the Installed tab): its updates
    // and DLC first, the game last; the saves stay. The game too means all of it goes.
    // `before`, when given, runs before a game itself goes (its saves copied, 3A); an error stops there.
    // `after`, when given, runs once a game itself is gone (its mods and its tickets, 7A).
    bool StartRemove(unsigned long long app, std::vector<InstalledApp::Content> items,
                     std::function<std::string(unsigned long long)> before = {}, std::function<void(unsigned long long)> after = {});
    // Several games (In the console, marked with X): each with what of it goes.
    bool StartRemove(std::vector<std::pair<unsigned long long, std::vector<InstalledApp::Content>>> games,
                     std::function<std::string(unsigned long long)> before = {}, std::function<void(unsigned long long)> after = {});
    // Deletes tickets (6A), each saved to the SD card first; one whose copy fails stays.
    bool StartDeleteTickets(std::vector<TicketId> tickets);
    // Puts games installed in full but not on the HOME menu back in its list (their records): only
    // that list changes. Each game with its newest update and its DLC; it stops at the first the
    // console turns down. Nothing is done when a list of what is installed cannot be read.
    bool StartRestoreHome(std::vector<unsigned long long> apps);
    // A dump to the library app (PUT /install/upload/{name}): an installed content, or the game
    // card (its secure partition), as an NSP.
    // 11A of 01/12: with a `folder` it goes there as an NSP (in parts on a FAT32 USB disk) instead;
    // to the library, `compress` asks it to make an NSZ of it once it arrives.
    struct DumpTo {
        std::string folder;
        bool fat32 = false, compress = false;
    };
    bool StartDump(const std::string& url, const std::string& key, unsigned long long content_id, unsigned version, unsigned char type,
                   bool nand, const std::string& name, const DumpTo& to);
    bool StartCardDump(const std::string& url, const std::string& key, const std::string& name, const DumpTo& to);
    void Cancel() { m_cancel = true; }
    // NXDock closes: what runs is cancelled, and what is installed is not read to its end (#25).
    void Close() { m_closing = m_cancel = true; }

private:
    void Run(Task task, std::function<std::string()> work);
    void Progress(unsigned long long done, unsigned long long total, const std::string& current = {});
    void ScanNow();
    // The names of the games, read after the scan on a thread of their own, and kept: with many
    // games, reading each name takes long, and the screen answers meanwhile.
    void NameLater();
    std::map<unsigned long long, std::string> m_names;
    std::thread m_name_thread;
    std::atomic<bool> m_naming{false};
    std::thread m_thread;
    std::mutex m_mutex;
    View m_view;
    bool m_busy = false;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_closing{false};
};

} // namespace nxdock
