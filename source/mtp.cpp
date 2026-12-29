// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// MTP with NXDock's own responder (mtp_proto.cpp, mtp_usb.cpp). The way a file dropped in an
// install folder becomes a stream for the install core follows Sphaira's haze_helper.cpp
// (GPL-3.0).
#include "mtp.hpp"
#include "mtp_more.hpp"

#include "defines.hpp"
#include "file_source.hpp"
#include "fileops.hpp"
#include "i18n_more.hpp"
#include "log.hpp"
#include "mtp_pipe.hpp"
#include "memwatch.hpp"
#include "net.hpp"
#include "mtp_session_files.hpp"
#include "stream_head.hpp"
#include "ui/progress_box.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

#include "mtp_storage.hpp"
#include "mtp_usb.hpp"

#include <switch.h>

#include <atomic>
#include <thread>

namespace nxdock {
namespace {

// A stream source over the pipe (the core reads it once, in order, and may skip forward).
class PipeSource final : public sphaira::yati::source::Base {
public:
    PipeSource(std::shared_ptr<Pipe> pipe, sphaira::ui::ProgressBox* box) : m_pipe(std::move(pipe)), m_box(box) {}
    bool IsStream() const override { return true; }
    void SignalCancel() override { m_pipe->Break(); }
    Result Read(void* buf, s64 off, s64 size, u64* bytes_read) override {
        auto out = static_cast<unsigned char*>(buf);
        *bytes_read = 0;
        // the start again (its kind was told from it, then the container reads it): from what is kept (#6)
        if (size > 0 && off < m_offset) {
            const size_t n = m_head.Serve(off, out, size_t(size));
            out += n;
            off += s64(n);
            size -= s64(n);
            *bytes_read += n;
        }
        R_UNLESS(size <= 0 || off >= m_offset, Result_StreamBadSeek);
        std::vector<unsigned char> skip;
        while (size > 0) {
            if (m_box && m_box->Cancelled()) {
                m_pipe->Break();
                R_THROW(Result_TransferCancelled);
            }
            size_t got;
            if (off > m_offset) {
                skip.resize(size_t(std::min<s64>(off - m_offset, 1024 * 1024)));
                got = m_pipe->Pop(skip.data(), skip.size());
                if (!got) R_THROW(Lost());
                m_head.Keep(m_offset, skip.data(), got);
            } else {
                got = m_pipe->Pop(out, size_t(size));
                if (!got) R_THROW(Lost());
                m_head.Keep(m_offset, out, got);
                out += got;
                off += s64(got);
                size -= s64(got);
                *bytes_read += got;
            }
            m_offset += s64(got);
            if (m_box) m_box->AddNet(got);
        }
        R_SUCCEED();
    }

private:
    // the file ended before its end, or the computer went: told as a copy from the computer that
    // stopped, not as the network (#6)
    Result Lost() {
        log_write("[MTP] the copy stopped after %llu bytes%s\n", (unsigned long long)m_pipe->Received(), m_pipe->Broken() ? "" : " (the file ended)");
        return Result_CableLost;
    }

