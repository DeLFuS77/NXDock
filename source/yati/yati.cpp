// The install core of Sphaira (https://github.com/NaGaa95/sphaira, commit 05bd057), GPL-3.0.
// Changed for NXDock (see NOTICE): Sphaira's settings, menus, translations and USB/file sources
// are replaced by NXDock's own layer; NCZBLOCK blocks are decompressed on three threads; the
// NCZSECT2 and NCZSECT3 of NXPress are read (nczsect.hpp), the LZ4 blocks of an NCZSECT3 made
// again on the same three threads; the install is all or nothing (nothing is registered until
// every NCA is written and its SHA-256 matches its content id), with the free space and the
// firmware checked before the download.
#include "yati/yati.hpp"
#include "yati/container/nsp.hpp"
#include "yati/container/xci.hpp"

#include "yati/nx/ncz.hpp"
#include "yati/nx/nczsect.hpp"
#include "yati/nx/nca.hpp"
#include "yati/nx/ncm.hpp"
#include "yati/nx/ns.hpp"
#include "yati/nx/es.hpp"
#include "yati/nx/keys.hpp"
#include "yati/nx/crypto.hpp"

#include "utils/utils.hpp"
#include "utils/thread.hpp"

#include "ui/progress_box.hpp"
#include "yati_env.hpp"
#include "log.hpp"
#include "lz4nintendo.h"
#include "merged_updates.hpp"
#include "update_over_game.hpp"
#include "../space_margin.hpp"
#include "heap_lend.hpp"
#include "install_buffers.hpp"

#define ZSTD_STATIC_LINKING_ONLY // ZSTD_createDCtx_advanced, for the allocator of heap_lend.hpp
#include <zstd.h>
#include <algorithm>
#include <atomic>
#include <new>
#include <cstring>
#include <strings.h>

namespace nxdock {
u32 DlcNeedsOnConsole(u64 app, u32* have); // catalog.cpp
}

namespace sphaira::yati {
namespace {

constexpr NcmStorageId NCM_STORAGE_IDS[]{
    NcmStorageId_BuiltInUser,
    NcmStorageId_SdCard,
};

constexpr u32 KEYGEN_LIMIT = 0x20;

// NXDock: the NCZ block holding a compressed offset. Blocks are read in order, so it is nearly
// always the one after the block before: tried first, then the whole list (it was searched from
// the start for every block, which with blocks of 16 KiB in a large game is minutes of CPU).
std::vector<ncz::BlockInfo>::const_iterator NextBlock(const std::vector<ncz::BlockInfo>& blocks, const ncz::BlockInfo* current, u64 off) {
    if (current && current >= blocks.data() && current < blocks.data() + blocks.size()) {
        const auto next = blocks.cbegin() + (current - blocks.data()) + 1;
        if (next != blocks.cend() && next->InRange(off)) return next;
    }
    return std::ranges::find_if(blocks, [off](const auto& e) { return e.InRange(off); });
}
// NXDock: more NCZ blocks than this (32 GiB in blocks of 16 KiB) means a damaged table.
constexpr u64 NCZ_MAX_BLOCKS = 1ULL << 21;

struct NcaCollection : container::CollectionEntry {
    nca::Header header{};
    // NcmContentType
    u8 type{};
    NcmContentId content_id{};
    NcmPlaceHolderId placeholder_id{};
    // new hash of the nca..
    u8 hash[SHA256_HASH_SIZE]{};
    // set true if nca has been modified.
    bool modified{};
    // set if the nca was not installed.
    bool skipped{};
};

struct CnmtCollection : NcaCollection {
    // list of all nca's the cnmt depends on
    std::vector<NcaCollection> ncas{};
    // only set if any of the nca's depend on a ticket / cert.
    // if set, the ticket / cert will be installed once all nca's have installed.
    std::vector<FsRightsId> rights_id{};

    NcmContentMetaHeader meta_header{};
    NcmContentMetaKey key{};
    NcmContentInfo content_info{};
    std::vector<u8> extended_header{};
    std::vector<NcmPackagedContentInfo> infos{};
};

struct TikCollection {
    // raw data of the ticket / cert.
    std::vector<u8> ticket{};
    std::vector<u8> cert{};
    // set via the name of the ticket.
    FsRightsId rights_id{};
    // retrieved via the master key set in nca.
    u8 key_gen{};
    // set if ticket is required by an nca.
    bool required{};
    // set if ticket has already been patched.
    bool patched{};
};

struct Yati;

const u64 INFLATE_BUFFER_MAX = 1024*1024*4;

// NXDock: the rings of buffers between the threads are in install_buffers.hpp (#4).

struct ThreadData {
    ThreadData(Yati* _yati, std::span<TikCollection> _tik, NcaCollection* _nca)
    : yati{_yati}, tik{_tik}, nca{_nca} {
        mutexInit(std::addressof(read_mutex));
        mutexInit(std::addressof(write_mutex));

        condvarInit(std::addressof(can_read));
        condvarInit(std::addressof(can_decompress));
        condvarInit(std::addressof(can_decompress_write));
        condvarInit(std::addressof(can_write));

        ueventCreate(&m_uevent_done, false);
        ueventCreate(&m_uevent_progres, true);

        sha256ContextCreate(&sha256);
        // this will be updated with the actual size from nca header.
        write_size = nca->size;
        read_end = nca->size;

        // reduce buffer size to preve
        // NXDock: larger reads as an application, smaller as an applet (little memory there).
        if (env::IsFileBaseEmummc()) {
            read_buffer_size = 1024 * 512;
        } else if (env::IsAppletMode()) {
            read_buffer_size = 1024 * 1024;
        } else {
            read_buffer_size = 1024 * 1024 * 8;
        }

        max_buffer_size = std::max(read_buffer_size, INFLATE_BUFFER_MAX);

        // NXDock: as an applet, two buffers in each ring, taken as they fill; as an application,
        // four of 4 MiB taken now. Eight of 4 MiB up front left too little of the applet heap
        // beside the window of a long-window NSZ (#4).
        if (env::IsAppletMode()) {
            read_buffers.Limit(2, 0);
            write_buffers.Limit(2, 0);
        } else {
            read_buffers.Limit(4, INFLATE_BUFFER_MAX);
            write_buffers.Limit(4, INFLATE_BUFFER_MAX);
        }
    }

    auto GetResults() volatile -> Result;
    void WakeAllThreads();

    auto IsAnyRunning() volatile const -> bool {
        return read_running || decompress_running || write_running;
    }

    auto GetWriteOffset() volatile const -> s64 {
        return write_offset;
    }

    auto GetWriteSize() volatile const -> s64 {
        return write_size;
    }

    auto GetDoneEvent() {
        return &m_uevent_done;
    }

    auto GetProgressEvent() {
        return &m_uevent_progres;
    }

    void SetReadResult(Result result) {
        read_result = result;

        // wake up decompress thread as it may be waiting on data that never comes.
        condvarWakeOne(std::addressof(can_decompress));

        if (R_FAILED(result)) {
            ueventSignal(GetDoneEvent());
        }
    }

    void SetDecompressResult(Result result) {
        decompress_result = result;

        // wake up write thread as it may be waiting on data that never comes.
        condvarWakeOne(std::addressof(can_write));

        if (R_FAILED(result)) {
            ueventSignal(GetDoneEvent());
        }
    }

    void SetWriteResult(Result result) {
        write_result = result;

        // wake up decompress thread as it may be waiting on data that never comes.
        condvarWakeOne(std::addressof(can_decompress_write));

        ueventSignal(GetDoneEvent());
    }

    Result Read(void* buf, s64 size, u64* bytes_read);

    // NXDock: the four hand-overs wait in a loop and look again after every wake. Sphaira's
    // waited once with an if: a wake with nothing in the ring popped a stale slot (an old buffer
    // at an old offset), which the parallel NCZBLOCK path hit at the end of an NCA, and a full
    // ring with the other side gone returned with the mutex held. The wait has a timeout because
    // the *_running flags are cleared without the mutex, so a wake can come before the wait.
    static constexpr u64 RING_WAIT_NS = 50'000'000; // 50 ms

    Result SetDecompressBuf(std::vector<u8>& buf, s64 off, s64 size) {
        buf.resize(size);

        mutexLock(std::addressof(read_mutex));
        ON_SCOPE_EXIT(mutexUnlock(std::addressof(read_mutex)));
        while (!read_buffers.Free()) {
            R_TRY(GetResults());
            if (!decompress_running) {
                R_SUCCEED();
            }
            condvarWaitTimeout(std::addressof(can_read), std::addressof(read_mutex), RING_WAIT_NS);
        }

        R_TRY(GetResults());
        read_buffers.Push(buf, off);
        return condvarWakeOne(std::addressof(can_decompress));
    }

    Result GetDecompressBuf(std::vector<u8>& buf_out, s64& off_out) {
        mutexLock(std::addressof(read_mutex));
        ON_SCOPE_EXIT(mutexUnlock(std::addressof(read_mutex)));
        while (!read_buffers.Used()) {
            R_TRY(GetResults());
            if (!read_running) {
                buf_out.resize(0);
                R_SUCCEED();
            }
            condvarWaitTimeout(std::addressof(can_decompress), std::addressof(read_mutex), RING_WAIT_NS);
        }

        R_TRY(GetResults());
        read_buffers.Pop(buf_out, off_out);
        return condvarWakeOne(std::addressof(can_read));
    }

    Result SetWriteBuf(std::vector<u8>& buf, s64 size, bool skip_verify) {
        buf.resize(size);
        // the SHA-256 runs on the CPU's crypto instructions (libnx uses the ARMv8 SHA2 extension).
        if (!skip_verify) {
            sha256ContextUpdate(std::addressof(sha256), buf.data(), buf.size());
        }
        pbox->AddReady(size);

        mutexLock(std::addressof(write_mutex));
        ON_SCOPE_EXIT(mutexUnlock(std::addressof(write_mutex)));
        while (!write_buffers.Free()) {
            R_TRY(GetResults());
            if (!write_running) {
                R_SUCCEED();
            }
            condvarWaitTimeout(std::addressof(can_decompress_write), std::addressof(write_mutex), RING_WAIT_NS);
        }

        R_TRY(GetResults());
        write_buffers.Push(buf, 0);
        return condvarWakeOne(std::addressof(can_write));
    }

    Result GetWriteBuf(std::vector<u8>& buf_out, s64& off_out) {
        mutexLock(std::addressof(write_mutex));
        ON_SCOPE_EXIT(mutexUnlock(std::addressof(write_mutex)));
        while (!write_buffers.Used()) {
            R_TRY(GetResults());
            if (!decompress_running) {
                buf_out.resize(0);
                R_SUCCEED();
            }
            condvarWaitTimeout(std::addressof(can_write), std::addressof(write_mutex), RING_WAIT_NS);
        }

        R_TRY(GetResults());
        write_buffers.Pop(buf_out, off_out);
        return condvarWakeOne(std::addressof(can_decompress_write));
    }

    // these need to be copied
    Yati* yati{};
    // NXDock: where the stages are counted, set before the threads start.
    ui::ProgressBox* pbox{};
    std::span<TikCollection> tik{};
    NcaCollection* nca{};

    // these need to be created
    Mutex read_mutex{};
    Mutex write_mutex{};

    CondVar can_read{};
    CondVar can_decompress{};
    CondVar can_decompress_write{};
    CondVar can_write{};

    UEvent m_uevent_done{};
    UEvent m_uevent_progres{};

    nxdock::BufferRing<4> read_buffers{};
    nxdock::BufferRing<4> write_buffers{};

    ncz::BlockHeader ncz_block_header{};
    std::vector<ncz::Section> ncz_sections{};
    std::vector<ncz::BlockInfo> ncz_blocks{};
    // NXDock: the magic of the section table, and the LZ4 blocks of an NCZSECT3 to make again.
    u64 ncz_magic{};
    std::vector<ncz::Lz4Block> ncz_lz4{};
    // NXDock: where the reading stops: the end of the NCA file, or the end of the stream of an
    // NCZSECT3, whose table comes after it.
    s64 read_end{};

    Sha256Context sha256{};

    u64 read_buffer_size{};
    u64 max_buffer_size{};

    // these are shared between threads
    std::atomic<s64> read_offset{};
    std::atomic<s64> decompress_offset{};
    std::atomic<s64> write_offset{};
    std::atomic<s64> write_size{};

    std::atomic<Result> read_result{};
    std::atomic<Result> decompress_result{};
    std::atomic<Result> write_result{};

    std::atomic_bool read_running{true};
    std::atomic_bool decompress_running{true};
    std::atomic_bool write_running{true};
};

struct Yati {
    Yati(ui::ProgressBox*, source::Base*);
    ~Yati();

    Result Setup(const ConfigOverride& override);
    Result InstallNca(std::span<TikCollection> tickets, NcaCollection& nca);
    Result InstallNcaInternal(std::span<TikCollection> tickets, NcaCollection& nca);
    // NXDock: an NCA the other storage has, copied from there instead of downloaded (16A).
    Result CopyFromOther(std::span<TikCollection> tickets, NcaCollection& nca, NcmContentStorage& other);
    bool KeptOrCopied(std::span<TikCollection> tickets, NcaCollection& nca);
    Result InstallCnmtNca(std::span<TikCollection> tickets, CnmtCollection& cnmt, const container::Collections& collections);

    Result readFuncInternal(ThreadData* t);
    Result ReadLz4Table(ThreadData* t);
    Result decompressFuncInternal(ThreadData* t);
    Result writeFuncInternal(ThreadData* t);

    Result ParseTicketsIntoCollection(std::vector<TikCollection>& tickets, const container::Collections& collections, bool read_data);
    Result GetLatestVersion(const CnmtCollection& cnmt, u32& version_out, bool& skip);
    // NXDock: an update was left out because a newer one is installed
    bool older_skipped{};
    Result ShouldSkip(const CnmtCollection& cnmt, bool& skip);
    Result ImportTickets(std::span<TikCollection> tickets);
    Result RemoveInstalledNcas(const CnmtCollection& cnmt);
    // NXDock: the updates a game already at the version of an update (optimized) leaves behind.
    Result RemoveMergedUpdates(const CnmtCollection& cnmt);
    // NXDock: the new version is put in place first (its NCAs and its meta, committed), then the old
    // one goes, then the record: a failure on the way never leaves the game with neither.
    Result RegisterNcas(const CnmtCollection& cnmt, bool& had_key);
    Result PushRecord(const CnmtCollection& cnmt, u32 latest_version_num);
    // NXDock: before the download, and undoing a register that did not finish.
    Result CheckBeforeInstall(std::span<const CnmtCollection> cnmts, std::span<const char> skip, bool check_space = true);
    void UndoRegister(const CnmtCollection& cnmt, bool remove_meta);


// private:
    ui::ProgressBox* pbox{};
    source::Base* source{};

