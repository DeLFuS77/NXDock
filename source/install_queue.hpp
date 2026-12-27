// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <atomic>
#include <functional>
#include <condition_variable>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <switch.h>
#include "catalog.hpp"
#include "container_kind.hpp"
#include "verify.hpp"

namespace sphaira::ui {
class ProgressBox;
}

namespace nxdock {

// One file of the library to install: a game, an update or a DLC.
struct InstallJob {
    enum class State { Waiting, Running, Done, Failed, Cancelled };
    // where the file comes from: the library app, the SD card or a USB disk, the computer over
    // the USB cable (NS-USBloader), the computer over MTP, or the game card (14A of groups 3 and 4)
    enum class Origin { Library, File, Usb, Mtp, Card };

    int id = 0;
    std::string game, label, cover, color_key; // as shown: the game, what of it, its picture
    std::string file_id, url, key;             // where it comes from (url is the whole address)
    std::string format;
    Origin origin = Origin::Library;
    std::vector<std::string> parts; // File: the parts of the file in order; Usb and Mtp: its name
    CatalogFile::Kind kind = CatalogFile::Kind::Game;
    u64 title_id = 0;
    u64 size = 0;
    bool nand = false; // to the internal memory (asked first, on the page of the game)
    u32 required_system = 0; // the firmware it needs, from the library (cnmt form), 0 unknown
    bool checked = false;     // the check before installing was shown for it (2A)
    bool reinstall_ok = false; // installed already, the same version: the user chose to install it over
    bool preflighted = false;  // a file: what it needs was read before it was queued
    u32 dlc_needs = 0;         // a DLC: the version of its game it needs (0: any)
    bool dlc_ok = false;       // the game is older than the DLC asks: the user chose to install it anyway
    bool dlc_update_ok = false; // a game whose DLC on the console asks for its update: asked already (#18)
    bool firmware_ok = false; // the user chose to install it although the firmware is older
    std::vector<NcmContentId> repair; // a repair: these damaged parts go, and only what is missing comes
    u32 version = 0;          // an update: its version
    bool downgrade = false;   // an older update in place of the one installed (20A)
    // the original of a merged game, back from the library: its recipe goes once this job is done
    // (not before: a failed install leaves the merged game, which still needs it)
    bool forget_merged = false;
    bool resumable = false;   // a journal is kept, to go on if the console goes off (23A)
    bool resumed = false;     // going on from the journal
    bool before_done = false; // the cheats and mods were looked at and the saves copied (#4)
    State state = State::Waiting;
    std::string error;  // why it failed, as shown
    double seconds = 0; // how long it took
    u64 written = 0;    // bytes installed
    u64 saved = 0;      // bytes not downloaded: the console had them already (16A)
    // an update of a game NXDock merged: merged with it right after it is installed (25G)
    bool merged = false;   // merged with the game
    u64 merge_saved = 0;   // what that saved
    std::string merge_error; // why it was not (the update stays installed, for Compress games)
    // installed, with something to tell (packed as an error): a file some tool changed, which went
    // in because the console has sigpatches (#10)
    std::string notice;
    // a file of the SD card or a USB disk: deleted once it is installed and checked (4A of the test of
    // the new tools); a failed or cancelled install keeps it
    bool delete_after = false;
    bool source_deleted = false; // it was
    bool ticket_only = false;    // the ticket of a content installed, put back (7A)
};

// Reads what each file of the SD card or a USB disk needs (the firmware, and for a DLC the version
// of its game) from its CNMTs, before it is queued: the check before installing then warns of all
// of them at once, instead of one failing half way through the queue. Slow on many files: run it
// on a thread of its own.
void PreflightFiles(std::vector<InstallJob>& jobs);

// What NXDock installed since it was opened, for "Undo what was installed in this session".
struct SessionItem {
    enum class State { Installed, Removing, Removed, Failed };