    std::shared_ptr<Pipe> m_pipe;
    sphaira::ui::ProgressBox* m_box;
    s64 m_offset = 0;
    StreamHead m_head; // the first 64 KB, to be read again
};

std::mutex g_mutex;
std::function<bool(InstallJob)> g_enqueue;
std::function<bool()> g_busy;
std::shared_ptr<Pipe> g_pipe;     // the file arriving
std::shared_ptr<Pipe> g_handed;   // given to the queue, until the job takes it
std::string g_path;               // the path of the file arriving, inside its install folder
MtpView g_view;
std::atomic<bool> g_running{false};
mtp::UsbTransport* g_usb = nullptr;
constexpr size_t kNandStorage = 1; // the folder of the internal memory, second in the list of Start

} // namespace

std::unique_ptr<sphaira::yati::source::Base> MtpStreamSource(sphaira::ui::ProgressBox* box) {
    std::lock_guard lock(g_mutex);
    if (!g_handed) return nullptr;
    auto source = std::make_unique<PipeSource>(g_handed, box);
    g_handed.reset();
    return source;
}

void MtpJobEnded(bool ok, const std::string& error) {
    std::lock_guard lock(g_mutex);
    if (ok) {
        g_view.done++;
    } else {
        g_view.failed++;
        g_view.last_error = error;
    }
    // anything left of the file is not wanted any more. An install that ended well takes the rest
    // and drops it, so the computer is told the copy went well (an XCI not trimmed brings GBs of
    // padding after the last NCA); one that failed breaks it, and the computer is told it failed
    if (g_pipe) {
        if (ok) g_pipe->Finish();
        else g_pipe->Break();
    }
    // a job that ended before it took its file (it stopped before the install) leaves no file
    // waiting for it: the next one the computer sends is not refused as busy
    if (g_handed) {
        g_handed->Break();
        g_handed.reset();
    }
}

void MtpJobDropped() {
    std::lock_guard lock(g_mutex);
    if (g_pipe) g_pipe->Break();
    if (g_handed) {
        g_handed->Break();
        g_handed.reset();
    }
}

void MtpAllowNand(bool on) {
    {
        std::lock_guard lock(g_mutex);
        if (g_view.nand_allowed == on) return;
        g_view.nand_allowed = on;
    }
    // the folder of the internal memory shows up on the computer only while it is allowed (#21):
    // told at once, so the cable does not have to be plugged again
    if (g_running && g_usb) g_usb->Event(on ? mtp::EventStoreAdded : mtp::EventStoreRemoved, mtp::StorageId(kNandStorage));
}

namespace {

// An install folder: a game file dropped there goes to the install queue as it arrives. The files
// copied in this session stay listed until it ends, as the computer expects to find them. A folder
// dragged there is made only in that list, nothing on the card: the games in it, at any depth, go
// to the queue one after another as the computer sends them, and what is not a game is taken and
// dropped.
class InstallStorage final : public mtp::Storage {
public:
    InstallStorage(std::string description, bool nand) : m_description(std::move(description)), m_nand(nand) {}
    bool Hidden() const override {
        std::lock_guard lock(g_mutex);
        return m_nand && !g_view.nand_allowed;
    }
    std::string Description() const override { return m_description; }
    void Space(uint64_t& total, uint64_t& free) override {
        total = free = 0;
        NcmContentStorage cs{};
        if (R_SUCCEEDED(ncmOpenContentStorage(&cs, m_nand ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard))) {
            s64 t = 0, f = 0;
            ncmContentStorageGetTotalSpaceSize(&cs, &t);
            ncmContentStorageGetFreeSpaceSize(&cs, &f);
            total = uint64_t(t);
            free = uint64_t(f);
            ncmContentStorageClose(&cs);
        }
    }
    bool List(const std::string& dir, std::vector<mtp::Entry>& out) override {
        std::lock_guard lock(g_mutex);
        if (!m_files.HasDir(dir)) return false;
        // the file arriving now shows while it arrives
        const bool arriving = g_pipe && !g_path.empty();
        if (arriving && mtp::DirName(g_path) == dir) out.push_back({mtp::BaseName(g_path), false, g_view.size, 0});
        // and the ones copied before in this session, already installed or failed, and the folders
        m_files.List(dir, out, arriving ? g_path : std::string(), true);
        return true;
    }
    bool Stat(const std::string& path, mtp::Entry& out) override {
        std::lock_guard lock(g_mutex);
        if (g_pipe && g_path == path) {
            out = {mtp::BaseName(path), false, g_view.size, 0};
            return true;
        }
        return m_files.Stat(path, out);
    }
    std::unique_ptr<mtp::Source> Open(const std::string&) override { return nullptr; }
    std::unique_ptr<mtp::Sink> Create(const std::string& path, uint64_t size, bool& busy) override {
        busy = false;
        const std::string name = mtp::BaseName(path);
        const std::string format = GameFormat(name);
        const auto kind = mtp::InstallKindOf(path, format);
        if (kind == mtp::InstallKind::Refuse) return nullptr;
        {
            std::lock_guard lock(g_mutex);
            if (m_nand && !g_view.nand_allowed) return nullptr;
            if (!m_files.HasDir(mtp::DirName(path)) || m_files.HasDir(path)) return nullptr;
        }
        // not a game, in a folder dragged here (a text, a picture): taken and dropped, even while
        // the queue is busy, so the copy of the folder goes on
        if (kind == mtp::InstallKind::Ignore) return std::make_unique<DropSink>(this, path, size);
        auto pipe = std::make_shared<Pipe>();
        {
            std::lock_guard lock(g_mutex);
            // one file at a time, and only when the queue is free: the computer waits and retries
            if (g_pipe || g_handed || (g_busy && g_busy())) {
                busy = true;
                return nullptr;
            }
            g_pipe = pipe;
            g_handed = pipe;
            g_path = path;
            g_view.file = name;
            g_view.size = size;
            g_view.received = 0;
        }
        InstallJob job;
        job.game = name;
        job.label = m_nand ? TrM().mtp_to_nand : TrM().mtp_to_sd;
        job.format = format;
        job.origin = InstallJob::Origin::Mtp;
        job.parts = {path};
        job.file_id = "mtp:" + path;
        job.size = size;
        job.nand = m_nand;
        job.color_key = path;
        // the install starts with the first bytes of the file, not when the computer announces it:
        // a computer may announce a file again, or reconnect, before it sends it (#6)
        return std::make_unique<PipeSink>(this, pipe, std::move(job), path);
    }
    // a folder dragged from the computer: only listed for the session, nothing is written
    bool MakeDir(const std::string& path) override {
        std::lock_guard lock(g_mutex);
        if (m_nand && !g_view.nand_allowed) return false;
        return m_files.AddDir(path);
    }
    // A file copied before is only taken off the list (it was installed, or failed, and is kept
    // nowhere): the computer can then copy it again in its place. The one arriving stays, and so
    // does the folder it is in.
    bool Remove(const std::string& path, bool dir) override {
        std::lock_guard lock(g_mutex);
        if (g_pipe && (g_path == path || (dir && g_path.rfind(path + "/", 0) == 0))) return false;
        if (dir) return m_files.HasDir(path) && m_files.Remove(path);
        m_files.Remove(path);
        return true;
    }
    bool Rename(const std::string& from, const std::string& to) override {
        std::lock_guard lock(g_mutex);
        if (g_pipe && (g_path == from || g_path == to || g_path.rfind(from + "/", 0) == 0)) return false;
        return m_files.Rename(from, to);
    }
    // a new session with a computer: it starts with the folder empty
    void ClearSession() {
        std::lock_guard lock(g_mutex);
        m_files.Clear();
    }

private:
    // a file that is not a game, in a folder dragged here: read and dropped, then listed as the
    // others for the rest of the session
    class DropSink final : public mtp::Sink {
    public:
        DropSink(InstallStorage* owner, std::string path, uint64_t size) : m_owner(owner), m_path(std::move(path)), m_size(size) {}
        bool Write(const void*, size_t) override { return true; }
        bool Close(bool ok) override {
            if (m_closed) return ok;
            m_closed = true;
            // no name in the log: a folder is often named after its game (#4)
            log_write("[MTP] a file in a folder that is not a game was left out (%llu bytes)\n", (unsigned long long)m_size);
            std::lock_guard lock(g_mutex);
            m_owner->m_files.Add(m_path, m_size);
            return ok;
        }