    // for all content storages
    NcmContentStorage ncm_cs[2]{};
    NcmContentMetaDatabase ncm_db[2]{};
    // these point to the above struct
    NcmContentStorage cs{};
    NcmContentMetaDatabase db{};
    NcmStorageId storage_id{};

    std::unique_ptr<container::Base> container{};
    Config config{};
    // NXDock: see ConfigOverride::allow_newer_firmware.
    bool allow_newer_firmware{};
    // NXDock: see ConfigOverride::modified_header_ok.
    bool (*modified_header_ok)(){};
    // NXDock: see ConfigOverride::resume.
    ConfigOverride::Resume resume{};
    keys::Keys keys{};
    // NXDock: the updates RemoveMergedUpdates took away, to be taken off the record too.
    std::vector<NcmContentMetaKey> removed_updates{};

    // tracks what Setup() actually managed to acquire. these services are
    // refcounted process wide and other parts of sphaira (the game menu, the
    // game:/ devoptab, ...) hold them at the same time, so releasing one that
    // we never acquired would close the session out from under them.
    bool spl_crypto_init{};
    bool ns_init{};
    bool es_init{};
    // NXDock: the system partition, read only, for the certificates of a ticket that needs them.
    bool system_mounted{};
    bool ncm_init{};
};

auto ThreadData::GetResults() volatile -> Result {
    R_TRY(yati->pbox->ShouldExitResult());
    R_TRY(read_result.load());
    R_TRY(decompress_result.load());
    R_TRY(write_result.load());
    R_SUCCEED();
}

void ThreadData::WakeAllThreads() {
    condvarWakeAll(std::addressof(can_read));
    condvarWakeAll(std::addressof(can_decompress));
    condvarWakeAll(std::addressof(can_decompress_write));
    condvarWakeAll(std::addressof(can_write));
    // NXDock: only woken. The mutexes are held by the threads, never by the one that wakes them:
    // unlocking one held by another thread let two of them into the ring at once. Every wait has
    // a timeout and looks at the other side before it waits again (#4).
}

Result ThreadData::Read(void* buf, s64 size, u64* bytes_read) {
    size = std::min<s64>(size, read_end - read_offset);
    const auto rc = yati->source->Read(buf, nca->offset + read_offset, size, bytes_read);
    R_TRY(rc);

    R_UNLESS(size == *bytes_read, Result_YatiInvalidNcaReadSize);
    read_offset += *bytes_read;
    return rc;
}

auto GetTicketCollection(const nca::Header& header, std::span<TikCollection> tik) -> TikCollection* {
    TikCollection* ticket{};

    if (es::IsRightsIdValid(header.rights_id)) {
        auto it = std::ranges::find_if(tik, [&header](auto& e){
            return !std::memcmp(&header.rights_id, &e.rights_id, sizeof(e.rights_id));
        });

        if (it != tik.end()) {
            it->required = true;
            it->key_gen = header.GetKeyGeneration();
            ticket = &(*it);
        }
    }

    return ticket;
}

Result HasRequiredTicket(const nca::Header& header, TikCollection* ticket) {
    if (es::IsRightsIdValid(header.rights_id)) {
        log_write("looking for ticket %s\n", utils::hexIdToStr(header.rights_id).str);
        R_UNLESS(ticket, Result_YatiTicketNotFound);
        log_write("ticket found\n");
    }
    R_SUCCEED();
}

Result HasRequiredTicket(const nca::Header& header, std::span<TikCollection> tik) {
    auto ticket = GetTicketCollection(header, tik);
    return HasRequiredTicket(header, ticket);
}

// NXDock: the LZ4 table of an NCZSECT3, at the end of the file, read before its stream; the
// reading then stops where the stream ends.
Result Yati::ReadLz4Table(ThreadData* t) {
    const s64 size = t->nca->size;
    const s64 here = t->read_offset;
    // read apart from the range read ahead, which would drop what it fetched to go there
    source->HintRange(t->nca->offset, 0);
    u8 footer[ncz::LZ4_FOOTER_SIZE];
    u64 bytes_read{};
    R_UNLESS(size >= s64(ncz::LZ4_FOOTER_SIZE), Result_NczBadTable);
    R_TRY(source->Read(footer, t->nca->offset + size - s64(ncz::LZ4_FOOTER_SIZE), s64(ncz::LZ4_FOOTER_SIZE), &bytes_read));
    R_UNLESS(bytes_read == ncz::LZ4_FOOTER_SIZE, Result_YatiInvalidNcaReadSize);
    u64 start{};
    R_TRY(ncz::ParseLz4Footer(footer, u64(size), start));
    R_UNLESS(start >= u64(here), Result_NczBadTable);

    std::vector<u8> table;
    try {
        table.resize(size_t(u64(size) - ncz::LZ4_FOOTER_SIZE - start));
    } catch (...) {
        R_THROW(Result_OutOfMemory);
    }
    R_TRY(source->Read(table.data(), t->nca->offset + s64(start), s64(table.size()), &bytes_read));
    R_UNLESS(bytes_read == table.size(), Result_YatiInvalidNcaReadSize);
    R_TRY(ncz::ParseLz4Table(table, t->ncz_lz4));
    log_write("[NCZ] NCZSECT3: %zu LZ4 blocks to make again, the stream ends at %llu\n", t->ncz_lz4.size(), (unsigned long long)start);

    t->read_end = s64(start);
    source->HintRange(t->nca->offset + here, s64(start) - here);
    R_SUCCEED();
}

// read thread reads all data from the source, it also handles
// parsing ncz headers, sections and reading ncz blocks
Result Yati::readFuncInternal(ThreadData* t) {
    ON_SCOPE_EXIT( t->read_running = false; );

    // the main buffer which data is read into.
    std::vector<u8> buf;
    // workaround ncz block reading ahead. if block isn't found, we usually
    // would seek back to the offset, however this is not possible in stream
    // mode, so we instead store the data to the temp buffer and pre-pend it.
    std::vector<u8> temp_buf;
    buf.reserve(t->max_buffer_size);
    // NXDock: temp_buf holds a few bytes at most (a block header): nothing is taken for it (#4).

    // NXDock: the whole NCA is read in order from here.
    t->yati->source->HintRange(t->nca->offset, t->nca->size);

    while (t->read_offset < t->read_end && R_SUCCEEDED(t->GetResults())) {
        const auto buffer_offset = t->read_offset.load();

        // read more data
        s64 read_size = t->read_buffer_size;
        if (!t->read_offset) {
            read_size = NCZ_SECTION_OFFSET;
        }

        s64 buf_offset = 0;
        if (!temp_buf.empty()) {
            buf = temp_buf;
            read_size -= temp_buf.size();
            buf_offset = temp_buf.size();
            temp_buf.clear();
        }

        u64 bytes_read{};
        buf.resize(buf_offset + read_size);
        R_TRY(t->Read(buf.data() + buf_offset, read_size, std::addressof(bytes_read)));
        auto buf_size = buf_offset + bytes_read;
        if (!bytes_read) {
            break;
        }

        // read enough bytes for ncz, check magic
        if (t->read_offset == NCZ_SECTION_OFFSET) {
            // check for ncz section header.
            ncz::Header header{};
            std::memcpy(std::addressof(header), buf.data() + 0x4000, sizeof(header));
            // NXDock: a section format newer than NCZSECT3 is said so clearly instead of failing
            // on the SHA-256 after the download.
            R_UNLESS(!ncz::IsUnknownSectionMagic(header.magic), Result_NczExperimental);
            if (header.magic == NCZ_SECTION_MAGIC || ncz::IsShifted(header.magic)) {
                // validate section header. NXDock: no more sections than the file holds, before
                // the memory for them is taken.
                R_UNLESS(header.total_sections, Result_YatiInvalidNczSectionCount);
                R_UNLESS(header.total_sections <= NCZ_MAX_SECTIONS && header.total_sections <= u64(t->nca->size) / sizeof(ncz::Section), Result_YatiInvalidNczSectionCount);

                buf_size = 0x4000;
                log_write("found ncz, total number of sections: %zu\n", header.total_sections);
                t->ncz_sections.resize(header.total_sections);
                R_TRY(t->Read(t->ncz_sections.data(), t->ncz_sections.size() * sizeof(ncz::Section), std::addressof(bytes_read)));
                // NXDock: a file that ends inside its tables is damaged, said as such (the rest of
                // the table was left as zeros and failed later, with a less clear error)
                R_UNLESS(bytes_read == t->ncz_sections.size() * sizeof(ncz::Section), Result_YatiInvalidNcaReadSize);
                // NXDock: NCZSECT2/3 move the counter of a section; the sections are placed as
                // the library app places them.
                R_TRY(ncz::PrepareSections(header.magic, t->ncz_sections));
                t->ncz_magic = header.magic;
                if (header.magic == NCZ_SECTION3_MAGIC) {
                    R_TRY(ReadLz4Table(t));
                }

                // check for ncz block header.
                R_TRY(t->Read(std::addressof(t->ncz_block_header), sizeof(t->ncz_block_header), std::addressof(bytes_read)));
                R_UNLESS(bytes_read == sizeof(t->ncz_block_header), Result_YatiInvalidNcaReadSize);
                // NXDock: the stream of an NCZSECT3 is one zstd stream, never in blocks.
                R_UNLESS(t->ncz_block_header.magic != NCZ_BLOCK_MAGIC || header.magic != NCZ_SECTION3_MAGIC, Result_NczBadTable);
                if (t->ncz_block_header.magic != NCZ_BLOCK_MAGIC) {
                    // didn't find block, keep the data we just read in the temp buffer.
                    // NXDock: only the bytes read; a stream shorter than a block header ends there (#4).
                    nxdock::KeepLookedAhead(temp_buf, std::addressof(t->ncz_block_header), size_t(bytes_read));
                    log_write("storing temp data of size: %zu\n", temp_buf.size());
                } else {
                    // validate block header.
                    R_TRY(t->ncz_block_header.IsValid());

                    // NXDock: no more blocks than the decompressed size needs, nor than the file
                    // holds, before the memory for them is taken.
                    const u64 block_size = 1ULL << t->ncz_block_header.block_size_exponent;
                    const u64 decompressed = t->ncz_block_header.decompressed_size;
                    const u64 needed = decompressed / block_size + (decompressed % block_size ? 1 : 0);
                    const u64 total_blocks = t->ncz_block_header.total_blocks;
                    R_UNLESS(total_blocks <= needed && total_blocks <= NCZ_MAX_BLOCKS, Result_YatiInvalidNczBlockTotal);
                    R_UNLESS(total_blocks <= u64(t->nca->size) / sizeof(ncz::Block), Result_YatiInvalidNczBlockTotal);

                    // read blocks (array of block sizes).
                    std::vector<ncz::Block> blocks(total_blocks);
                    R_TRY(t->Read(blocks.data(), blocks.size() * sizeof(ncz::Block), std::addressof(bytes_read)));
                    R_UNLESS(bytes_read == blocks.size() * sizeof(ncz::Block), Result_YatiInvalidNcaReadSize);

                    // calculate offsets for each block.
                    // NXDock: a block is never larger than zstd may make its decompressed size,
                    // as the install keeps a whole block in memory.
                    const u64 block_max = ZSTD_compressBound(block_size);
                    auto block_offset = t->read_offset.load();
                    for (const auto& block : blocks) {
                        R_UNLESS(block.size <= block_max, Result_NczBlockTooLarge);
                        t->ncz_blocks.emplace_back(block_offset, block.size);
                        block_offset += block.size;
                    }
                }
            }
        }

        R_TRY(t->SetDecompressBuf(buf, buffer_offset, buf_size));
    }

    // NXDock: the bytes read while looking for a block header, when the stream ended with them
    // (a solid NCZ of a block header or less), go to the decompressor too (#4).
    if (!temp_buf.empty() && R_SUCCEEDED(t->GetResults())) {
        log_write("[NCZ] the last %zu bytes of the stream\n", temp_buf.size());
        R_TRY(t->SetDecompressBuf(temp_buf, t->read_offset.load() - s64(temp_buf.size()), s64(temp_buf.size())));
    }

    log_write("read success\n");
    R_SUCCEED();
}

// NXDock: NCZBLOCK blocks are independent zstd frames, so they are decompressed on three
// threads (one per core the process may use) while the decompress thread keeps the order,
// the encryption and the SHA-256. Blocks larger than this are left to the single stream.
constexpr u64 PARALLEL_BLOCK_MAX = 1024 * 1024 * 32;
// how much decompressed data one round hands to the threads.
constexpr u64 PARALLEL_BATCH_BYTES = 1024 * 1024 * 16;
constexpr u32 PARALLEL_BATCH_BLOCKS = 24;
constexpr u32 PARALLEL_THREADS = 3;
// NXDock: how much of the stream of an NCZSECT3 one round hands to the threads, which make its
// LZ4 blocks again (a block takes them longer than zstd takes to give it).
constexpr u64 LZ4_BATCH_BYTES = 1024 * 1024 * 8;
constexpr size_t LZ4_BATCH_JOBS = 96;

struct BlockJob {
    std::vector<u8> in{};
    std::vector<u8> out{};
    u64 out_size{};
    bool compressed{};
    Result rc{};
    // NXDock: an LZ4 block of an NCZSECT3 made again from in, or bytes passed on as they are.
    const ncz::Lz4Block* lz4{};
    bool pass{};
};

// NXDock: does the work of one job of an NCZSECT3; work holds NX_LZ4_WORK_SIZE bytes.
Result RebuildJob(BlockJob& job, void* work) {
    if (job.pass) {
        job.out = std::move(job.in);
        R_SUCCEED();
    }
    return ncz::RebuildBlock(*job.lz4, job.in, job.out, work);
}

class BlockPool {
public:
    BlockPool() {
        mutexInit(&m_mutex);
        condvarInit(&m_work);
        condvarInit(&m_done);
    }

    ~BlockPool() {
        mutexLock(&m_mutex);
        m_quit = true;
        condvarWakeAll(&m_work);
        mutexUnlock(&m_mutex);
        for (u32 i = 0; i < m_count; i++) {
            threadWaitForExit(&m_threads[i]);
            threadClose(&m_threads[i]);
            ZSTD_freeDCtx(m_dctx[i]);
        }
    }