    int job = 0;
    std::string game, label, format, cover, color_key;
    bool nand = false;
    u64 size = 0;                        // bytes it took
    long long when = 0;                  // when it was installed, seconds since 1970
    std::vector<NcmContentMetaKey> keys; // what it registered
    State state = State::Installed;
    std::string error;                   // why it could not be removed
    std::string notice;                  // installed with a warning: a file some tool changed (#10)
};

// The install queue: one job at a time, on its own thread, while the interface goes on.
// Every job is all or nothing (see yati.cpp); a cancelled or failed one leaves nothing behind.
class InstallQueue {
public:
    // What the running job does now, for the four stages of the queue screen.
    struct Live {
        bool running = false;
        int job = 0;
        int phase = 0;         // ui::ProgressBox::Phase
        u64 net = 0;           // bytes from the network
        u64 source_size = 0;   // bytes of the file in the library
        u64 ready = 0;         // bytes decompressed (or passed on) and hashed
        u64 written = 0;       // bytes written to the SD card
        u64 total = 0;         // bytes the install writes, once known
        u32 checked = 0;       // NCAs whose SHA-256 matched
        u32 ncas = 0;          // NCAs to install
        u64 saved = 0;         // bytes the console had already (16A)
        bool copying_save = false; // the saves go to the library first (18A)
        u64 copy_done = 0, copy_total = 0;
        // installed, now merged with the game (25G): the phase (1 read and measure, 2 compress and
        // write, 3 check), how far, how fast; and what the install itself took
        bool merging = false;
        int merge_phase = 0;
        bool merge_measured = false; // it measured first (two passes): its bar has three steps
        u64 merge_done = 0, merge_total = 0;
        double merge_rate = 0;
        u64 installed_bytes = 0;
        double installed_seconds = 0;
        int threads = -1;      // decompression threads: 3 for NCZBLOCK, 1 solid, 0 none, -1 unknown
        int connections = 0;
        double net_rate = 0, ready_rate = 0, write_rate = 0; // MB/s
        double elapsed = 0;
        bool modified = false; // a file some tool changed, going in with a warning (#10)
    };

    InstallQueue();
    ~InstallQueue();

    // How many connections each download uses (from the speed test), the download-only check for
    // an emulator, and what is done with a file some tool changed (InstallPrefs::modified, #10).
    void SetOptions(int connections, bool download_test, int modified);

    // Adds a job; false if the same file is already waiting or installing.
    bool Add(InstallJob job);
    // Takes a waiting job out, or cancels the one installing.
    void Remove(int id);
    void Clear(); // the finished ones
    // A waiting job goes one place up (-1) or down (1) among those waiting, or first (0) (8A of
    // 01/12). A game still goes before its update and DLC (NextToInstall). False when it cannot.
    bool Move(int id, int where);
    // Puts a failed or cancelled job back in the queue.
    void Retry(int id);
    // Paused, the job installing finishes and the next waits (22A).
    void SetPaused(bool paused);
    bool Paused();

    std::vector<InstallJob> Jobs();
    // Whether a job is so, without copying the jobs (for what is asked every frame).
    template <class F> bool AnyJob(F&& is) {
        std::lock_guard lock(m_mutex);
        for (const auto& j : m_jobs) {
            if (is(j)) return true;
        }
        return false;
    }
    // A copy of the jobs into `out` only when they changed since `seen` (then `seen` is moved on):
    // what the screens show every frame is copied only when something in it changed.
    bool JobsIfChanged(unsigned& seen, std::vector<InstallJob>& out);
    Live GetLive();
    bool Busy();
    int Waiting();
    // Changes when a job ends: the interface reads what is installed again then.
    unsigned Version() const { return m_version.load(); }
    std::map<u64, InstalledState> Installed();
    // Reads what is installed again (after something was taken off the console elsewhere), on a
    // thread of its own: with many games it takes a while, and the screen goes on meanwhile.
    void ReadInstalledAgain();
    bool ReadingInstalled() const { return m_reading.load(); }
    // What the library read as it loaded, at the start, so it is not read twice: taken only while
    // nothing is known here. False when it was not needed.
    bool KnowInstalled(std::map<u64, InstalledState> installed);
    bool KnowsInstalled() const { return m_installed_known.load(); }

    // What was installed in this session, the latest first.
    std::vector<SessionItem> Session();
    // Removes what was installed in this session (those of jobs, or all when empty), on the
    // queue's thread; false while something installs or waits.
    bool StartUndo(std::vector<int> jobs = {});
    bool Undoing();

    // The copy of the saves before a change to a game (18A), set by the interface: the app id,
    // why (0 an update, 1 a repair, 2 a removal, 3 going back), the version it goes to, the one
    // installed now and the progress. Empty when it went well or was not needed.
    using SaveCopy = std::function<std::string(u64 app, int why, u32 to, u32 current, std::function<void(u64, u64)> progress)>;
    void SetSaveCopy(SaveCopy fn);
    // Before an update (19A): what of the cheats and mods stops working with the new version, as
    // text for the question; empty when nothing does (or it cannot be told).
    using ModsCheck = std::function<std::string(u64 app, u32 from, u32 to)>;
    void SetModsCheck(ModsCheck fn);
    // A copy that failed waits for the user: go on without it, or not.
    struct Ask {
        bool waiting = false;
        std::string game, error; // the error packed (errors.hpp); for the mods, what stops working
        int why = 0;             // as SaveCopy's; 10: cheats and mods that stop working
        u64 app = 0;
    };
    Ask PendingAsk();
    void Answer(bool go_on);

