// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "console_facts.hpp"

namespace nxdock {

using u64 = std::uint64_t;
using u32 = std::uint32_t;

// A file of the library app: the game, an update or a DLC.
struct CatalogFile {
    enum class Kind { Game, Update, Dlc };
    std::string id, name, dlc_name, format, url;
    std::string storage; // how it keeps its NCA files, as the library tells: plain, blocks, solid, nczsect2, nczsect3
    Kind kind = Kind::Game;
    u64 title_id = 0;
    u32 version = 0;
    u64 size = 0;
    u32 required_system = 0;
};

// What the console has of a game now.
struct InstalledState {
    bool base = false;
    u32 patch = 0; // version of the update installed, 0 without one
    // of the game itself: 0 as Nintendo ships most, above it when an update is merged into it
    u32 version = 0;
    std::set<u64> dlc;
    bool base_nand = false; // the game is in the internal memory (an update goes there too)
    u32 dlc_needs = 0;      // the newest version of the game its DLC here ask for (0: any) (#18)

    // the version the console runs: of the update, or of the game that holds it
    u32 Version() const { return patch > version ? patch : version; }
};

// A game of the library with its files, and what the console has of it.
struct Game {
    std::string key, name, cover; // cover: the address of its picture in the app
    u64 title_id = 0;
    long long added = 0; // when its newest file came to the library, seconds since 1970 (0: unknown)
    std::vector<CatalogFile> files;
    InstalledState installed;

    const CatalogFile* Base() const;
    const CatalogFile* NewestUpdate() const;
    std::vector<const CatalogFile*> Dlc() const;
    // how many DLC files, without making the list (called for every game when counting)
    size_t DlcCount() const;
    bool UpdateAvailable() const;
    bool MissingDlc() const;
    u64 SizeOfAll() const;
};

// The files of a game to mark for installing, as what it lacks on the console: the game when it is
// not there, its newest update when newer, the DLC not installed. `pick`, as chosen in the wizard:
// 0 all that, 1 only the game, 2 the game and its update.
std::vector<char> PicksOf(const Game& g, int pick);

// The catalog of the library and what is installed, read on a thread of its own.
class Catalog {
public:
    enum class State { Empty, Loading, Ready, Failed };

    ~Catalog();
    // ends a load under way
    void Stop();
    void Load(const std::string& url, const std::string& key);
    State GetState() const { return m_state.load(); }
    std::string Error();
    // Says when a load brought a new list.
    unsigned Version() const { return m_version.load(); }
    // The games of the newest load, handed over once: false, and `out` left alone, when they were
    // taken already. No copy is kept here: a library of 15 000 games takes some 20 MB, and opened
    // from the Album NXDock has 226 MB for everything.
    bool TakeGames(std::vector<Game>& out);
    // What the console had installed when those games were read, handed over once.
    std::map<u64, InstalledState> TakeInstalled();
    // Stops a load that waits on the library; what was shown stays.
    void Cancel() { m_cancel = true; }
    // The language changed (#16): the catalog is asked again in the new one, the games on screen
    // staying until it comes (Stale() and Error() tell it did not). False while a load goes on.
    bool Relanguage(const std::string& url, const std::string& key);
    // The library is still preparing its catalog (a large one, the first time): how far it is.
    bool Preparing(int& done, int& total) const {
        done = m_done.load();
        total = m_total.load();
        return m_preparing.load();
    }
    // The games shown are the list kept on the SD card, the library did not give a new one.
    bool Stale() const { return m_stale.load(); }
    // The library was still reading the names of the language asked: asked again a bit later (#16).
    bool NamesLater() const { return m_names_later.load(); }
    // The last load failed because the library did not answer at all (asleep, off, another
    // network): the moment to offer waking its computer.
    bool Unreachable() const { return m_unreachable.load(); }
    // The MAC address the library told in its newest catalog, given once (wake.hpp); false when
    // there is nothing new.
    bool TakeWake(std::string& mac);

private:
    void Run(std::string url, std::string key, std::string lang, bool again);
    void Publish(std::vector<Game> games);