    // NXDock: with lz4, each thread also has the work space of the compressors of Nintendo.
    Result Start(bool lz4 = false) {
        if (lz4) {
            for (auto& work : m_lz4_work) {
                try {
                    work.resize(NX_LZ4_WORK_SIZE);
                } catch (...) {
                    R_THROW(Result_OutOfMemory);
                }
            }
        }
        for (u32 i = 0; i < PARALLEL_THREADS; i++) {
            m_dctx[m_count] = ZSTD_createDCtx();
            R_UNLESS(m_dctx[m_count], Result_OutOfMemory);
            m_args[m_count] = {this, m_count};
            // NXDock: below the read, decompress and write threads (0x2D), which share these cores:
            // a block being decompressed never holds them back. 0x3B is also the one priority the
            // kernel shares out every 10 ms between the threads of a core (libnx thread.h).
            if (R_FAILED(utils::CreateThread(&m_threads[m_count], Worker, &m_args[m_count], 1024 * 64, 0x3B, int(i)))) {
                ZSTD_freeDCtx(m_dctx[m_count]);
                m_dctx[m_count] = nullptr;
                continue;
            }
            if (R_FAILED(threadStart(&m_threads[m_count]))) {
                threadClose(&m_threads[m_count]);
                ZSTD_freeDCtx(m_dctx[m_count]);
                m_dctx[m_count] = nullptr;
                continue;
            }
            m_count++;
        }
        R_UNLESS(m_count > 0, Result_CoreUnavailable);
        R_SUCCEED();
    }

    u32 Count() const { return m_count; }

    // decompresses every job; returns when all are done.
    Result Run(std::vector<BlockJob>& jobs) {
        if (jobs.empty()) {
            R_SUCCEED();
        }
        mutexLock(&m_mutex);
        m_jobs = &jobs;
        m_next = 0;
        m_finished = 0;
        condvarWakeAll(&m_work);
        while (m_finished < jobs.size()) {
            condvarWait(&m_done, &m_mutex);
        }
        m_jobs = nullptr;
        mutexUnlock(&m_mutex);
        for (const auto& job : jobs) {
            R_TRY(job.rc);
        }
        R_SUCCEED();
    }

private:
    struct Arg {
        BlockPool* pool;
        u32 index;
    };

    static void Worker(void* p) {
        auto arg = static_cast<Arg*>(p);
        arg->pool->Loop(arg->index);
    }

    void Loop(u32 index) {
        mutexLock(&m_mutex);
        for (;;) {
            while (!m_quit && (!m_jobs || m_next >= m_jobs->size())) {
                condvarWait(&m_work, &m_mutex);
            }
            if (m_quit) {
                break;
            }
            auto& job = (*m_jobs)[m_next++];
            mutexUnlock(&m_mutex);
            // NXDock: these threads too take memory for what they give; with none left the install
            // stops with its error instead of ending NXDock (the three threads before did already)
            if (!nxdock::WithinMemory([&] {
                    if (job.lz4 || job.pass) {
                        job.rc = RebuildJob(job, m_lz4_work[index].data());
                    } else {
                        Decompress(m_dctx[index], job);
                    }
                })) {
                log_write("[NXDock] a helper thread ran out of memory, for a block of %zu\n", size_t(job.out_size));
                nxdock_log_memory("when it ran out");
                job.rc = Result_OutOfMemory;
            }
            mutexLock(&m_mutex);
            if (++m_finished == m_jobs->size()) {
                condvarWakeAll(&m_done);
            }
        }
        mutexUnlock(&m_mutex);
    }

    static void Decompress(ZSTD_DCtx* dctx, BlockJob& job) {
        job.rc = 0;
        job.out.resize(job.out_size);
        if (!job.compressed) {
            if (job.in.size() != job.out_size) {
                job.rc = Result_YatiInvalidNczZstdError;
            } else {
                std::memcpy(job.out.data(), job.in.data(), job.out_size);
            }
            return;
        }
        const size_t res = ZSTD_decompressDCtx(dctx, job.out.data(), job.out.size(), job.in.data(), job.in.size());
        if (ZSTD_isError(res) || res != job.out_size) {
            log_write("[NCZ] block decompress failed: %s size: %zu want: %zu\n", ZSTD_isError(res) ? ZSTD_getErrorName(res) : "short", res, size_t(job.out_size));
            job.rc = Result_YatiInvalidNczZstdError;
        }
    }

    Mutex m_mutex{};
    CondVar m_work{};
    CondVar m_done{};
    std::vector<BlockJob>* m_jobs{};
    size_t m_next{};
    size_t m_finished{};
    bool m_quit{};
    Thread m_threads[PARALLEL_THREADS]{};
    ZSTD_DCtx* m_dctx[PARALLEL_THREADS]{};
    std::vector<u8> m_lz4_work[PARALLEL_THREADS]{};
    Arg m_args[PARALLEL_THREADS]{};
    u32 m_count{};
};

// decompress thread handles decrypting / modifying the nca header, decompressing ncz
// and calculating the running sha256.
Result Yati::decompressFuncInternal(ThreadData* t) {
    ON_SCOPE_EXIT( t->decompress_running = false; );

    // only used for ncz files.
    // NXDock: the window of a long-window NSZ (up to 128 MiB) may be lent past the heap.
    auto dctx = ZSTD_createDCtx_advanced(ZSTD_customMem{nxdock::heap::Alloc, nxdock::heap::Free, nullptr});
    R_UNLESS(dctx, Result_OutOfMemory);
    ON_SCOPE_EXIT(ZSTD_freeDCtx(dctx));
    const auto chunk_size = ZSTD_DStreamOutSize();
    const ncz::Section* ncz_section{};
    const ncz::BlockInfo* ncz_block{};
    bool is_ncz{};

    s64 inflate_offset{};
    Aes128CtrContext ctx{};
    std::vector<u8> inflate_buf{};
    inflate_buf.reserve(t->max_buffer_size);

    s64 written{};
    s64 block_offset{};
    std::vector<u8> buf{};
    buf.reserve(t->max_buffer_size);

    // NXDock: the blocks gathered for the threads, and the one being read.
    std::unique_ptr<BlockPool> pool{};
    bool parallel{};
    std::vector<BlockJob> batch{};
    u64 batch_bytes{};
    BlockJob current{};
    // NXDock: as an applet a round hands half as much to the threads: what it holds, in and out,
    // is taken from the small heap of the Album beside the window of the stream (#4).
    const bool applet = env::IsAppletMode();
    const u64 batch_max = applet ? PARALLEL_BATCH_BYTES / 2 : PARALLEL_BATCH_BYTES;
    const u64 lz4_batch_max = applet ? LZ4_BATCH_BYTES / 2 : LZ4_BATCH_BYTES;

    // NXDock: an NCZSECT3: its stream is cut into bytes as they are and LZ4 blocks to make again,
    // which are made on the threads a batch at a time.
    std::unique_ptr<ncz::Lz4Rebuilder> rebuilder{};
    std::vector<ncz::Lz4Rebuilder::Piece> pieces{};
    std::vector<BlockJob> lz4_batch{};
    u64 lz4_batch_bytes{};
    std::vector<u8> lz4_work{};
    std::vector<u8> stage{};

    // encrypts the nca and passes the buffer to the write thread.
    const auto ncz_flush = [&](s64 size) -> Result {
        if (!inflate_offset) {
            R_SUCCEED();
        }

        // if we are not moving the whole vector, then we need to keep
        // the remaining data.
        // rather that copying the entire vector to the write thread,
        // only copy (store) the remaining amount.
        std::vector<u8> temp_vector{};
        if (size < inflate_offset) {
            temp_vector.resize(inflate_offset - size);
            std::memcpy(temp_vector.data(), inflate_buf.data() + size, temp_vector.size());
        }

        for (s64 off = 0; off < size;) {
            if (!ncz_section || !ncz_section->InRange(written)) {
                auto it = std::ranges::find_if(t->ncz_sections, [written](auto& e){
                    return e.InRange(written);
                });

                R_UNLESS(it != t->ncz_sections.cend(), Result_YatiNczSectionNotFound);
                ncz_section = &(*it);

                if (ncz_section->crypto_type >= nca::EncryptionType_AesCtr) {
                    // NXDock: NCZSECT2/3 may move the counter of the section.
                    u8 counter[0x10];
                    ncz::CounterAt(*ncz_section, u64(written), counter);
                    aes128CtrContextCreate(&ctx, ncz_section->key, counter);
                }
            }

            const auto total_size = ncz_section->offset + ncz_section->size;
            const auto chunk_size = std::min<u64>(total_size - written, size - off);

            if (ncz_section->crypto_type >= nca::EncryptionType_AesCtr) {
                aes128CtrCrypt(&ctx, inflate_buf.data() + off, inflate_buf.data() + off, chunk_size);
            }

            written += chunk_size;
            off += chunk_size;
        }

        R_TRY(t->SetWriteBuf(inflate_buf, size, config.skip_nca_hash_verify));
        inflate_offset -= size;

        // restore remaining data to the swapped buffer.
        if (!temp_vector.empty()) {
            log_write("[NCZ] storing data size: %zu\n", temp_vector.size());
            inflate_buf = temp_vector;
        }

        R_SUCCEED();
    };

    // NXDock: decompresses the gathered blocks on the threads, then passes them on in order.
    const auto run_batch = [&]() -> Result {
        if (batch.empty()) {
            R_SUCCEED();
        }
        R_TRY(t->GetResults());
        R_TRY(pool->Run(batch));
        for (auto& job : batch) {
            inflate_buf.resize(inflate_offset + job.out.size());
            std::memcpy(inflate_buf.data() + inflate_offset, job.out.data(), job.out.size());
            t->decompress_offset += job.out.size();
            inflate_offset += job.out.size();
            R_UNLESS(u64(t->decompress_offset) <= u64(t->write_size), Result_YatiInvalidNczZstdError);
            while (inflate_offset >= s64(INFLATE_BUFFER_MAX)) {
                R_TRY(ncz_flush(INFLATE_BUFFER_MAX));
            }
        }
        batch.clear();
        batch_bytes = 0;
        R_SUCCEED();
    };

    // NXDock: makes the LZ4 blocks of the batch again, then passes the NCA on in order.
    const auto run_lz4 = [&]() -> Result {
        if (lz4_batch.empty()) {
            R_SUCCEED();
        }
        R_TRY(t->GetResults());
        if (pool) {
            R_TRY(pool->Run(lz4_batch));
        } else {
            for (auto& job : lz4_batch) {
                R_TRY(RebuildJob(job, lz4_work.data()));
            }
        }
        for (auto& job : lz4_batch) {
            inflate_buf.resize(inflate_offset + job.out.size());
            std::memcpy(inflate_buf.data() + inflate_offset, job.out.data(), job.out.size());
            t->decompress_offset += job.out.size();
            inflate_offset += job.out.size();
            while (inflate_offset >= s64(INFLATE_BUFFER_MAX)) {
                R_TRY(ncz_flush(INFLATE_BUFFER_MAX));
            }
        }
        lz4_batch.clear();
        lz4_batch_bytes = 0;
        R_SUCCEED();
    };

    while (t->decompress_offset < t->write_size && R_SUCCEEDED(t->GetResults())) {
        s64 decompress_buf_off{};
        R_TRY(t->GetDecompressBuf(buf, decompress_buf_off));
        if (buf.empty()) {
            break;
        }

        // do we have an nsz? if so, setup buffers.
        if (!is_ncz && !t->ncz_sections.empty()) {
            log_write("YES IT FOUND NCZ\n");
            is_ncz = true;

            // NXDock: the LZ4 blocks of an NCZSECT3 are made again on the threads.
            if (t->ncz_magic == NCZ_SECTION3_MAGIC) {
                rebuilder = std::make_unique<ncz::Lz4Rebuilder>(std::move(t->ncz_lz4), NCZ_NORMAL_SIZE);
                stage.resize(chunk_size);
                pool = std::make_unique<BlockPool>();
                if (R_SUCCEEDED(pool->Start(true))) {
                    pbox->SetThreads(pool->Count());
                    log_write("[NCZ] %u threads for the LZ4 blocks\n", pool->Count());
                } else {
                    pool.reset();
                    lz4_work.resize(NX_LZ4_WORK_SIZE);
                    pbox->SetThreads(1);
                }
            }

            // NXDock: blocks of a sane size go to the threads.
            const u64 block_size = 1ULL << t->ncz_block_header.block_size_exponent;
            if (!rebuilder && !t->ncz_blocks.empty() && block_size <= PARALLEL_BLOCK_MAX) {
                pool = std::make_unique<BlockPool>();
                if (R_SUCCEEDED(pool->Start())) {
                    parallel = true;
                    pbox->SetThreads(pool->Count());
                    log_write("[NCZ] %u threads for blocks of %zu\n", pool->Count(), size_t(block_size));
                } else {
                    pool.reset();
                }
            }
            if (!parallel && !rebuilder) {
                pbox->SetThreads(1);
            }
        }

        // if we don't have a ncz or it's before the ncz header, pass buffer directly to write
        if (!is_ncz || !decompress_buf_off) {
            if (!is_ncz && decompress_buf_off) {
                pbox->SetThreads(0);
            }
            // check nca header
            if (!decompress_buf_off) {
                log_write("reading nca header\n");

                log_write("verifying nca header magic\n");
                nca::Header header{};
                R_TRY(nca::DecryptHeader(buf.data(), keys, header));
                log_write("nca magic is ok! type: %u\n", header.content_type);

                // store the unmodified header.
                t->nca->header = header;

                if (!config.skip_rsa_header_fixed_key_verify) {
                    log_write("verifying nca fixed key\n");
                    const Result sig_rc = nca::VerifyFixedKey(header);
                    if (R_SUCCEEDED(sig_rc)) {
                        log_write("nca fixed key is ok! type: %u\n", header.content_type);
                    } else if (sig_rc == Result_NcaFailedNcaHeaderHashVerify && modified_header_ok && modified_header_ok()) {
                        // NXDock: a file some tool changed (#10). The console takes it with
                        // sigpatches, as DBI installs it; the end of the job says so.
                        log_write("[NXDock] %s: header signature does not match: modified file, installed because sigpatches are present\n",
                                  t->nca->name.c_str());
                        pbox->NoteModifiedHeader();
                    } else {
                        return sig_rc;
                    }
                } else {
                    log_write("skipping nca verification\n");
                }

                // NXDock: a compressed part grows to the size its header gives; the room for that
                // was not counted before it came, so it is here, with the 64 MB left free.
                if (header.size > u64(t->nca->size)) {
                    s64 free_space{};
                    if (R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(std::addressof(cs), std::addressof(free_space))) &&
                        header.size - u64(t->nca->size) + 64ull * 1024 * 1024 > u64(free_space)) {
                        log_write("[NXDock] %s grows to %llu bytes: no room for it\n", t->nca->name.c_str(), (unsigned long long)header.size);
                        R_THROW(Result_NotEnoughSpace);
                    }
                }

                t->write_size = header.size;
                log_write("setting placeholder size: %zu\n", t->write_size.load());
                R_TRY(ncmContentStorageSetPlaceHolderSize(std::addressof(cs), std::addressof(t->nca->placeholder_id), t->write_size));

                if (!config.ignore_distribution_bit && header.distribution_type == nca::DistributionType_GameCard) {
                    header.distribution_type = nca::DistributionType_System;
                    t->nca->modified = true;
                }

                // try and get the ticket, if the nca requires it.
                auto ticket = GetTicketCollection(header, t->tik);
                R_TRY(HasRequiredTicket(header, ticket));

                if ((config.convert_to_standard_crypto && ticket) || config.lower_master_key) {
                    t->nca->modified = true;
                    u8 keak_generation = 0;

                    if (ticket) {
                        const auto key_gen = header.GetKeyGeneration();
                        log_write("converting to standard crypto: 0x%X 0x%X\n", key_gen, header.GetKeyGeneration());

                        keys::KeyEntry title_key;
                        R_TRY(es::GetTitleKeyDecrypted(ticket->ticket, header.rights_id, key_gen, keys, title_key));

                        std::memset(header.key_area, 0, sizeof(header.key_area));
                        std::memcpy(&header.key_area[0x2], &title_key, sizeof(title_key));

                        keak_generation = key_gen;
                        ticket->required = false;
                    } else if (config.lower_master_key) {
                        R_TRY(nca::DecryptKeak(keys, header));
                    }

                    R_TRY(nca::EncryptKeak(keys, header, keak_generation));
                    std::memset(&header.rights_id, 0, sizeof(header.rights_id));
                }

                if (t->nca->modified) {
                    // NXDock: the SHA-256 is of the NCA as shipped, so these bytes are hashed
                    // before the new header goes in; only the header written changes.
                    if (!config.skip_nca_hash_verify) {
                        sha256ContextUpdate(std::addressof(t->sha256), buf.data(), buf.size());
                    }
                    crypto::cryptoAes128Xts(std::addressof(header), buf.data(), keys.header_key, 0, 0x200, sizeof(header), true);
                }
            }

            written += buf.size();
            t->decompress_offset += buf.size();
            // NXDock: a changed header was hashed above, before it changed.
            const bool hashed = !decompress_buf_off && t->nca->modified;
            R_TRY(t->SetWriteBuf(buf, buf.size(), config.skip_nca_hash_verify || hashed));
        } else if (is_ncz) {
            u64 buf_off{};
            while (buf_off < buf.size()) {
                std::span<const u8> buffer{buf.data() + buf_off, buf.size() - buf_off};
                bool compressed = true;

                // NXDock: gather whole blocks and decompress them on the threads.
                if (parallel) {
                    if (!ncz_block || !ncz_block->InRange(decompress_buf_off)) {
                        block_offset = 0;
                        auto it = NextBlock(t->ncz_blocks, ncz_block, decompress_buf_off);
                        if (it == t->ncz_blocks.cend()) {
                            log_write("[NCZ] no block at compressed offset %lld (blocks %zu, first %llu, last %llu)\n",
                                      (long long)decompress_buf_off, t->ncz_blocks.size(),
                                      (unsigned long long)t->ncz_blocks.front().offset, (unsigned long long)t->ncz_blocks.back().offset);
                        }
                        R_UNLESS(it != t->ncz_blocks.cend(), Result_YatiNczBlockNotFound);
                        ncz_block = &(*it);

                        u64 out_size = 1ULL << t->ncz_block_header.block_size_exponent;
                        if (ncz_block->offset == t->ncz_blocks.back().offset) {
                            const auto remainder = t->ncz_block_header.decompressed_size % out_size;
                            if (remainder) {
                                out_size = remainder;
                            }
                        }
                        current = {};
                        current.out_size = out_size;
                        current.compressed = u64(ncz_block->size) < out_size;
                        current.in.reserve(ncz_block->size);
                    }

                    const auto size = std::min<u64>(buffer.size(), ncz_block->size - block_offset);
                    current.in.insert(current.in.end(), buffer.begin(), buffer.begin() + size);
                    buf_off += size;
                    decompress_buf_off += size;
                    block_offset += size;

                    if (block_offset == ncz_block->size) {
                        batch_bytes += current.out_size;
                        batch.emplace_back(std::move(current));
                        current = {};
                        ncz_block = nullptr;
                        if (batch_bytes >= batch_max || batch.size() >= PARALLEL_BATCH_BLOCKS) {
                            R_TRY(run_batch());
                        }
                    }
                    continue;
                }

                // todo: blocks need to use read offset, as the offset + size is compressed range.
                if (t->ncz_blocks.size()) {
                    if (!ncz_block || !ncz_block->InRange(decompress_buf_off)) {
                        block_offset = 0;
                        log_write("[NCZ] looking for new block: %zu\n", decompress_buf_off);
                        auto it = NextBlock(t->ncz_blocks, ncz_block, decompress_buf_off);

                        R_UNLESS(it != t->ncz_blocks.cend(), Result_YatiNczBlockNotFound);
                        log_write("[NCZ] found new block: %zu off: %zd size: %zd\n", decompress_buf_off, it->offset, it->size);
                        ncz_block = &(*it);
                    }

                    // https://github.com/nicoboss/nsz/issues/79
                    auto decompressedBlockSize = 1UL << t->ncz_block_header.block_size_exponent;
                    // special handling for the last block to check it's actually compressed
                    if (ncz_block->offset == t->ncz_blocks.back().offset) {
                        log_write("[NCZ] last block special handling\n");
                        // https://github.com/nicoboss/nsz/issues/210
                        const auto remainder = t->ncz_block_header.decompressed_size % decompressedBlockSize;
                        if (remainder) {
                            decompressedBlockSize = remainder;
                        }
                    }

                    // check if this block is compressed.
                    compressed = ncz_block->size < decompressedBlockSize;

                    // clip read size as blocks can be up to 32GB in size!
                    const auto size = std::min<u64>(buffer.size(), ncz_block->size - block_offset);
                    buffer = buffer.subspan(0, size);
                }

                if (compressed) {
                    log_write("[NCZ] COMPRESSED block\n");
                    ZSTD_inBuffer input = { buffer.data(), buffer.size(), 0 };
                    // NXDock: a full output may leave more in the decoder: it is asked again.
                    bool more = false;
                    while (input.pos < input.size || more) {
                        R_TRY(t->GetResults());

                        // NXDock: the stream of an NCZSECT3 goes to the rebuilder first.
                        u8* into = stage.data();
                        if (!rebuilder) {
                            inflate_buf.resize(inflate_offset + chunk_size);
                            into = inflate_buf.data() + inflate_offset;
                        }
                        ZSTD_outBuffer output = { into, chunk_size, 0 };
                        const auto res = ZSTD_decompressStream(dctx, std::addressof(output), std::addressof(input));
                        if (ZSTD_isError(res)) {
                            log_write("[NCZ] ZSTD_decompressStream() pos: %zu size: %zu res: %zd msg: %s\n", input.pos, input.size, res, ZSTD_getErrorName(res));
                        }
                        // NXDock: no room for the window is said as such, not as a damaged NCZ
                        R_UNLESS(!ZSTD_isError(res) || ZSTD_getErrorCode(res) != ZSTD_error_memory_allocation, Result_OutOfMemory);
                        R_UNLESS(!ZSTD_isError(res), Result_YatiInvalidNczZstdError);
                        more = output.pos == output.size;

                        if (rebuilder) {
                            pieces.clear();
                            rebuilder->Feed(stage.data(), output.pos, pieces);
                            for (auto& piece : pieces) {
                                BlockJob job{};
                                job.in = std::move(piece.data);
                                if (piece.block >= 0) {
                                    job.lz4 = &rebuilder->Block(piece.block);
                                } else {
                                    job.pass = true;
                                }
                                lz4_batch_bytes += job.in.size();
                                lz4_batch.emplace_back(std::move(job));
                            }
                            if (lz4_batch_bytes >= lz4_batch_max || lz4_batch.size() >= LZ4_BATCH_JOBS) {
                                R_TRY(run_lz4());
                            }
                            continue;
                        }

                        t->decompress_offset += output.pos;
                        inflate_offset += output.pos;
                        // NXDock: never more than the NCA its header gives: a stream that goes on
                        // (damaged, or made to swell) stops here instead of keeping the CPU busy
                        // until the hash fails at the end
                        R_UNLESS(u64(t->decompress_offset) <= u64(t->write_size), Result_YatiInvalidNczZstdError);
                        if (inflate_offset >= INFLATE_BUFFER_MAX) {
                            log_write("[NCZ] flushing compressed data: %zd vs %zd diff: %zd\n", inflate_offset, INFLATE_BUFFER_MAX, inflate_offset - INFLATE_BUFFER_MAX);
                            R_TRY(ncz_flush(INFLATE_BUFFER_MAX));
                        }
                    }
                } else {
                    inflate_buf.resize(inflate_offset + buffer.size());
                    std::memcpy(inflate_buf.data() + inflate_offset, buffer.data(), buffer.size());

                    t->decompress_offset += buffer.size();
                    inflate_offset += buffer.size();
                    if (inflate_offset >= INFLATE_BUFFER_MAX) {
                        log_write("[NCZ] flushing copy data\n");
                        R_TRY(ncz_flush(INFLATE_BUFFER_MAX));
                    }
                }

                buf_off += buffer.size();
                decompress_buf_off += buffer.size();
                block_offset += buffer.size();
            }
        }
    }