    // Checks every part of a game on the queue's thread; false while something installs.
    struct VerifyView {
        // the game checked: there is one check at a time, asked for by a page, a dialog or the
        // library's round, and each of them reads only its own
        u64 app = 0;
        bool running = false, done = false;
        u64 bytes_done = 0, bytes = 0;
        u32 parts_done = 0, parts = 0;
        Result rc = 0;
        std::vector<VerifiedContent> result;
    };
    bool StartVerify(u64 app_id);
    VerifyView GetVerify();
    void CancelVerify();

private:
    void Run();
    void RunJob(InstallJob& job);
    void RunUndo();
    void RunVerify();
    bool CopyBefore(u64 app, int why, u32 to, const std::string& game);
    bool AskAbout(const Ask& ask);
    bool ModsBefore(u64 app, u32 to, const std::string& game);

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_quit = false;
    std::vector<InstallJob> m_jobs;
    int m_next_id = 1;
    int m_connections = 4;
    bool m_download_test = false;
    int m_modified = 1;     // InstallPrefs::modified
    int m_run_modified = 1; // that of the job installing
    bool m_paused = false;
    std::atomic<unsigned> m_version{0};
    unsigned m_jobs_rev = 0; // each change of m_jobs, under m_mutex
    std::atomic<bool> m_reading{false};
    std::thread m_read_thread;
    std::map<u64, InstalledState> m_installed;
    std::atomic<bool> m_installed_known{false}; // read at least once
    std::vector<SessionItem> m_session;
    std::vector<int> m_undo_jobs;
    bool m_undo = false, m_undoing = false;
    u64 m_verify_app = 0;
    bool m_verify = false, m_verifying = false, m_verify_done = false;
    Result m_verify_rc = 0;
    VerifyProgress m_verify_progress;
    std::vector<VerifiedContent> m_verify_result;
    SaveCopy m_save_copy;
    ModsCheck m_mods_check;
    Ask m_ask;
    bool m_answered = false, m_go_on = false;
    std::atomic<bool> m_copying{false};
    // the merge after an install (25G)
    void MergeAfter(InstallJob& job, const std::vector<NcmContentMetaKey>& keys);
    std::atomic<bool> m_merge_stop{false};
    bool m_merging = false;
    int m_merge_phase = 0;
    bool m_merge_measured = false;
    u64 m_merge_done = 0, m_merge_total = 0, m_merge_sample = 0;
    double m_merge_t = 0, m_merge_rate = 0;
    u64 m_installed_bytes = 0;
    double m_installed_seconds = 0;
    std::atomic<u64> m_copy_done{0}, m_copy_total{0};

    // the running job
    sphaira::ui::ProgressBox* m_box = nullptr;
    int m_running = 0;
    u64 m_source_size = 0;
    double m_started = 0;
    // rates, sampled by GetLive
    double m_sample_t = 0;
    u64 m_sample_net = 0, m_sample_ready = 0, m_sample_written = 0;
    double m_rate_net = 0, m_rate_ready = 0, m_rate_written = 0;
};

// The journal of the install that was cut by the console going off (23A): resume.hpp.
struct ResumeState;
constexpr const char* kResumeDir = "sdmc:/switch/NXDock/resume";
// The jobs of a journal: the one cut, then those that waited (the key is the library's, given).
std::vector<InstallJob> ResumeJobs(const ResumeState& state, const std::string& key);
// Every placeholder of a journal deleted, and the journal: nothing is left.
void DiscardResume(const ResumeState& state);
// The placeholders (hexadecimal) of the journal in one storage: never cleaned (24A).
std::set<std::string> ResumePlaceholders(bool sd);
// Leaving NXDock for another app (22A of groups 3 and 4): once the queue has stopped, a journal
// with what was installing and waiting (those that can go on: from the library or a disk) and no
// part, so the next NXDock asks to go on. False when none can.
bool KeepForLater(const std::vector<InstallJob>& jobs);
// Whether a journal was written by KeepForLater (another app was opened), not by the console going off.
bool KeptForLater(const ResumeState& state);

// The install or check was cancelled by the user.
bool IsCancelled(unsigned rc);

// The message shown for a failed install, in the console language.
// Packed as errors.hpp says (PackError): title, what happened, what to do and the code.
std::string InstallErrorText(unsigned rc, unsigned long long needed, unsigned firmware, long long free_bytes, bool nand = false,
                             bool install = true);

} // namespace nxdock