    std::thread m_thread;
    std::atomic<bool> m_cancel{false}, m_preparing{false}, m_stale{false}, m_names_later{false}, m_unreachable{false};
    std::atomic<int> m_done{0}, m_total{0};
    std::atomic<State> m_state{State::Empty};
    std::atomic<unsigned> m_version{0};
    std::mutex m_mutex;
    std::vector<Game> m_games; // until TakeGames
    bool m_games_new = false;
    std::map<u64, InstalledState> m_installed; // until TakeInstalled
    std::string m_error;
    bool m_relanguage = false; // the load being started is Relanguage's
    std::string m_wake;         // the MAC address of the newest catalog, until TakeWake
    bool m_wake_new = false;
};

// Reads the catalog JSON of the app; false when it is not one. `names_later`, when given, says the
// app answered "language": "" (it is still reading the names of the language asked). Tested on the
// computer.
bool ParseCatalog(const std::string& json, std::vector<Game>& out, bool* names_later = nullptr, std::string* wake = nullptr);

// A file the library sends from the web ("Send to console"); the console asks before installing.
// Or, with "action":"remove", a game the library asks to remove: title_id is its application
// (base game) and game its name; the console asks first, and its update and DLC go with it.
struct PushItem {
    std::string id, file_id, url, game, kind, format, name, from;
    std::string action = "install"; // "install" (also when the app sends none) or "remove"
    u64 title_id = 0;
    u32 version = 0;
    u64 size = 0;
    bool asked = false; // a game the child asked for, accepted in the library (parental controls)
    bool Remove() const { return action == "remove"; }
};
// Reads the answer of /install/push/wait; false when it is not one. An install needs a path of
// the app, a remove a title ID; an action not known is left out. Tested on the computer.
bool ParsePush(const std::string& json, std::vector<PushItem>& out);
// The body of /install/push/answer: the id of what was sent, whether the user accepted it and,
// for a remove accepted or a game not there, what became of it ("removed", "failed", "missing";
// empty: none). Tested on the computer.
std::string PushAnswerJson(const std::string& id, bool accepted, const std::string& result = {});

// One content on the console, for the inventory shared with the app (only when the user agrees).
struct InstalledContent {
    u64 title_id = 0;
    unsigned char type = 0; // NcmContentMetaType: 0x80 game, 0x81 update, 0x82 DLC
    u32 version = 0;
    bool nand = false;
};
// How long an installed game was played, by every user of the console, for the inventory.
struct PlayEntry {
    u64 title_id = 0;
    long long minutes = 0, launches = 0;
    long long last_played = 0; // seconds since 1970 (UTC); 0 unknown
};
// The body of /install/inventory: "items", then "console" and "play" when given (an app that
// does not know them reads "items" as before). Tested on the computer.
std::string InventoryJson(const std::vector<InstalledContent>& items, const ConsoleFacts* console = nullptr,
                          const std::vector<PlayEntry>* play = nullptr);

// Every entry of a list the system gives by pages: ask(from, page, count, &given) fills `page` with the
// entries after the first `from`, and is false when it fails; each(entry) takes them one by one. A page
// that comes short is the last one.
template <typename Entry, size_t N, typename Ask, typename Each>
void EachOfPages(Entry (&page)[N], Ask ask, Each each) {
    for (int from = 0, given = 0; ask(from, page, int(N), &given) && given > 0; from += given) {
        for (int i = 0; i < given && i < int(N); i++) each(page[i]);
        if (given < int(N)) return;
    }
}

// What the console has installed, by application id; with list, every content too.
std::map<u64, InstalledState> ReadInstalled(std::vector<InstalledContent>* list = nullptr);

// The newest version of game `app` that its DLC on the console ask for (0: none asks), and in `have`
// the version of the game and its update there. A DLC asking for more makes the console offer the
// update each time the game starts, even without network (#18).
u32 DlcNeedsOnConsole(u64 app, u32* have = nullptr);
// Writes again the records of the DLC of game `app` that ask for a newer version of it than the
// console has (only DLC `only` when it is not 0), asking for the version it has: the console then
// stops offering the update each time the game starts. Their files are not touched. Logged;
// returns how many were written (#18).
int LowerDlcRequired(u64 app, u64 only = 0);

// The game of a content: itself, the game of an update (…800) or of a DLC (…1000 and after).
inline u64 InstalledGameOf(u64 id, std::uint8_t type) {
    if (type == 0x82) return (id - 0x1000) & ~u64(0xFFF); // NcmContentMetaType_AddOnContent
    return id & ~u64(0xFFF);
}

// Whether the console keeps the request of an update for game `app`: while it does, it offers the
// update each time the game starts, even offline (#18).
bool UpdateRequested(u64 app);
// Takes back those requests, for these games; logged. Returns how many were taken back.
int WithdrawUpdateRequests(const std::set<u64>& apps);

// The whole inventory as it is now: what is installed, what the console is (ReadConsoleFacts)
// and how long each game was played (ReadPlayStats). On the console; it asks the system for a
// while, so it is read on the thread of Push.
std::string ReadInventory(const SystemInfo& sys);

} // namespace nxdock