    // NXDock: the blocks still gathered.
    if (parallel) {
        R_TRY(run_batch());
    }
    // NXDock: the LZ4 blocks still to make, and every block of the table must have come.
    if (rebuilder) {
        R_TRY(run_lz4());
        if (!rebuilder->Done()) {
            log_write("[NCZ] the stream of the NCZSECT3 ends before its last LZ4 block\n");
            R_THROW(Result_NczLz4Rebuild);
        }
    }

    // flush remaining data.
    if (is_ncz && inflate_offset) {
        log_write("flushing remaining\n");
        R_TRY(ncz_flush(inflate_offset));
    }

    log_write("decompress thread done!\n");

    // get final hash output.
    sha256ContextGetHash(std::addressof(t->sha256), t->nca->hash);

    R_SUCCEED();
}

// write thread writes data to the nca placeholder.
Result Yati::writeFuncInternal(ThreadData* t) {
    ON_SCOPE_EXIT( t->write_running = false; );

    std::vector<u8> buf;
    buf.reserve(t->max_buffer_size);
    const auto is_file_based_emummc = env::IsFileBaseEmummc();

    while (t->write_offset < t->write_size && R_SUCCEEDED(t->GetResults())) {
        s64 dummy_off;
        R_TRY(t->GetWriteBuf(buf, dummy_off));
        if (buf.empty()) {
            break;
        }

        // NXDock: ncm flushes the placeholder on every write to the SD card (delay_flush in its
        // content manager), so a buffer goes in pieces of at least 4 MiB (the inflate buffer it
        // already has) and not of the 1 MiB an applet reads. File based emuMMC keeps the small
        // pieces and the pause, which it needs.
        const s64 chunk = is_file_based_emummc ? t->read_buffer_size : std::max<s64>(t->read_buffer_size, INFLATE_BUFFER_MAX);
        s64 off{};
        while (off < buf.size() && t->write_offset < t->write_size && R_SUCCEEDED(t->GetResults())) {
            const auto wsize = std::min<s64>(chunk, buf.size() - off);
            R_TRY(ncmContentStorageWritePlaceHolder(std::addressof(cs), std::addressof(t->nca->placeholder_id), t->write_offset, buf.data() + off, wsize));

            off += wsize;
            t->write_offset += wsize;
            ueventSignal(t->GetProgressEvent());

            // todo: check how much time elapsed and sleep the diff
            // rather than always sleeping a fixed amount.
            // ie, writing a small buffer (nca header) should not sleep the full 2 ms.
            if (is_file_based_emummc) {
                svcSleepThread(2e+6); // 2ms
            }
        }
    }

    log_write("finished write thread!\n");
    R_SUCCEED();
}

// NXDock: memory that runs out in a thread of the install is an error of the install, not the
// end of NXDock. Opened from the Album, NXDock ending also closes the HOME menu (2144-0001, #4).
template <typename F>
Result OutOfMemoryIsAnError(const char* thread, F&& run) {
    Result rc = 0;
    if (nxdock::WithinMemory([&] { rc = run(); })) return rc;
    log_write("[NXDock] the %s thread ran out of memory\n", thread);
    nxdock_log_memory("when it ran out");
    return Result_OutOfMemory;
}

void readFunc(void* d) {
    auto t = static_cast<ThreadData*>(d);
    t->SetReadResult(OutOfMemoryIsAnError("read", [t] { return t->yati->readFuncInternal(t); }));
    log_write("read thread returned now\n");
}

void decompressFunc(void* d) {
    log_write("hello decomp thread func\n");
    auto t = static_cast<ThreadData*>(d);
    t->SetDecompressResult(OutOfMemoryIsAnError("decompress", [t] { return t->yati->decompressFuncInternal(t); }));
    log_write("decompress thread returned now\n");
}

void writeFunc(void* d) {
    auto t = static_cast<ThreadData*>(d);
    t->SetWriteResult(OutOfMemoryIsAnError("write", [t] { return t->yati->writeFuncInternal(t); }));
    log_write("write thread returned now\n");
}

// stdio-like wrapper for std::vector
struct BufHelper {
    BufHelper() = default;
    BufHelper(std::span<const u8> data) {
        write(data);
    }

    void write(const void* data, u64 size) {
        if (offset + size >= buf.size()) {
            buf.resize(offset + size);
        }
        std::memcpy(buf.data() + offset, data, size);
        offset += size;
    }

    void write(std::span<const u8> data) {
        write(data.data(), data.size());
    }

    void seek(u64 where_to) {
        offset = where_to;
    }

    [[nodiscard]]
    auto tell() const {
        return offset;
    }