    private:
        InstallStorage* m_owner;
        std::string m_path;
        uint64_t m_size;
        bool m_closed = false;
    };

    // the data of the file, into the pipe the install reads
    class PipeSink final : public mtp::Sink {
    public:
        PipeSink(InstallStorage* owner, std::shared_ptr<Pipe> pipe, InstallJob job, std::string path)
            : m_owner(owner), m_pipe(std::move(pipe)), m_job(std::move(job)), m_name(std::move(path)), m_size(m_job.size) {}
        ~PipeSink() override {
            if (m_pipe) Close(false);
        }
        size_t Room(unsigned wait_ms) override {
            // before the first bytes the install is not started: nothing to wait for
            if (!m_started || !m_pipe) return SIZE_MAX;
            return m_pipe->Room(wait_ms);
        }
        bool Write(const void* data, size_t size) override {
            if (!m_queued) {
                m_queued = true;
                if (!g_enqueue || !g_enqueue(std::move(m_job))) {
                    Release();
                    return false;
                }
                m_started = true;
            }
            if (!m_pipe->Push(data, size)) return false;
            std::lock_guard lock(g_mutex);
            g_view.received = m_pipe->Received();
            return true;
        }
        bool Close(bool ok) override {
            if (!m_pipe) return ok;
            if (!m_started) {
                // announced and never sent (or with no bytes): no install was started, nothing failed
                Release();
                return ok;
            }
            if (ok) m_pipe->Close();
            else m_pipe->Break();
            // how long the cable was not read because the install was behind: a computer may give
            // up a copy whose device stops answering for a few seconds
            const auto w = m_pipe->Waited();
            log_write("[MTP] the install was behind %llu times, %llu ms in all, %llu ms at most (%llu KB read slowly meanwhile); "
                      "the copy waited for it %llu times, %llu ms in all, %llu ms at most\n",
                      (unsigned long long)w.behind_count, (unsigned long long)w.behind_total_ms, (unsigned long long)w.behind_longest_ms,
                      (unsigned long long)(w.slow_bytes / 1024), (unsigned long long)w.count, (unsigned long long)w.total_ms,
                      (unsigned long long)w.longest_ms);
            std::lock_guard lock(g_mutex);
            if (g_pipe == m_pipe) {
                g_pipe.reset();
                g_path.clear();
                g_view.file.clear();
            }
            m_pipe.reset();
            // it stays listed for the rest of the session
            m_owner->m_files.Add(m_name, m_size);
            return ok;
        }