    std::vector<u8> buf{};
    u64 offset{};
};

Yati::Yati(ui::ProgressBox* _pbox, source::Base* _source) : pbox{_pbox}, source{_source} {
    // NXDock: the queue keeps the console awake and the CPU fast (net::Boost) for the whole job.
}

Yati::~Yati() {
    // released in reverse order of acquisition, and only what Setup() got as
    // far as acquiring, see the comment on the flags.
    // note: the ncm handles below don't need the same treatment, they are
    // zero initialised and closing an unopened one is a no-op.
    if (es_init) {
        es::Exit();
    }

    if (ns_init) {
        ns::Exit();
    }

    if (spl_crypto_init) {
        splCryptoExit();
    }

    for (size_t i = 0; i < std::size(NCM_STORAGE_IDS); i++) {
        ncmContentMetaDatabaseClose(std::addressof(ncm_db[i]));
        ncmContentStorageClose(std::addressof(ncm_cs[i]));
    }

    if (system_mounted) {
        fsdevUnmountDevice("SYSTEM");
    }
    if (ncm_init) {
        ncmExit();
    }
}

Result Yati::Setup(const ConfigOverride& override) {
    // NXDock: Sphaira's settings are not there; these are NXDock's choices. Nothing is skipped
    // or converted, every NCA is checked, and the user's prod.keys is never read.
    config.sd_card_install = override.sd_card_install.value_or(true);
    config.allow_downgrade = override.allow_downgrade.value_or(false);
    config.skip_if_already_installed = false;
    config.ticket_only = override.ticket_only.value_or(false);
    config.skip_nca_hash_verify = false;
    config.skip_rsa_header_fixed_key_verify = override.skip_rsa_header_fixed_key_verify.value_or(false);
    config.skip_rsa_npdm_fixed_key_verify = override.skip_rsa_npdm_fixed_key_verify.value_or(false);
    config.ignore_distribution_bit = override.ignore_distribution_bit.value_or(false);
    config.convert_to_common_ticket = false;
    config.convert_to_standard_crypto = false;
    config.lower_master_key = false;
    config.lower_system_version = false;
    config.title_ids = override.title_ids;
    config.repair = override.repair.value_or(false);
    allow_newer_firmware = override.allow_newer_firmware;
    modified_header_ok = override.modified_header_ok;
    resume = override.resume;
    storage_id = config.sd_card_install ? NcmStorageId_SdCard : NcmStorageId_BuiltInUser;

    R_TRY(source->GetOpenResult());

    R_TRY(splCryptoInitialize());
    spl_crypto_init = true;

    R_TRY(ns::Initialize());
    ns_init = true;

    R_TRY(es::Initialize());
    es_init = true;

    // NXDock: Sphaira opens ncm when it starts; NXDock opens it for the install.
    R_TRY(ncmInitialize());
    ncm_init = true;

    for (size_t i = 0; i < std::size(NCM_STORAGE_IDS); i++) {
        R_TRY(ncmOpenContentMetaDatabase(std::addressof(ncm_db[i]), NCM_STORAGE_IDS[i]));
        R_TRY(ncmOpenContentStorage(std::addressof(ncm_cs[i]), NCM_STORAGE_IDS[i]));
    }

    cs = ncm_cs[config.sd_card_install];
    db = ncm_db[config.sd_card_install];

    R_TRY(parse_keys(keys, false));

    // a ticket whose issuer differs from the standard one needs its certificates, which es.cpp
    // reads from the system save; failing to mount only matters for such a ticket.
    FsFileSystem system_fs;
    if (R_SUCCEEDED(fsOpenBisFileSystem(&system_fs, FsBisPartitionId_System, ""))) {
        system_mounted = fsdevMountDevice("SYSTEM", system_fs) >= 0;
        if (!system_mounted) {
            fsFsClose(&system_fs);
        }
    }
    R_SUCCEED();
}

// NXDock: the copy of an NCA from the other storage, checked with its SHA-256 as a download is.
Result Yati::CopyFromOther(std::span<TikCollection> tickets, NcaCollection& nca, NcmContentStorage& other) {
    s64 size{};
    R_TRY(ncmContentStorageGetSizeFromContentId(std::addressof(other), std::addressof(size), std::addressof(nca.content_id)));
    R_UNLESS(size >= s64(sizeof(nca.header)), Result_YatiInvalidNcaSha256);
    R_TRY(ncmContentStorageGeneratePlaceHolderId(std::addressof(cs), std::addressof(nca.placeholder_id)));
    R_TRY(ncmContentStorageCreatePlaceHolder(std::addressof(cs), std::addressof(nca.content_id), std::addressof(nca.placeholder_id), size));
    std::vector<u8> buf(4 * 1024 * 1024);
    Sha256Context sha{};
    sha256ContextCreate(std::addressof(sha));
    // an NCA of a game card image is kept with its distribution type set to system (InstallNca):
    // it is the NCA as shipped when hashed with that byte put back
    Sha256Context shipped{};
    bool card{};
    for (s64 off = 0; off < size;) {
        R_TRY(pbox->ShouldExitResult());
        const s64 n = std::min<s64>(s64(buf.size()), size - off);
        R_TRY(ncmContentStorageReadContentIdFile(std::addressof(other), buf.data(), n, std::addressof(nca.content_id), off));
        if (off == 0) {
            std::memcpy(std::addressof(nca.header), buf.data(), sizeof(nca.header));
            crypto::cryptoAes128Xts(std::addressof(nca.header), std::addressof(nca.header), keys.header_key, 0, 0x200, sizeof(nca.header), false);
            if (nca.header.distribution_type == nca::DistributionType_System) {
                card = true;
                auto as_card = nca.header;
                as_card.distribution_type = nca::DistributionType_GameCard;
                u8 enc[sizeof(nca::Header)];
                crypto::cryptoAes128Xts(std::addressof(as_card), enc, keys.header_key, 0, 0x200, sizeof(enc), true);
                sha256ContextCreate(std::addressof(shipped));
                sha256ContextUpdate(std::addressof(shipped), enc, sizeof(enc));
                sha256ContextUpdate(std::addressof(shipped), buf.data() + sizeof(enc), size_t(n) - sizeof(enc));
            }
        } else if (card) {
            sha256ContextUpdate(std::addressof(shipped), buf.data(), n);
        }
        sha256ContextUpdate(std::addressof(sha), buf.data(), n);
        R_TRY(ncmContentStorageWritePlaceHolder(std::addressof(cs), std::addressof(nca.placeholder_id), off, buf.data(), n));
        off += n;
        pbox->UpdateTransfer(off, size);
    }
    sha256ContextGetHash(std::addressof(sha), nca.hash);
    if (std::memcmp(std::addressof(nca.content_id), nca.hash, sizeof(nca.content_id)) && card) {
        sha256ContextGetHash(std::addressof(shipped), nca.hash);
    }
    R_UNLESS(!std::memcmp(std::addressof(nca.content_id), nca.hash, sizeof(nca.content_id)), Result_YatiInvalidNcaSha256);
    R_TRY(HasRequiredTicket(nca.header, tickets));
    pbox->NcaChecked();
    pbox->AddSaved(u64(size));
    log_write("[NXDock] copied %s from the other storage\n", nca.name.c_str());
    R_SUCCEED();
}

// NXDock: true when the NCA needs no download: kept where it is, or copied from the other storage.
bool Yati::KeptOrCopied(std::span<TikCollection> tickets, NcaCollection& nca) {
    if (!config.reuse_installed || config.repair) {
        return false;
    }
    bool here{};
    if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(cs), std::addressof(here), std::addressof(nca.content_id))) && here) {
        if (R_SUCCEEDED(ncmContentStorageReadContentIdFile(std::addressof(cs), std::addressof(nca.header), sizeof(nca.header), std::addressof(nca.content_id), 0))) {
            crypto::cryptoAes128Xts(std::addressof(nca.header), std::addressof(nca.header), keys.header_key, 0, 0x200, sizeof(nca.header), false);
            s64 size{};
            ncmContentStorageGetSizeFromContentId(std::addressof(cs), std::addressof(size), std::addressof(nca.content_id));
            // NXDock: only one that is whole: its size is the one its header gives. A part cut
            // short (a card with errors) is what a reinstall is for, so it is downloaded again.
            const bool whole = nca.header.magic == NCA3_MAGIC && size > 0 && u64(size) == nca.header.size;
            if (!whole) log_write("[NXDock] %s is here but not whole (%lld of %llu bytes): downloaded again\n", nca.name.c_str(), (long long)size, (unsigned long long)nca.header.size);
            if (whole && R_SUCCEEDED(HasRequiredTicket(nca.header, tickets))) {
                nca.skipped = true;
                pbox->AddSaved(u64(size));
                log_write("[NXDock] kept %s: the console has it\n", nca.name.c_str());
                return true;
            }
        }
    }
    auto& other = ncm_cs[!config.sd_card_install];
    bool there{};
    if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(other), std::addressof(there), std::addressof(nca.content_id))) && there) {
        if (R_SUCCEEDED(CopyFromOther(tickets, nca, other))) {
            return true;
        }
        // the copy did not work out: the download goes on as usual
        log_write("[NXDock] the copy of %s failed; downloading it\n", nca.name.c_str());
        ncmContentStorageDeletePlaceHolder(std::addressof(cs), std::addressof(nca.placeholder_id));
        nca.placeholder_id = {};
        std::memset(nca.hash, 0, sizeof(nca.hash));
        pbox->UpdateTransfer(0, 0);
    }
    return false;
}

Result Yati::InstallNcaInternal(std::span<TikCollection> tickets, NcaCollection& nca) {
    if (KeptOrCopied(tickets, nca)) {
        R_SUCCEED();
    }
    // NXDock: a part checked before the console went off stays as its placeholder (23A)
    if (resume.before) {
        NcmPlaceHolderId ph{};
        if (resume.before(nca.content_id, ph, std::addressof(nca.header), sizeof(nca.header))) {
            bool has{};
            s64 size{};
            if (R_SUCCEEDED(ncmContentStorageHasPlaceHolder(std::addressof(cs), std::addressof(has), std::addressof(ph))) && has &&
                R_SUCCEEDED(ncmContentStorageGetSizeFromPlaceHolderId(std::addressof(cs), std::addressof(size), std::addressof(ph))) && size > 0 &&
                R_SUCCEEDED(HasRequiredTicket(nca.header, tickets))) {
                nca.placeholder_id = ph;
                std::memcpy(nca.hash, std::addressof(nca.content_id), sizeof(nca.content_id));
                pbox->AddSaved(u64(size));
                pbox->NcaChecked();
                log_write("[NXDock] %s kept from before the console went off\n", nca.name.c_str());
                R_SUCCEED();
            }
            // not usable: it goes, and the part comes again
            if (has) {
                ncmContentStorageDeletePlaceHolder(std::addressof(cs), std::addressof(ph));
            }
        } else {
            // NXDock: in the journal, but its header could not be read back: the placeholder is
            // not used, and goes now instead of staying until Space cleans it
            const NcmPlaceHolderId none{};
            bool has{};
            if (std::memcmp(&ph, &none, sizeof(ph)) != 0 && R_SUCCEEDED(ncmContentStorageHasPlaceHolder(std::addressof(cs), std::addressof(has), std::addressof(ph))) && has) {
                ncmContentStorageDeletePlaceHolder(std::addressof(cs), std::addressof(ph));
            }
        }
    }
    if (config.skip_if_already_installed || config.ticket_only || config.repair) {
        R_TRY(ncmContentStorageHas(std::addressof(cs), std::addressof(nca.skipped), std::addressof(nca.content_id)));
        if (nca.skipped) {
            log_write("\tskipped nca as it's already installed ncmContentStorageHas()\n");
            R_TRY(ncmContentStorageReadContentIdFile(std::addressof(cs), std::addressof(nca.header), sizeof(nca.header), std::addressof(nca.content_id), 0));
            crypto::cryptoAes128Xts(std::addressof(nca.header), std::addressof(nca.header), keys.header_key, 0, 0x200, sizeof(nca.header), false);

            R_TRY(HasRequiredTicket(nca.header, tickets));
            R_SUCCEED();
        }
    }

    log_write("generateing placeholder\n");
    R_TRY(ncmContentStorageGeneratePlaceHolderId(std::addressof(cs), std::addressof(nca.placeholder_id)));
    log_write("creating placeholder\n");
    R_TRY(ncmContentStorageCreatePlaceHolder(std::addressof(cs), std::addressof(nca.content_id), std::addressof(nca.placeholder_id), nca.size));
    if (resume.part) {
        resume.part(nca.content_id, nca.placeholder_id, nca.size, false, nullptr, 0);
    }

    log_write("opening thread\n");
    ThreadData t_data{this, tickets, std::addressof(nca)};
    t_data.pbox = pbox;

    #define READ_THREAD_CORE 1
    #define DECOMPRESS_THREAD_CORE 2
    #define WRITE_THREAD_CORE 0
    // #define READ_THREAD_CORE 2
    // #define DECOMPRESS_THREAD_CORE 2
    // #define WRITE_THREAD_CORE 2

    Thread t_read{};
    R_TRY(utils::CreateThread(&t_read, readFunc, std::addressof(t_data), 1024*64, 0x2D, READ_THREAD_CORE));
    ON_SCOPE_EXIT(threadClose(&t_read));

    Thread t_decompress{};
    R_TRY(utils::CreateThread(&t_decompress, decompressFunc, std::addressof(t_data), 1024*64, 0x2D, DECOMPRESS_THREAD_CORE));
    ON_SCOPE_EXIT(threadClose(&t_decompress));

    Thread t_write{};
    R_TRY(utils::CreateThread(&t_write, writeFunc, std::addressof(t_data), 1024*64, 0x2D, WRITE_THREAD_CORE));
    ON_SCOPE_EXIT(threadClose(&t_write));

    log_write("starting threads\n");
    R_TRY(threadStart(std::addressof(t_read)));
    ON_SCOPE_EXIT(threadWaitForExit(std::addressof(t_read)));

    // NXDock: a thread that does not start is told to the ones that did, as if it had ended:
    // they wait for it in a loop and would wait until the user cancelled
    if (const Result rc = threadStart(std::addressof(t_decompress)); R_FAILED(rc)) {
        t_data.decompress_running = false;
        t_data.write_running = false;
        return rc;
    }
    ON_SCOPE_EXIT(threadWaitForExit(std::addressof(t_decompress)));

    if (const Result rc = threadStart(std::addressof(t_write)); R_FAILED(rc)) {
        t_data.write_running = false;
        return rc;
    }
    ON_SCOPE_EXIT(threadWaitForExit(std::addressof(t_write)));

    const auto waiter_progress = waiterForUEvent(t_data.GetProgressEvent());
    const auto waiter_cancel = waiterForUEvent(pbox->GetCancelEvent());
    const auto waiter_done = waiterForUEvent(t_data.GetDoneEvent());

    for (;;) {
        s32 idx;
        if (R_FAILED(waitMulti(&idx, UINT64_MAX, waiter_progress, waiter_cancel, waiter_done))) {
            break;
        }

        if (!idx) {
            pbox->UpdateTransfer(t_data.GetWriteOffset(), t_data.GetWriteSize());
        } else {
            break;
        }
    }

    // wait for all threads to close.
    log_write("waiting for threads to close\n");
    while (t_data.IsAnyRunning()) {
        t_data.WakeAllThreads();
        pbox->Yield();

        if (R_FAILED(waitSingleHandle(t_read.handle, 1000))) {
            continue;
        } else if (R_FAILED(waitSingleHandle(t_decompress.handle, 1000))) {
            continue;
        } else if (R_FAILED(waitSingleHandle(t_write.handle, 1000))) {
            continue;
        }
        break;
    }
    log_write("threads closed\n");

    // if any of the threads failed, wake up all threads so they can exit.
    if (R_FAILED(t_data.GetResults())) {
        log_write("some reads failed, waking threads: %s\n", nca.name.c_str());
        log_write("returning due to fail: %s\n", nca.name.c_str());
        return t_data.GetResults();
    }
    R_TRY(t_data.GetResults());

    NcmContentId content_id{};
    std::memcpy(std::addressof(content_id), nca.hash, sizeof(content_id));

    log_write("old id: %s new id: %s\n", utils::hexIdToStr(nca.content_id).str, utils::hexIdToStr(content_id).str);
    // NXDock: the hash is of the NCA as shipped, so it is checked even when the header changed.
    if (!config.skip_nca_hash_verify) {
        if (std::memcmp(&nca.content_id, nca.hash, sizeof(nca.content_id))) {
            log_write("nca hash is invalid!!!!\n");
            R_UNLESS(!std::memcmp(&nca.content_id, nca.hash, sizeof(nca.content_id)), Result_YatiInvalidNcaSha256);
        } else {
            log_write("nca hash is valid!\n");
        }
    } else {
        log_write("skipping nca sha256 verify\n");
    }
    if (resume.part) {
        // on the card for good before the journal says it is checked (23A)
        ncmContentStorageFlushPlaceHolder(std::addressof(cs));
        resume.part(nca.content_id, nca.placeholder_id, nca.size, true, std::addressof(nca.header), sizeof(nca.header));
    }
    pbox->NcaChecked();

    R_SUCCEED();
}

Result Yati::InstallNca(std::span<TikCollection> tickets, NcaCollection& nca) {
    log_write("in install nca\n");
    pbox->NewTransfer(nca.name);
    keys::parse_hex_key(std::addressof(nca.content_id), nca.name.c_str());

    R_TRY(InstallNcaInternal(tickets, nca));

    fs::FsPath path;
    if (nca.skipped) {
        R_TRY(ncmContentStorageGetPath(std::addressof(cs), path, sizeof(path), std::addressof(nca.content_id)));
    } else {
        R_TRY(ncmContentStorageFlushPlaceHolder(std::addressof(cs)));
        R_TRY(ncmContentStorageGetPlaceHolderPath(std::addressof(cs), path, sizeof(path), std::addressof(nca.placeholder_id)));
    }

    // NXDock: the name and icon come from the library app, so the control NCA is not read here.
    R_SUCCEED();
}

Result Yati::InstallCnmtNca(std::span<TikCollection> tickets, CnmtCollection& cnmt, const container::Collections& collections) {
    R_TRY(InstallNca(tickets, cnmt));

    fs::FsPath path;
    if (cnmt.skipped) {
        R_TRY(ncmContentStorageGetPath(std::addressof(cs), path, sizeof(path), std::addressof(cnmt.content_id)));
    } else {
        R_TRY(ncmContentStorageFlushPlaceHolder(std::addressof(cs)));
        R_TRY(ncmContentStorageGetPlaceHolderPath(std::addressof(cs), path, sizeof(path), std::addressof(cnmt.placeholder_id)));
    }

    ncm::PackagedContentMeta header;
    std::vector<NcmPackagedContentInfo> infos;
    R_TRY(nca::ParseCnmt(path, cnmt.header.program_id, header, cnmt.extended_header, infos));

    // NXDock: since 17.0.0 the cnmt says the console it is for (0 = Switch 1, 1 = Switch 2);
    // content for Switch 2 is refused before any NCA of it is written.
    R_UNLESS(header.content_meta_platform == 0, Result_Switch2Content);

    for (const auto& packed_info : infos) {
        const auto& info = packed_info.info;
        if (info.content_type == NcmContentType_DeltaFragment) {
            continue;
        }

        // NXDock: the file whose name starts with the content ID, not one that holds it anywhere:
        // the ID it is installed under is read from its name (InstallNca)
        const auto str = utils::hexIdToStr(info.content_id);
        const auto it = std::ranges::find_if(collections, [&str](auto& e){
            return e.name.rfind(str.str, 0) == 0;
        });

        R_UNLESS(it != collections.cend(), Result_YatiNcaNotFound);

        log_write("found: %s\n", str.str);
        cnmt.infos.emplace_back(packed_info);
        auto& nca = cnmt.ncas.emplace_back(*it);
        nca.type = info.content_type;
    }

    // update header
    cnmt.meta_header = header.meta_header;
    cnmt.meta_header.content_count = cnmt.infos.size() + 1;
    cnmt.meta_header.storage_id = 0;

    cnmt.key.id = header.title_id;
    cnmt.key.version = header.title_version;
    cnmt.key.type = header.meta_type;
    cnmt.key.install_type = NcmContentInstallType_Full;
    std::memset(cnmt.key.padding, 0, sizeof(cnmt.key.padding));

    cnmt.content_info.content_id = cnmt.content_id;
    cnmt.content_info.content_type = NcmContentType_Meta;
    cnmt.content_info.attr = 0;
    ncmU64ToContentInfoSize(cnmt.size, &cnmt.content_info);
    cnmt.content_info.id_offset = 0;

    if (config.lower_system_version) {
        auto extended_header = (ncm::ExtendedHeader*)cnmt.extended_header.data();
        log_write("patching version\n");
        if (cnmt.key.type == NcmContentMetaType_Application) {
            extended_header->application.required_system_version = 0;
        } else if (cnmt.key.type == NcmContentMetaType_Patch) {
            extended_header->patch.required_system_version = 0;
        }
    }

    // a DLC asking for a newer version of its game than the console has: the console would offer
    // the update each time the game starts, even offline, and the DLC is recorded asking for the
    // version the console has, as other installers do. Its files are not touched (#18)
    if (cnmt.key.type == NcmContentMetaType_AddOnContent && cnmt.extended_header.size() >= sizeof(NcmAddOnContentMetaExtendedHeader)) {
        auto extended_header = (ncm::ExtendedHeader*)cnmt.extended_header.data();
        const u64 app = (cnmt.key.id - 0x1000) & ~u64(0xFFF);
        u32 have = 0;
        nxdock::DlcNeedsOnConsole(app, &have);
        if (extended_header->addon.required_application_version > have) {
            log_write("[NXDock] the DLC asks for version %u of its game, the console has %u: recorded as %u\n",
                      extended_header->addon.required_application_version, have, have);
            extended_header->addon.required_application_version = have;
        }
    }

    // sort ncas
    const auto sorter = [](NcaCollection& lhs, NcaCollection& rhs) -> bool {
        return lhs.type > rhs.type;
    };

    std::ranges::sort(cnmt.ncas, sorter);

    log_write("found all cnmts\n");
    R_SUCCEED();
}

Result Yati::ParseTicketsIntoCollection(std::vector<TikCollection>& tickets, const container::Collections& collections, bool read_data) {
    for (const auto& collection : collections) {
        if (collection.name.ends_with(".tik")) {
            TikCollection entry{};
            keys::parse_hex_key(entry.rights_id.c, collection.name.c_str());
            const auto str = collection.name.substr(0, collection.name.length() - 4) + ".cert";

            const auto cert = std::ranges::find_if(collections, [&str](auto& e){
                return e.name.find(str) != e.name.npos;
            });

            R_UNLESS(cert != collections.cend(), Result_YatiCertNotFound);
            // NXDock: a ticket is 0x2C0 to 0x400 bytes and its certificates a few KiB; larger
            // means a damaged file, and the memory is not taken for it.
            R_UNLESS(collection.size <= 0x1000 && cert->size <= 0x10000, Result_EsBadTicketSize);
            entry.ticket.resize(collection.size);
            entry.cert.resize(cert->size);

            // only supported on non-stream installs.
            if (read_data) {
                u64 bytes_read;
                R_TRY(source->Read(entry.ticket.data(), collection.offset, entry.ticket.size(), &bytes_read));
                R_TRY(source->Read(entry.cert.data(), cert->offset, entry.cert.size(), &bytes_read));
            }

            tickets.emplace_back(entry);
        }
    }

    R_SUCCEED();
}

Result Yati::GetLatestVersion(const CnmtCollection& cnmt, u32& version_out, bool& skip) {
    const auto app_id = ncm::GetAppId(cnmt.key);
    // NXDock: the version the console launches is the game's or its update's. A DLC counts in
    // steps of its own (0x10000 a version): taken in, it asked for an update the console did not
    // have before the game would start.
    const auto launches = [](u8 type) { return type == NcmContentMetaType_Application || type == NcmContentMetaType_Patch; };
    version_out = launches(cnmt.key.type) ? cnmt.key.version : 0;

    for (auto& db : ncm_db) {
        s32 db_list_total;
        s32 db_list_count;
        std::vector<NcmContentMetaKey> keys(1);
        if (R_SUCCEEDED(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(db_list_total), std::addressof(db_list_count), keys.data(), keys.size(), NcmContentMetaType_Unknown, app_id, 0, UINT64_MAX, NcmContentInstallType_Full))) {
            if (db_list_total != keys.size()) {
                keys.resize(db_list_total);
                if (keys.size()) {
                    R_TRY(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(db_list_total), std::addressof(db_list_count), keys.data(), keys.size(), NcmContentMetaType_Unknown, app_id, 0, UINT64_MAX, NcmContentInstallType_Full));
                }
            }

            for (auto& key : keys) {
                log_write("found record: %016lX type: %u version: %u\n", key.id, key.type, key.version);

                if (key.id == cnmt.key.id && cnmt.key.version == key.version && config.skip_if_already_installed) {
                    log_write("skipping as already installed\n");
                    skip = true;
                }

                // check if we are downgrading
                if (cnmt.key.type == NcmContentMetaType_Patch) {
                    if (cnmt.key.type == key.type && cnmt.key.version < key.version && !config.allow_downgrade) {
                        log_write("skipping due to it being lower\n");
                        skip = true;
                        older_skipped = true; // NXDock: said as such when nothing else is installed
                    }
                } else if (launches(key.type)) {
                    version_out = std::max(version_out, key.version);
                }
            }
        }
    }

    R_SUCCEED();
}

Result Yati::ShouldSkip(const CnmtCollection& cnmt, bool& skip) {
    if (!skip && config.skip_if_already_installed) {
        bool has;
        R_TRY(ncmContentMetaDatabaseHas(std::addressof(db), std::addressof(has), std::addressof(cnmt.key)));
        if (has) {
            log_write("\tskipping: [ncmContentMetaDatabaseHas()]\n");
            skip = true;
        }
    }

    // skip invalid types
    if (!skip) {
        if (!(cnmt.key.type & 0x80)) {
            log_write("\tskipping: invalid: %u\n", cnmt.key.type);
            skip = true;
        } else if (!config.title_ids.empty() && std::ranges::find(config.title_ids, cnmt.key.id) == config.title_ids.end()) {
            log_write("\tskipping: not selected: %016lX\n", cnmt.key.id);
            skip = true;
        } else if (config.skip_base && cnmt.key.type == NcmContentMetaType_Application) {
            log_write("\tskipping: [NcmContentMetaType_Application]\n");
            skip = true;
        } else if (config.skip_patch && cnmt.key.type == NcmContentMetaType_Patch) {
            log_write("\tskipping: [NcmContentMetaType_Application]\n");
            skip = true;
        } else if (config.skip_addon && cnmt.key.type == NcmContentMetaType_AddOnContent) {
            log_write("\tskipping: [NcmContentMetaType_AddOnContent]\n");
            skip = true;
        } else if (config.skip_data_patch && cnmt.key.type == NcmContentMetaType_DataPatch) {
            log_write("\tskipping: [NcmContentMetaType_DataPatch]\n");
            skip = true;
        }
    }

    R_SUCCEED();
}

Result Yati::ImportTickets(std::span<TikCollection> tickets) {
    for (auto& ticket : tickets) {
        if (ticket.required || config.ticket_only) {
            if (config.skip_ticket) {
                log_write("WARNING: skipping ticket install, but it's required!\n");
            } else {
                if (!ticket.patched) {
                    log_write("patching ticket\n");
                    R_TRY(es::PatchTicket(ticket.ticket, ticket.cert, ticket.key_gen, keys, config.convert_to_common_ticket));
                    ticket.patched = true;
                }

                log_write("installing ticket\n");
                R_TRY(es::ImportTicket(ticket.ticket.data(), ticket.ticket.size(), ticket.cert.data(), ticket.cert.size()));
                ticket.required = false;
            }
        }
    }

    R_SUCCEED();
}