    private:
        // the file is let go without an install: another one may be announced
        void Release() {
            std::lock_guard lock(g_mutex);
            if (g_pipe == m_pipe) {
                g_pipe.reset();
                g_path.clear();
                g_view.file.clear();
            }
            if (g_handed == m_pipe) g_handed.reset();
            m_pipe.reset();
        }

        InstallStorage* m_owner;
        std::shared_ptr<Pipe> m_pipe;
        InstallJob m_job;
        std::string m_name; // its path in the install folder
        uint64_t m_size;
        bool m_queued = false, m_started = false;
    };

    std::string m_description;
    bool m_nand;
    mtp::SessionFiles m_files; // under g_mutex
};

std::thread g_thread;
// the console stays awake while MTP runs, without the fast CPU (#21)
std::optional<net::Awake> g_awake;
std::optional<memwatch::Task> g_memory; // the most memory MTP took, to memory.log when it stops
bool g_ncm = false;

} // namespace

bool MtpStart(std::function<bool(InstallJob)> enqueue, std::function<bool()> queue_busy, int units) {
    if (g_running) return true;
    {
        std::lock_guard lock(g_mutex);
        g_enqueue = std::move(enqueue);
        g_busy = std::move(queue_busy);
        g_view = MtpView{};
    }
    g_ncm = R_SUCCEEDED(ncmInitialize());
    static mtp::UsbTransport usb;
    if (!usb.Start()) {
        if (g_ncm) ncmExit();
        g_ncm = false;
        return false;
    }
    g_usb = &usb;
    const More& m = TrM();
    auto install_sd = std::make_shared<InstallStorage>(m.mtp_install_sd, false);
    auto install_nand = std::make_shared<InstallStorage>(m.mtp_install_nand, true);
    std::vector<std::shared_ptr<mtp::Storage>> storages = {
        install_sd,
        install_nand,
        // a file over 4 GB on a FAT32 card is kept in parts, as the file list copies it (19)
        std::make_shared<mtp::FolderStorage>("sdmc:/", m.mtp_sd_card,
                                             [](const std::string& path, uint64_t size) { return fileops::OpenOut(path, size, true); },
                                             MtpNoteChange),
    };
    MtpAddMore(storages, units); // the read-only folders of 8A
    g_awake.emplace();
    g_memory.emplace("MTP");
    g_running = true;
    {
        std::lock_guard lock(g_mutex);
        g_view.running = true;
    }
    g_thread = std::thread([storages, install_sd, install_nand] {
        // one for the whole run of NXDock, also when MTP is stopped and started again
        static mtp::Handles handles{uint32_t(randomGet64())};
        // a new session each time a computer connects, until stopped
        while (g_running && g_usb->WaitConnected()) {
            install_sd->ClearSession();
            install_nand->ClearSession();
            mtp::Responder responder(*g_usb, storages, "NXDock", handles);
            responder.Run();
            MtpNotesEnd();
            log_write("[MTP] the session with the computer ended\n");
            // the cable went: what was arriving is broken, the install leaves nothing
            std::lock_guard lock(g_mutex);
            if (g_pipe) g_pipe->Break();
        }
    });
    return true;
}

void MtpStop() {
    if (!g_running) return;
    g_running = false;
    {
        std::lock_guard lock(g_mutex);
        if (g_pipe) g_pipe->Break();
        if (g_handed) g_handed->Break();
    }
    // the thread ends first: the buffer of the port is freed only once nothing reads or writes it
    g_usb->RequestStop();
    if (g_thread.joinable()) g_thread.join();
    g_usb->Stop();
    MtpMoreStop();
    std::lock_guard lock(g_mutex);
    g_pipe.reset();
    g_handed.reset();
    g_path.clear();
    g_view.file.clear();
    g_view.running = false;
    if (g_ncm) {
        ncmExit();
        g_ncm = false;
    }
    g_memory.reset();
    g_awake.reset();
}

MtpView MtpSnapshot() {
    std::lock_guard lock(g_mutex);
    MtpView v = g_view;
    v.connected = g_running && g_usb && g_usb->Connected();
    return v;
}

} // namespace nxdock