Result Yati::RemoveInstalledNcas(const CnmtCollection& cnmt) {
    const auto app_id = ncm::GetAppId(cnmt.key);

    // remove current entries (if any).
    s32 db_list_total;
    s32 db_list_count;
    u64 id_min = cnmt.key.id;
    u64 id_max = cnmt.key.id;

    // if installing a patch, remove all previously installed patches.
    if (cnmt.key.type == NcmContentMetaType_Patch) {
        id_min = 0;
        id_max = UINT64_MAX;
    }

    // NXDock: this runs once the new version is registered. Its own key on the storage it went to
    // and its NCAs there are what stays.
    const auto in_new = [&](const NcmContentId& id) {
        if (!std::memcmp(&cnmt.content_id, &id, sizeof(id))) return true;
        return std::ranges::any_of(cnmt.infos, [&](const auto& e) { return !std::memcmp(&e.info.content_id, &id, sizeof(id)); });
    };

    log_write("listing keys\n");
    for (size_t i = 0; i < std::size(NCM_STORAGE_IDS); i++) {
        auto& cs = ncm_cs[i];
        auto& db = ncm_db[i];
        const bool new_storage = NCM_STORAGE_IDS[i] == storage_id;

        std::vector<NcmContentMetaKey> keys(1);
        R_TRY(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(db_list_total), std::addressof(db_list_count), keys.data(), keys.size(), static_cast<NcmContentMetaType>(cnmt.key.type), app_id, id_min, id_max, NcmContentInstallType_Full));

        if (db_list_total != keys.size()) {
            keys.resize(db_list_total);
            if (keys.size()) {
                R_TRY(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(db_list_total), std::addressof(db_list_count), keys.data(), keys.size(), static_cast<NcmContentMetaType>(cnmt.key.type), app_id, id_min, id_max, NcmContentInstallType_Full));
            }
        }

        if (db_list_count < s32(keys.size())) keys.resize(size_t(std::max(db_list_count, 0)));

        for (const auto& key : keys) {
            log_write("found key: 0x%016lX type: %u version: %u\n", key.id, key.type, key.version);
            if (new_storage && !std::memcmp(&key, &cnmt.key, sizeof(key))) {
                log_write("the key just registered: kept\n");
                continue;
            }
            NcmContentMetaHeader header;
            u64 out_size;
            log_write("trying to get from db\n");
            R_TRY(ncmContentMetaDatabaseGet(std::addressof(db), std::addressof(key), std::addressof(out_size), std::addressof(header), sizeof(header)));
            R_UNLESS(out_size == sizeof(header), Result_YatiNcmDbCorruptHeader);
            log_write("trying to list infos\n");

            std::vector<NcmContentInfo> infos(header.content_count);
            s32 content_info_out;
            R_TRY(ncmContentMetaDatabaseListContentInfo(std::addressof(db), std::addressof(content_info_out), infos.data(), infos.size(), std::addressof(key), 0));
            R_UNLESS(content_info_out == infos.size(), Result_YatiNcmDbCorruptInfos);
            log_write("size matches\n");

            // NXDock: the meta goes first, so a failure below leaves NCAs nobody points to (Space
            // cleans them) and never a meta pointing to NCAs that are gone
            log_write("trying to remove it\n");
            R_TRY(ncmContentMetaDatabaseRemove(std::addressof(db), std::addressof(key)));
            R_TRY(ncmContentMetaDatabaseCommit(std::addressof(db)));

            for (const auto& info : infos) {
                const auto it = std::ranges::find_if(cnmt.ncas, [&info](auto& e){
                    return !std::memcmp(&e.content_id, &info.content_id, sizeof(e.content_id));
                });

                // don't delete the nca if we skipped the install.
                if ((it != cnmt.ncas.cend() && it->skipped) || (!std::memcmp(&cnmt.content_id, &info.content_id, sizeof(cnmt.content_id)) && cnmt.skipped)) {
                    continue;
                }
                // NXDock: nor one the new version uses on this storage
                if (new_storage && in_new(info.content_id)) {
                    continue;
                }

                // NXDock: one already missing does not stop the rest
                const Result drc = ncm::Delete(std::addressof(cs), std::addressof(info.content_id));
                if (R_FAILED(drc)) log_write("[NXDock] an old NCA was not deleted: 0x%X\n", drc);
            }
            log_write("all done with this key\n\n");
        }
    }

    log_write("done with keys\n");

    // NXDock: a game at the version of an update is one optimized, its update merged in. No update
    // may stay under it: the console would read that update over it, and the update reads the base
    // game that is no longer there (the game is closed with an error).
    if (nxdock::IsMergedGame(cnmt.key.type, cnmt.key.version)) {
        R_TRY(RemoveMergedUpdates(cnmt));
    }
    R_SUCCEED();
}

// NXDock: every update of the game at or below the version of the game installed, on both
// storages, with its NCAs. A newer update stays, as the console would run it.
Result Yati::RemoveMergedUpdates(const CnmtCollection& cnmt) {
    const auto app_id = ncm::GetAppId(cnmt.key);
    // the NCAs of the game just installed: an update made from the same version shares some of
    // them (its control NCA), which stay on the storage the game went to
    std::vector<nxdock::ContentId> in_game;
    const auto keep = [&](const NcmContentId& id) {
        nxdock::ContentId bytes{};
        std::memcpy(bytes.data(), id.c, bytes.size());
        in_game.push_back(bytes);
    };
    keep(cnmt.content_id);
    for (const auto& info : cnmt.infos) {
        keep(info.info.content_id);
    }
    for (size_t i = 0; i < std::size(NCM_STORAGE_IDS); i++) {
        auto& cs = ncm_cs[i];
        auto& db = ncm_db[i];
        const bool game_storage = NCM_STORAGE_IDS[i] == storage_id;
        s32 total = 0, count = 0;
        std::vector<NcmContentMetaKey> keys(8);
        R_TRY(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(total), std::addressof(count), keys.data(), s32(keys.size()), NcmContentMetaType_Patch, app_id, 0, UINT64_MAX, NcmContentInstallType_Full));
        if (total > s32(keys.size())) {
            keys.resize(size_t(total));
            R_TRY(ncmContentMetaDatabaseList(std::addressof(db), std::addressof(total), std::addressof(count), keys.data(), s32(keys.size()), NcmContentMetaType_Patch, app_id, 0, UINT64_MAX, NcmContentInstallType_Full));
        }
        keys.resize(size_t(count));
        for (const auto& key : keys) {
            if (!nxdock::UpdateIsInGame(cnmt.key.type, cnmt.key.version, key.type, key.version)) continue;
            log_write("[NXDock] the update %016lX v%u is in the game v%u: removed\n", key.id, key.version, cnmt.key.version);
            NcmContentMetaHeader header;
            u64 out_size = 0;
            R_TRY(ncmContentMetaDatabaseGet(std::addressof(db), std::addressof(key), std::addressof(out_size), std::addressof(header), sizeof(header)));
            R_UNLESS(out_size == sizeof(header), Result_YatiNcmDbCorruptHeader);
            std::vector<NcmContentInfo> infos(header.content_count);
            s32 read = 0;
            R_TRY(ncmContentMetaDatabaseListContentInfo(std::addressof(db), std::addressof(read), infos.data(), s32(infos.size()), std::addressof(key), 0));
            R_UNLESS(read == s32(infos.size()), Result_YatiNcmDbCorruptInfos);
            for (const auto& info : infos) {
                if (game_storage && nxdock::ContentInGame(in_game, info.content_id.c)) {
                    log_write("[NXDock] an NCA of the update is in the game too: kept\n");
                    continue;
                }
                bool has{};
                if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(cs), std::addressof(has), std::addressof(info.content_id))) && has) {
                    R_TRY(ncm::Delete(std::addressof(cs), std::addressof(info.content_id)));
                }
            }
            R_TRY(ncmContentMetaDatabaseRemove(std::addressof(db), std::addressof(key)));
            R_TRY(ncmContentMetaDatabaseCommit(std::addressof(db)));
            removed_updates.push_back(key);
        }
    }
    R_SUCCEED();
}

Result Yati::RegisterNcas(const CnmtCollection& cnmt, bool& had_key) {
    had_key = false;
    R_TRY(ncmContentMetaDatabaseHas(std::addressof(db), std::addressof(had_key), std::addressof(cnmt.key)));

    // register all nca's
    if (!cnmt.skipped) {
        log_write("registering cnmt nca\n");
        R_TRY(ncm::Register(std::addressof(cs), std::addressof(cnmt.content_id), std::addressof(cnmt.placeholder_id)));
        log_write("registered cnmt nca\n");
    }

    for (auto& nca : cnmt.ncas) {
        if (!nca.skipped && nca.type != NcmContentType_DeltaFragment) {
            log_write("registering nca: %s\n", nca.name.c_str());
            R_TRY(ncm::Register(std::addressof(cs), std::addressof(nca.content_id), std::addressof(nca.placeholder_id)));
            log_write("registered nca: %s\n", nca.name.c_str());
        }
    }

    log_write("register'd all ncas\n");

    // build ncm meta and push to the database.
    BufHelper buf{};
    buf.write(std::addressof(cnmt.meta_header), sizeof(cnmt.meta_header));
    buf.write(cnmt.extended_header.data(), cnmt.extended_header.size());
    buf.write(std::addressof(cnmt.content_info), sizeof(cnmt.content_info));

    for (auto& info : cnmt.infos) {
        buf.write(std::addressof(info.info), sizeof(info.info));
    }

    pbox->NewTransfer("Updating ncm database");
    R_TRY(ncmContentMetaDatabaseSet(std::addressof(db), std::addressof(cnmt.key), buf.buf.data(), buf.tell()));
    R_TRY(ncmContentMetaDatabaseCommit(std::addressof(db)));
    R_SUCCEED();
}

Result Yati::PushRecord(const CnmtCollection& cnmt, u32 latest_version_num) {
    const auto app_id = ncm::GetAppId(cnmt.key);

    // push record.
    ncm::ContentStorageRecord content_storage_record{};
    content_storage_record.key = cnmt.key;
    content_storage_record.storage_id = storage_id;
    pbox->NewTransfer("Pushing application record");

    R_TRY(ns::PushApplicationRecord(app_id, std::addressof(content_storage_record), 1));
    // NXDock: the updates removed for an optimized game leave the record, or the console would
    // still look for them
    if (!removed_updates.empty()) {
        std::vector<ncm::ContentStorageRecord> records;
        R_TRY(ns::GetApplicationRecords(app_id, records));
        std::vector<ncm::ContentStorageRecord> kept;
        for (const auto& r : records) {
            const bool removed = std::ranges::any_of(removed_updates, [&](const NcmContentMetaKey& k) {
                return r.key.id == k.id && r.key.version == k.version && r.key.type == k.type;
            });
            if (!removed) kept.push_back(r);
        }
        if (kept.size() != records.size()) {
            R_TRY(ns::DeleteApplicationRecord(app_id));
            R_TRY(ns::PushApplicationRecord(app_id, kept.data(), u32(kept.size())));
        }
        removed_updates.clear();
    }
    // NXDock: the launch version is a help to the console, not part of the game: a failure is
    // written down and the install stays
    if (hosversionAtLeast(6,0,0)) {
        Result arc = avmInitialize();
        if (R_SUCCEEDED(arc)) {
            arc = avmPushLaunchVersion(app_id, latest_version_num);
            avmExit();
        }
        if (R_FAILED(arc)) log_write("[NXDock] the launch version was not pushed: 0x%X\n", arc);
    }
    log_write("pushed\n");

    R_SUCCEED();
}

// NXDock: the space the install takes and the firmware it needs, checked once every cnmt is read
// (they are small) and before any large NCA is downloaded.
Result Yati::CheckBeforeInstall(std::span<const CnmtCollection> cnmts, std::span<const char> skip, bool check_space) {
    u64 needed{};
    u32 ncas{};
    u32 firmware{};
    for (size_t i = 0; i < cnmts.size(); i++) {
        if (skip[i]) {
            continue;
        }
        const auto& cnmt = cnmts[i];
        // the cnmt NCA itself, written and checked already.
        needed += cnmt.size;
        ncas++;
        for (const auto& packed : cnmt.infos) {
            u64 size;
            ncmContentInfoSizeToU64(&packed.info, &size);
            if (resume.before) {
                // a part checked before the console went off is on the card already (23A)
                NcmPlaceHolderId ph{};
                bool there = false; // still on the card: Space or another tool may have taken it
                if (resume.before(packed.info.content_id, ph, nullptr, 0) &&
                    R_SUCCEEDED(ncmContentStorageHasPlaceHolder(std::addressof(cs), std::addressof(there), std::addressof(ph))) && there) {
                    continue;
                }
            }
            if (config.repair || config.reuse_installed) {
                // a repair, or an install that keeps what is there (16A), writes only what the
                // storage does not have
                bool has{};
                if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(cs), std::addressof(has), std::addressof(packed.info.content_id))) && has) {
                    continue;
                }
            }
            needed += size;
            ncas++;
        }
        const auto ext = (const ncm::ExtendedHeader*)cnmt.extended_header.data();
        if (cnmt.key.type == NcmContentMetaType_Application && cnmt.extended_header.size() >= sizeof(ext->application)) {
            firmware = std::max(firmware, ext->application.required_system_version);
        } else if (cnmt.key.type == NcmContentMetaType_Patch && cnmt.extended_header.size() >= sizeof(ext->patch)) {
            firmware = std::max(firmware, ext->patch.required_system_version);
        }
    }
    pbox->SetPlan(needed, ncas);

    // the version as the cnmt writes it: major << 26 | minor << 20 | micro << 16.
    const u32 hos = hosversionGet();
    const u32 current = (HOSVER_MAJOR(hos) << 26) | (HOSVER_MINOR(hos) << 20) | (HOSVER_MICRO(hos) << 16);
    log_write("[NXDock] needs %zu bytes in %u ncas, firmware 0x%X, console 0x%X\n", size_t(needed), ncas, firmware, current);
    if (firmware && (firmware & 0xFFFF0000) > current && !allow_newer_firmware) {
        pbox->SetNeeded(needed, firmware);
        R_THROW(Result_FirmwareTooOld);
    }

    if (!check_space) {
        R_SUCCEED(); // a stream: the parts are written already
    }
    s64 free_space{};
    R_TRY(ncmContentStorageGetFreeSpaceSize(std::addressof(cs), std::addressof(free_space)));
    // a margin for the file system and the record.
    constexpr u64 margin = 1024 * 1024 * 64;
    if (u64(free_space) < needed + margin) {
        pbox->SetNeeded(needed + margin, 0);
        R_THROW(Result_NotEnoughSpace);
    }
    R_SUCCEED();
}

// NXDock: takes back what RegisterNcas did when it stopped half way.
void Yati::UndoRegister(const CnmtCollection& cnmt, bool remove_meta) {
    log_write("[NXDock] undoing the register of %016lX\n", cnmt.key.id);
    for (const auto& nca : cnmt.ncas) {
        if (!nca.skipped && nca.type != NcmContentType_DeltaFragment) {
            bool has{};
            if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(cs), std::addressof(has), std::addressof(nca.content_id))) && has) {
                ncm::Delete(std::addressof(cs), std::addressof(nca.content_id));
            }
        }
    }
    if (!cnmt.skipped) {
        bool has{};
        if (R_SUCCEEDED(ncmContentStorageHas(std::addressof(cs), std::addressof(has), std::addressof(cnmt.content_id))) && has) {
            ncm::Delete(std::addressof(cs), std::addressof(cnmt.content_id));
        }
    }
    // a meta that was there before stays: it is the version installed before this one
    bool has_key{};
    if (remove_meta && R_SUCCEEDED(ncmContentMetaDatabaseHas(std::addressof(db), std::addressof(has_key), std::addressof(cnmt.key))) && has_key) {
        ncmContentMetaDatabaseRemove(std::addressof(db), std::addressof(cnmt.key));
        ncmContentMetaDatabaseCommit(std::addressof(db));
    }
}

// NXDock: an official update over a game NXDock compressed, or over an optimized one, would stop
// it: it reads the original game by places that are no longer there (error 2002-4021). It is not
// installed, and the error says what works (update_over_game.hpp). Not when its game comes in the
// same install, in place of the one installed.
Result CheckUpdatesOverGames(ui::ProgressBox* pbox, const std::vector<CnmtCollection>& cnmts, const std::vector<char>& skips) {
    for (size_t i = 0; i < cnmts.size(); i++) {
        if (skips[i] || cnmts[i].key.type != NcmContentMetaType_Patch) continue;
        const u64 app = ncm::GetAppId(cnmts[i].key);
        bool with_game = false;
        for (size_t j = 0; j < cnmts.size(); j++) {
            with_game |= !skips[j] && cnmts[j].key.type == NcmContentMetaType_Application && cnmts[j].key.id == app;
        }
        if (with_game) continue;
        const auto base = nxdock::BaseGameOf(app);
        const auto over = nxdock::UpdateOverGame(base, cnmts[i].key.version);
        if (over == nxdock::UpdateOver::InGame) {
            log_write("[NXDock] the update v%u is in the game v%u already: not installed\n", cnmts[i].key.version, base.version);
            R_THROW(Result_UpdateInGame);
        }
        if (over == nxdock::UpdateOver::Breaks) {
            log_write("[NXDock] the update v%u over the game v%u (%s): it would not start, not installed\n", cnmts[i].key.version, base.version,
                      base.merged && base.recipe && !base.base_bytes ? "merged, without the bytes of the original" : base.compressed ? "compressed" : "optimized");
            R_THROW(Result_UpdateStopsGame);
        }
        if (over == nxdock::UpdateOver::MergedAfter && base.program_size) {
            // NXDock (M9): merged right after it is installed, which writes a program as large as
            // the one there: both must fit, or the update stays out (installed alone, it would
            // leave the game unable to start)
            u64 update = cnmts[i].size;
            for (const auto& packed : cnmts[i].infos) {
                u64 size = 0;
                ncmContentInfoSizeToU64(&packed.info, &size);
                update += size;
            }
            NcmContentStorage cs{};
            const NcmStorageId sid = base.nand ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard;
            if (R_SUCCEEDED(ncmOpenContentStorage(&cs, sid))) {
                s64 free_space = 0, total = 0;
                const bool known = R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(&cs, &free_space)) &&
                                   R_SUCCEEDED(ncmContentStorageGetTotalSpaceSize(&cs, &total));
                ncmContentStorageClose(&cs);
                const u64 needed = update + base.program_size + nxdock::RoomMargin(total);
                if (known && u64(free_space) < needed) {
                    log_write("[NXDock] the update v%u and its merge need %llu bytes, %lld free: not installed\n", cnmts[i].key.version,
                              (unsigned long long)needed, (long long)free_space);
                    pbox->SetNeeded(needed, 0);
                    R_THROW(Result_NotEnoughSpace);
                }
            }
        }
    }
    R_SUCCEED();
}

// NXDock: all or nothing. Every cnmt is read, the space and firmware are checked, every NCA is
// written to a placeholder and its SHA-256 compared with its content id; only then is anything
// registered. When something fails before that point, the placeholders are deleted and the
// console is as it was. A failure while registering takes back what this install registered.
Result InstallInternal(ui::ProgressBox* pbox, source::Base* source, const container::Collections& collections, const ConfigOverride& override) {
    auto yati = std::make_unique<Yati>(pbox, source);
    R_TRY(yati->Setup(override));
    yati->config.reuse_installed = true;

    pbox->SetPhase(ui::ProgressBox::Phase::Reading);
    std::vector<TikCollection> tickets{};
    R_TRY(yati->ParseTicketsIntoCollection(tickets, collections, true));

    std::vector<CnmtCollection> cnmts{};
    for (const auto& collection : collections) {
        log_write("found collection: %s\n", collection.name.c_str());
        if (collection.name.ends_with(".cnmt.nca") || collection.name.ends_with(".cnmt.ncz")) {
            auto& cnmt = cnmts.emplace_back(NcaCollection{collection});
            cnmt.type = NcmContentType_Meta;
        }
    }
    R_UNLESS(!cnmts.empty(), Result_YatiNcaNotFound);

    // whatever happens, no placeholder is left behind (a registered one is gone already).
    ON_SCOPE_EXIT(
        for (auto& cnmt : cnmts) {
            ncmContentStorageDeletePlaceHolder(std::addressof(yati->cs), std::addressof(cnmt.placeholder_id));
            for (auto& nca : cnmt.ncas) {
                ncmContentStorageDeletePlaceHolder(std::addressof(yati->cs), std::addressof(nca.placeholder_id));
            }
        }
    );

    // 1. every cnmt, which says what the install holds.
    std::vector<u32> latest(cnmts.size());
    std::vector<char> skips(cnmts.size());
    for (size_t i = 0; i < cnmts.size(); i++) {
        auto& cnmt = cnmts[i];
        R_TRY(yati->InstallCnmtNca(tickets, cnmt, collections));
        bool skip = false;
        R_TRY(yati->GetLatestVersion(cnmt, latest[i], skip));
        R_TRY(yati->ShouldSkip(cnmt, skip));
        skips[i] = skip;
    }
    // NXDock: an older update alone is said as such, not as a damaged file
    R_UNLESS(std::ranges::count(skips, 0) > 0, yati->older_skipped ? Result_UpdateOlder : Result_YatiNcaNotFound);

    if (override.check_only) {
        // NXDock: what it needs, before it is queued; nothing more is read
        u32 firmware = 0, dlc_needs = 0;
        for (size_t i = 0; i < cnmts.size(); i++) {
            if (skips[i]) continue;
            const auto& cnmt = cnmts[i];
            const auto ext = (const ncm::ExtendedHeader*)cnmt.extended_header.data();
            if (cnmt.key.type == NcmContentMetaType_Application && cnmt.extended_header.size() >= sizeof(ext->application)) {
                firmware = std::max(firmware, ext->application.required_system_version);
            } else if (cnmt.key.type == NcmContentMetaType_Patch && cnmt.extended_header.size() >= sizeof(ext->patch)) {
                firmware = std::max(firmware, ext->patch.required_system_version);
            } else if (cnmt.key.type == NcmContentMetaType_AddOnContent && cnmt.extended_header.size() >= sizeof(ext->addon)) {
                dlc_needs = std::max(dlc_needs, ext->addon.required_application_version);
            }
        }
        log_write("[NXDock] check: firmware 0x%X, a DLC needs v%u of its game\n", firmware, dlc_needs);
        pbox->SetSeen(firmware, dlc_needs);
        R_SUCCEED();
    }

    // 2. an update that would stop its game, room and firmware.
    R_TRY(CheckUpdatesOverGames(pbox, cnmts, skips));
    R_TRY(yati->CheckBeforeInstall(cnmts, skips));

    // 3. download, write and check every NCA.
    pbox->SetPhase(ui::ProgressBox::Phase::Installing);
    for (size_t i = 0; i < cnmts.size(); i++) {
        if (skips[i]) {
            log_write("skipping install!\n");
            continue;
        }
        log_write("installing nca's\n");
        for (auto& nca : cnmts[i].ncas) {
            R_TRY(yati->InstallNca(tickets, nca));
        }
    }

    // 4. everything is there and checked: register it.
    pbox->SetPhase(ui::ProgressBox::Phase::Registering);
    R_TRY(yati->ImportTickets(tickets));
    std::vector<size_t> done{};
    for (size_t i = 0; i < cnmts.size(); i++) {
        if (skips[i]) {
            continue;
        }
        // NXDock: the new version first, whole and committed; only then the old one goes, and
        // the record. What failed before the commit is taken back and the old version is still
        // there; after it the new one is installed, and what was done stays done.
        bool had_key{};
        auto rc = yati->RegisterNcas(cnmts[i], had_key);
        if (R_FAILED(rc)) {
            log_write("[NXDock] register failed: 0x%X\n", rc);
            yati->UndoRegister(cnmts[i], !had_key);
        } else {
            done.push_back(i);
            rc = yati->RemoveInstalledNcas(cnmts[i]);
            if (R_SUCCEEDED(rc)) {
                rc = yati->PushRecord(cnmts[i], latest[i]);
            }
            if (R_FAILED(rc)) log_write("[NXDock] the new version is in place, the rest failed: 0x%X\n", rc);
        }
        if (R_FAILED(rc)) {
            for (const auto j : done) {
                pbox->AddRegistered(cnmts[j].key);
            }
            return rc;
        }
    }
    for (const auto i : done) {
        pbox->AddRegistered(cnmts[i].key);
    }

    log_write("success!\n");
    R_SUCCEED();
}

// NXDock: the stream install (MTP), from Sphaira's, kept all or nothing: the parts come in the
// order of the file and each goes to a placeholder as it arrives, with its SHA-256 checked;
// the firmware is checked once every cnmt is known, and only then is anything registered.
Result InstallInternalStream(ui::ProgressBox* pbox, source::Base* source, container::Collections collections, const ConfigOverride& override) {
    auto yati = std::make_unique<Yati>(pbox, source);
    R_TRY(yati->Setup(override));

    pbox->SetPhase(ui::ProgressBox::Phase::Reading);
    std::vector<NcaCollection> ncas{};
    std::vector<CnmtCollection> cnmts{};
    std::vector<TikCollection> tickets{};
    ON_SCOPE_EXIT(
        for (auto& cnmt : cnmts) {
            ncmContentStorageDeletePlaceHolder(std::addressof(yati->cs), std::addressof(cnmt.placeholder_id));
        }
        for (auto& nca : ncas) {
            ncmContentStorageDeletePlaceHolder(std::addressof(yati->cs), std::addressof(nca.placeholder_id));
        }
    );

    // the tickets are known by name; their bytes come in their turn
    R_TRY(yati->ParseTicketsIntoCollection(tickets, collections, false));

    // a first look at the room: the parts as they come; a compressed one takes more, and that is
    // looked at when its header gives its size
    u64 needed = 0;
    for (const auto& c : collections) {
        if (c.name.ends_with(".nca") || c.name.ends_with(".ncz")) needed += u64(c.size);
    }
    s64 free_space{};
    if (R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(std::addressof(yati->cs), std::addressof(free_space))) &&
        needed + 64ull * 1024 * 1024 > u64(free_space)) {
        pbox->SetNeeded(needed, 0);
        R_THROW(Result_NotEnoughSpace);
    }
    pbox->SetPlan(needed, 0);

    std::ranges::sort(collections, [](const auto& a, const auto& b) { return a.offset < b.offset; });
    pbox->SetPhase(ui::ProgressBox::Phase::Installing);
    for (const auto& collection : collections) {
        if (collection.name.ends_with(".nca") || collection.name.ends_with(".ncz")) {
            if (collection.name.ends_with(".cnmt.nca") || collection.name.ends_with(".cnmt.ncz")) {
                auto& cnmt = cnmts.emplace_back(NcaCollection{collection});
                cnmt.type = NcmContentType_Meta;
                R_TRY(yati->InstallCnmtNca(tickets, cnmt, collections));
            } else {
                auto& nca = ncas.emplace_back(NcaCollection{collection});
                R_TRY(yati->InstallNca(tickets, nca));
            }
        } else if (collection.name.ends_with(".tik") || collection.name.ends_with(".cert")) {
            FsRightsId rights_id{};
            keys::parse_hex_key(rights_id.c, collection.name.c_str());
            auto entry = std::ranges::find_if(tickets, [&rights_id](auto& e) { return !std::memcmp(&rights_id, &e.rights_id, sizeof(rights_id)); });
            R_UNLESS(entry != tickets.end(), Result_YatiCertNotFound);
            u64 bytes_read;
            auto& data = collection.name.ends_with(".tik") ? entry->ticket : entry->cert;
            R_TRY(source->Read(data.data(), collection.offset, data.size(), &bytes_read));
        }
    }
    R_UNLESS(!cnmts.empty(), Result_YatiNcaNotFound);

    std::vector<u32> latest(cnmts.size());
    std::vector<char> skips(cnmts.size());
    for (size_t i = 0; i < cnmts.size(); i++) {
        auto& cnmt = cnmts[i];
        // the parts of each cnmt, as they were written
        for (auto& cnmt_nca : cnmt.ncas) {
            auto it = std::ranges::find_if(ncas, [&cnmt_nca](auto& e) { return e.name == cnmt_nca.name; });
            R_UNLESS(it != ncas.end(), Result_YatiNcaNotFound);
            const auto type = cnmt_nca.type;
            cnmt_nca = *it;
            cnmt_nca.type = type;
        }
        bool skip = false;
        R_TRY(yati->GetLatestVersion(cnmt, latest[i], skip));
        R_TRY(yati->ShouldSkip(cnmt, skip));
        skips[i] = skip;
    }
    // NXDock: an older update alone is said as such, not as a damaged file
    R_UNLESS(std::ranges::count(skips, 0) > 0, yati->older_skipped ? Result_UpdateOlder : Result_YatiNcaNotFound);
    // the firmware (the room was used already)
    R_TRY(CheckUpdatesOverGames(pbox, cnmts, skips));
    R_TRY(yati->CheckBeforeInstall(cnmts, skips, false));

    pbox->SetPhase(ui::ProgressBox::Phase::Registering);
    R_TRY(yati->ImportTickets(tickets));
    std::vector<size_t> done{};
    for (size_t i = 0; i < cnmts.size(); i++) {
        if (skips[i]) {
            continue;
        }
        // NXDock: the new version first, whole and committed; only then the old one goes, and
        // the record. What failed before the commit is taken back and the old version is still
        // there; after it the new one is installed, and what was done stays done.
        bool had_key{};
        auto rc = yati->RegisterNcas(cnmts[i], had_key);
        if (R_FAILED(rc)) {
            log_write("[NXDock] register failed: 0x%X\n", rc);
            yati->UndoRegister(cnmts[i], !had_key);
        } else {
            done.push_back(i);
            rc = yati->RemoveInstalledNcas(cnmts[i]);
            if (R_SUCCEEDED(rc)) {
                rc = yati->PushRecord(cnmts[i], latest[i]);
            }
            if (R_FAILED(rc)) log_write("[NXDock] the new version is in place, the rest failed: 0x%X\n", rc);
        }
        if (R_FAILED(rc)) {
            for (const auto j : done) {
                pbox->AddRegistered(cnmts[j].key);
            }
            return rc;
        }
    }
    for (const auto i : done) {
        pbox->AddRegistered(cnmts[i].key);
    }
    log_write("success!\n");
    R_SUCCEED();
}

} // namespace

Result InstallFromContainer(ui::ProgressBox* pbox, container::Base* container, const ConfigOverride& override) {
    container::Collections collections;
    R_TRY(container->GetCollections(collections));
    return InstallFromCollections(pbox, container->GetSource(), collections, override);
}

Result InstallFromCollections(ui::ProgressBox* pbox, source::Base* source, const container::Collections& collections, const ConfigOverride& override) {
    // NXDock: a stream (MTP) is read once, in order.
    if (source->IsStream()) {
        return InstallInternalStream(pbox, source, collections, override);
    }
    return InstallInternal(pbox, source, collections, override);
}

} // namespace sphaira::yati
