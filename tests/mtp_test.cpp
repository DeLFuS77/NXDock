// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// NXDock's MTP responder on the computer, with a fake cable: what a computer asks when it opens
// the console in its file explorer, copies a file in both ways (in one transfer with its header,
// and in many), announces a file over 4 GB the MTP way, renames, makes a folder and deletes; and
// that data phases filling whole packets are closed with a transfer of no bytes; a folder dragged
// to an install folder, with the games in it queued one after another. And the paths of
// the folders written to from the computer: the mods of a game, a save dropped back, a file over
// 4 GB on the SD card.
#include "fileops.hpp"
#include "mtp_notes.hpp"
#include "mtp_proto.hpp"
#include "mtp_session_files.hpp"
#include "mtp_storage.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <sys/stat.h>

using namespace nxdock::mtp;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

struct FakeCable : Transport {
    std::deque<std::vector<uint8_t>> in;   // transfers from the computer
    std::vector<std::vector<uint8_t>> out; // transfers to it
    int ends = 0;
    size_t packet = 512;
    // reads made while the next command was waited for, and inside a command (a data phase)
    bool waiting = false;
    int reads_waiting = 0, reads_in_command = 0;
    void Waiting(bool for_command) override { waiting = for_command; }
    std::vector<size_t> sizes; // of every read
    bool Read(void* buf, size_t size, size_t* got) override {
        (waiting ? reads_waiting : reads_in_command)++;
        sizes.push_back(size);
        if (in.empty()) return false;
        auto& t = in.front();
        // as the hardware: a read that is not whole packets fails when a full packet comes
        if (size % packet && t.size() > size) return false;
        const size_t n = std::min(size, t.size());
        if (n) std::memcpy(buf, t.data(), n); // a transfer of no bytes has no data to copy
        *got = n;
        if (n == t.size()) in.pop_front();
        else t.erase(t.begin(), t.begin() + long(n));
        return true;
    }
    int answers_before_zlp = 0; // answers written while a transfer of no bytes waited to be read
    bool Write(const void* buf, size_t size) override {
        const auto* p = static_cast<const uint8_t*>(buf);
        if (size >= 12 && p[4] == 3 && !in.empty() && in.front().empty()) answers_before_zlp++;
        out.emplace_back(p, p + size);
        return true;
    }
    bool WriteEnd() override {
        ends++;
        return true;
    }
    size_t PacketSize() const override { return packet; }
};

static uint32_t tid = 1;

// The handles of every responder here, as mtp.cpp has one for all its connections.
static Handles given(0x9A3C51F0);

static std::vector<uint8_t> Container(uint16_t type, uint16_t code, std::vector<uint32_t> params, const std::vector<uint8_t>& data = {},
                                      uint32_t length = 0) {
    Writer w;
    w.U32(length ? length : uint32_t(12 + 4 * params.size() + data.size()));
    w.U16(type);
    w.U16(code);
    w.U32(tid);
    for (auto p : params) w.U32(p);
    w.Bytes().insert(w.Bytes().end(), data.begin(), data.end());
    return w.Bytes();
}

// Sends a command (and a data phase), serves it, and gives the data phase and the response back.
struct Answer {
    std::vector<uint8_t> data;
    uint16_t code = 0;
    std::vector<uint32_t> params;
};

static Answer Ask(Responder& r, FakeCable& c, uint16_t op, std::vector<uint32_t> params, const std::vector<std::vector<uint8_t>>& data = {}) {
    // a data phase is made before its command takes the next transaction: it is given it here,
    // as a computer does (one made with another on purpose keeps it)
    const uint32_t made = tid++;
    c.out.clear();
    c.in.push_back(Container(1, op, params));
    for (auto d : data) {
        if (d.size() >= 12 && d[4] == 2 && d[5] == 0 && uint32_t(d[8] | d[9] << 8 | d[10] << 16 | d[11] << 24) == made) {
            for (int i = 0; i < 4; i++) d[8 + i] = uint8_t(tid >> (8 * i));
        }
        c.in.push_back(d);
    }
    Answer a;
    if (!r.Serve()) return a;
    // join the transfers: a data phase (type 2), then the response (type 3)
    std::vector<uint8_t> all;
    for (auto& t : c.out) all.insert(all.end(), t.begin(), t.end());
    size_t at = 0;
    while (at + 12 <= all.size()) {
        uint32_t len = uint32_t(all[at] | all[at + 1] << 8 | all[at + 2] << 16 | all[at + 3] << 24);
        const uint16_t type = uint16_t(all[at + 4] | all[at + 5] << 8);
        const uint16_t code = uint16_t(all[at + 6] | all[at + 7] << 8);
        if (type == 2) {
            if (len == 0xFFFFFFFF) len = uint32_t(all.size() - at); // not in these tests
            a.data.assign(all.begin() + long(at) + 12, all.begin() + long(at) + len);
        } else if (type == 3) {
            a.code = code;
            for (size_t p = at + 12; p + 4 <= at + len; p += 4) a.params.push_back(uint32_t(all[p] | all[p + 1] << 8 | all[p + 2] << 16 | all[p + 3] << 24));
        }
        at += len;
    }
    return a;
}

static std::string ReadName(const std::vector<uint8_t>& info) {
    // the file name of an ObjectInfo dataset, after its fixed part
    Reader r(info.data(), info.size());
    std::string name;
    r.Skip(52);
    r.Str(name);
    return name;
}

static void Write(const std::string& path, const std::string& data) {
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
}

static std::string ReadFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "<none>";
    std::string s;
    char b[4096];
    size_t n;
    while ((n = std::fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    std::fclose(f);
    return s;
}

// A storage that is busy or refuses, as an install folder can be.
struct Refusing : Storage {
    bool busy = true;
    std::string Description() const override { return "Install"; }
    void Space(uint64_t& t, uint64_t& f) override { t = f = 1ull << 40; }
    bool List(const std::string&, std::vector<Entry>&) override { return true; }
    bool Stat(const std::string&, Entry&) override { return false; }
    std::unique_ptr<Source> Open(const std::string&) override { return nullptr; }
    std::unique_ptr<Sink> Create(const std::string&, uint64_t, bool& b) override {
        b = busy;
        return nullptr;
    }
    bool MakeDir(const std::string&) override { return false; }
    bool Remove(const std::string&, bool) override { return false; }
    bool Rename(const std::string&, const std::string&) override { return false; }
};

// An install folder whose install is behind for the first `behind` looks.
struct Behind : Storage {
    int behind = 0;
    std::string got;
    std::string Description() const override { return "Install"; }
    void Space(uint64_t& t, uint64_t& f) override { t = f = 1ull << 40; }
    bool List(const std::string&, std::vector<Entry>&) override { return true; }
    bool Stat(const std::string&, Entry&) override { return false; }
    std::unique_ptr<Source> Open(const std::string&) override { return nullptr; }
    struct Into : Sink {
        Behind* b;
        explicit Into(Behind* owner) : b(owner) {}
        bool Write(const void* d, size_t n) override {
            b->got.append(static_cast<const char*>(d), n);
            return true;
        }
        bool Close(bool ok) override { return ok; }
        size_t Room(unsigned) override {
            if (b->behind <= 0) return SIZE_MAX;
            b->behind--;
            return 0;
        }
    };
    std::unique_ptr<Sink> Create(const std::string&, uint64_t, bool& busy) override {
        busy = false;
        return std::make_unique<Into>(this);
    }
    bool MakeDir(const std::string&) override { return false; }
    bool Remove(const std::string&, bool) override { return false; }
    bool Rename(const std::string&, const std::string&) override { return false; }
};

// An install folder as NXDock's: what is copied is not kept, but stays listed for the session.
struct Kept : Storage {
    SessionFiles files;
    std::string Description() const override { return "Install"; }
    void Space(uint64_t& t, uint64_t& f) override { t = f = 1ull << 40; }
    bool List(const std::string& dir, std::vector<Entry>& out) override {
        if (!dir.empty()) return false;
        files.List(out);
        return true;
    }
    bool Stat(const std::string& path, Entry& out) override {
        std::vector<Entry> all;
        files.List(all);
        for (const auto& e : all) {
            if (e.name == path) {
                out = e;
                return true;
            }
        }
        return false;
    }
    std::unique_ptr<Source> Open(const std::string&) override { return nullptr; }
    struct Drop : Sink {
        Kept* k;
        std::string name;
        uint64_t size;
        Drop(Kept* owner, std::string n, uint64_t s) : k(owner), name(std::move(n)), size(s) {}
        bool Write(const void*, size_t) override { return true; }
        bool Close(bool ok) override {
            k->files.Add(name, size);
            return ok;
        }
    };
    std::unique_ptr<Sink> Create(const std::string& path, uint64_t size, bool& busy) override {
        busy = false;
        return std::make_unique<Drop>(this, path, size);
    }
    bool MakeDir(const std::string&) override { return false; }
    bool Remove(const std::string& path, bool dir) override {
        if (dir) return false;
        files.Remove(path);
        return true;
    }
    bool Rename(const std::string& from, const std::string& to) override { return files.Rename(from, to); }
};

// An install folder with folders, as NXDock's: a folder dragged there is only listed, the games
// in it go to the queue one after another, what is not a game is dropped, and a busy queue makes
// the computer wait.
struct Folders : Storage {
    SessionFiles files;
    std::vector<std::string> queued;  // the games that went to the queue, by path
    std::vector<std::string> dropped; // what was left out
    bool busy = false;
    std::string arriving;
    std::string Description() const override { return "Install"; }
    void Space(uint64_t& t, uint64_t& f) override { t = f = 1ull << 40; }
    bool List(const std::string& dir, std::vector<Entry>& out) override {
        if (!files.HasDir(dir)) return false;
        if (!arriving.empty() && DirName(arriving) == dir) out.push_back({BaseName(arriving), false, 0, 0});
        files.List(dir, out, arriving, true);
        return true;
    }
    bool Stat(const std::string& path, Entry& out) override { return files.Stat(path, out); }
    std::unique_ptr<Source> Open(const std::string&) override { return nullptr; }
    static std::string Format(const std::string& name) {
        const auto dot = name.rfind('.');
        const std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
        return ext == "nsp" || ext == "nsz" || ext == "xci" || ext == "xcz" ? ext : "";
    }
    struct Into : Sink {
        Folders* f;
        std::string path;
        uint64_t size;
        bool game;
        Into(Folders* owner, std::string p, uint64_t s, bool g) : f(owner), path(std::move(p)), size(s), game(g) {}
        bool Write(const void*, size_t) override { return true; }
        bool Close(bool ok) override {
            if (game) f->arriving.clear();
            else f->dropped.push_back(path);
            f->files.Add(path, size);
            return ok;
        }
    };
    std::unique_ptr<Sink> Create(const std::string& path, uint64_t size, bool& b) override {
        b = false;
        const auto kind = InstallKindOf(path, Format(BaseName(path)));
        if (kind == InstallKind::Refuse || !files.HasDir(DirName(path)) || files.HasDir(path)) return nullptr;
        if (kind == InstallKind::Ignore) return std::make_unique<Into>(this, path, size, false);
        if (busy || !arriving.empty()) {
            b = true;
            return nullptr;
        }
        arriving = path;
        queued.push_back(path);
        return std::make_unique<Into>(this, path, size, true);
    }
    bool MakeDir(const std::string& path) override { return files.AddDir(path); }
    bool Remove(const std::string& path, bool dir) override {
        if (dir) return files.HasDir(path) && files.Remove(path);
        files.Remove(path);
        return true;
    }
    bool Rename(const std::string& from, const std::string& to) override { return files.Rename(from, to); }
};

// The ObjectInfo dataset of SendObjectInfo: a folder or a file of `size` bytes named `name`.
static std::vector<uint8_t> InfoOf(const std::string& name, uint16_t format, uint32_t size) {
    Writer w;
    w.U32(0);
    w.U16(format);
    w.U16(0);
    w.U32(size);
    for (int i = 0; i < 40; i++) w.U8(0);
    w.Str(name);
    w.Str("");
    w.Str("");
    w.Str("");
    return w.Bytes();
}

// The names in a folder of the computer's view, in order.
static std::vector<std::string> Names(Responder& r, FakeCable& c, uint32_t storage, uint32_t parent) {
    std::vector<std::string> names;
    const auto list = Ask(r, c, OpGetObjectHandles, {storage, 0, parent});
    Reader rd(list.data.data(), list.data.size());
    uint32_t n = 0;
    rd.U32(n);
    std::vector<uint32_t> handles(n);
    for (auto& h : handles) rd.U32(h);
    for (auto h : handles) names.push_back(ReadName(Ask(r, c, OpGetObjectInfo, {h}).data));
    std::sort(names.begin(), names.end());
    return names;
}

static Writer NameProps(const std::string& name) {
    Writer props;
    props.U32(1);
    props.U32(0);
    props.U16(PropObjectFileName);
    props.U16(0xFFFF);
    props.Str(name);
    return props;
}

// A folder of the computer listed by name, or the other way round: the same files in another order,
// as a card gives them once files came and went.
struct Sorted : Storage {
    std::shared_ptr<FolderStorage> inner;
    std::string description;
    bool reverse = false, hidden = false;
    Sorted(const std::string& root, std::string what) : inner(std::make_shared<FolderStorage>(root, what)), description(std::move(what)) {}
    std::string Description() const override { return description; }
    bool Hidden() const override { return hidden; }
    void Space(uint64_t& t, uint64_t& f) override { inner->Space(t, f); }
    bool List(const std::string& dir, std::vector<Entry>& out) override {
        if (!inner->List(dir, out)) return false;
        std::sort(out.begin(), out.end(), [&](const Entry& a, const Entry& b) { return reverse ? b.name < a.name : a.name < b.name; });
        return true;
    }
    bool Stat(const std::string& path, Entry& out) override { return inner->Stat(path, out); }
    std::unique_ptr<Source> Open(const std::string& path) override { return inner->Open(path); }
    std::unique_ptr<Sink> Create(const std::string& path, uint64_t size, bool& busy) override { return inner->Create(path, size, busy); }
    bool MakeDir(const std::string& path) override { return inner->MakeDir(path); }
    bool Remove(const std::string& path, bool dir) override { return inner->Remove(path, dir); }
    bool Rename(const std::string& from, const std::string& to) override { return inner->Rename(from, to); }
};

// The handles of a folder of the computer's view, by name.
static std::map<std::string, uint32_t> HandlesOf(Responder& r, FakeCable& c, uint32_t storage, uint32_t parent) {
    std::map<std::string, uint32_t> out;
    const auto list = Ask(r, c, OpGetObjectHandles, {storage, 0, parent});
    Reader rd(list.data.data(), list.data.size());
    uint32_t n = 0;
    rd.U32(n);
    std::vector<uint32_t> handles(n);
    for (auto& h : handles) rd.U32(h);
    for (auto h : handles) out[ReadName(Ask(r, c, OpGetObjectInfo, {h}).data)] = h;
    return out;
}

static Answer RenameTo(Responder& r, FakeCable& c, uint32_t handle, const std::string& name) {
    Writer w;
    w.Str(name);
    return Ask(r, c, OpSetObjectPropValue, {handle, PropObjectFileName}, {Container(2, OpSetObjectPropValue, {}, w.Bytes())});
}

// A computer remembers the handles of a connection that ended, and may use them in the next one:
// they must name nothing there, never another file or folder.
static void OldHandles(const std::string& root) {
    const uint32_t id = StorageId(0);
    const auto fresh = [&] {
        std::system(("rm -rf " + root + " && mkdir -p '" + root + "/Any folder' " + root + "/Mods " + root + "/Nintendo/Contents").c_str());
        Write(root + "/1 song.mp3", "song");
        Write(root + "/Any folder/notes.txt", "any");
        Write(root + "/Mods/notes.txt", "mods");
        Write(root + "/Nintendo/Contents/game.nca", "game");
    };
    const auto whole = [&] {
        return ReadFile(root + "/1 song.mp3") == "song" && ReadFile(root + "/Any folder/notes.txt") == "any" &&
               ReadFile(root + "/Mods/notes.txt") == "mods" && ReadFile(root + "/Nintendo/Contents/game.nca") == "game";
    };
    FakeCable c;
    auto card = std::make_shared<Sorted>(root, "microSD");

    // listed the other way round, the song has the place of Nintendo, and "Any folder" that of Mods.
    // `again` false: the cable was pulled and plugged again (a new responder, as mtp.cpp makes it);
    // true: the computer closed its session and opened another one on the same connection
    for (const bool again : {false, true}) {
        const auto old_then = [&](const std::function<void(Responder&, const std::map<std::string, uint32_t>&)>& then) {
            fresh();
            card->reverse = false;
            auto r = std::make_unique<Responder>(c, std::vector<std::shared_ptr<Storage>>{card}, "NXDock", given);
            CHECK(Ask(*r, c, OpOpenSession, {1}).code == RespOk);
            const auto old = HandlesOf(*r, c, id, 0xFFFFFFFF);
            CHECK(old.size() == 4);
            if (again) CHECK(Ask(*r, c, OpCloseSession, {}).code == RespOk);
            else r = std::make_unique<Responder>(c, std::vector<std::shared_ptr<Storage>>{card}, "NXDock", given);
            card->reverse = true;
            CHECK(Ask(*r, c, OpOpenSession, {1}).code == RespOk);
            const auto now = HandlesOf(*r, c, id, 0xFFFFFFFF);
            CHECK(now.size() == 4);
            for (const auto& [name, h] : old) {
                for (const auto& [other, n] : now) CHECK(h != n);
            }
            then(*r, old);
            CHECK(whole());
        };
        // deleting the song does not delete the folder that has its place now
        old_then([&](Responder& r, const auto& old) {
            CHECK(Ask(r, c, OpDeleteObject, {old.at("1 song.mp3")}).code == RespInvalidObjectHandle);
        });
        // nor is anything renamed, read or looked at with it
        old_then([&](Responder& r, const auto& old) {
            CHECK(RenameTo(r, c, old.at("1 song.mp3"), "2 song.mp3").code == RespInvalidObjectHandle);
        });
        old_then([&](Responder& r, const auto& old) {
            for (const auto& [name, h] : old) {
                CHECK(Ask(r, c, OpGetObjectInfo, {h}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetObject, {h}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetPartialObject, {h, 0, 4}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetObjectPropValue, {h, PropObjectSize}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetObjectPropList, {h, 0, 0xFFFFFFFF, 0, 0}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetObjectPropList, {h, 0, 0xFFFFFFFF, 0, 1}).code == RespInvalidObjectHandle);
                CHECK(Ask(r, c, OpGetObjectHandles, {id, 0, h}).code == RespInvalidParentObject);
            }
        });
        // and a file or a folder copied into "Any folder" does not go to the one that has its place
        old_then([&](Responder& r, const auto& old) {
            const uint32_t into = old.at("Any folder");
            CHECK(Ask(r, c, OpSendObjectInfo, {id, into}, {Container(2, OpSendObjectInfo, {}, InfoOf("notes.txt", FormatUndefined, 3))}).code ==
                  RespInvalidParentObject);
            CHECK(Ask(r, c, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(3, 'x'))}).code == RespNoValidObjectInfo);
            CHECK(Ask(r, c, OpSendObjectPropList, {id, into, FormatUndefined, 0, 3},
                      {Container(2, OpSendObjectPropList, {}, NameProps("notes.txt").Bytes())}).code == RespInvalidParentObject);
            CHECK(Ask(r, c, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(3, 'x'))}).code == RespNoValidObjectInfo);
            CHECK(Ask(r, c, OpSendObjectInfo, {id, into}, {Container(2, OpSendObjectInfo, {}, InfoOf("made", FormatAssociation, 0))}).code ==
                  RespInvalidParentObject);
            struct stat st{};
            CHECK(stat((root + "/Any folder/made").c_str(), &st) != 0 && stat((root + "/Mods/made").c_str(), &st) != 0);
        });
    }

    // in one connection too, a handle never comes to name something else
    fresh();
    card->reverse = false;
    Responder r(c, {card}, "NXDock", given);
    CHECK(Ask(r, c, OpOpenSession, {1}).code == RespOk);
    auto h = HandlesOf(r, c, id, 0xFFFFFFFF);
    // a file gone on the console, and a folder made there with its name
    const uint32_t song = h["1 song.mp3"];
    std::system(("rm '" + root + "/1 song.mp3' && mkdir '" + root + "/1 song.mp3'").c_str());
    Write(root + "/1 song.mp3/inside.txt", "inside");
    h = HandlesOf(r, c, id, 0xFFFFFFFF);
    CHECK(h["1 song.mp3"] && h["1 song.mp3"] != song);
    CHECK(Ask(r, c, OpDeleteObject, {song}).code == RespInvalidObjectHandle);
    CHECK(ReadFile(root + "/1 song.mp3/inside.txt") == "inside");
    // a file gone on the console, and another one that takes its name from the computer
    Write(root + "/a.txt", "a");
    Write(root + "/b.txt", "b");
    h = HandlesOf(r, c, id, 0xFFFFFFFF);
    std::remove((root + "/b.txt").c_str());
    CHECK(RenameTo(r, c, h["a.txt"], "b.txt").code == RespOk);
    CHECK(Ask(r, c, OpDeleteObject, {h["b.txt"]}).code == RespInvalidObjectHandle);
    CHECK(ReadFile(root + "/b.txt") == "a");
    CHECK(Ask(r, c, OpDeleteObject, {h["a.txt"]}).code == RespOk && ReadFile(root + "/b.txt") == "<none>");
}

// A storage hidden again (the internal memory, no longer allowed): its handles name nothing while it
// is, and the rest goes on.
static void HiddenAgain(const std::string& root) {
    std::system(("rm -rf " + root + " && mkdir -p " + root + "/dir").c_str());
    Write(root + "/a.txt", "a");
    FakeCable c;
    auto card = std::make_shared<Sorted>(root, "microSD"), nand = std::make_shared<Sorted>(root, "Internal memory");
    Responder r(c, {card, nand}, "NXDock", given);
    CHECK(Ask(r, c, OpOpenSession, {1}).code == RespOk);
    const uint32_t id = StorageId(1);
    auto h = HandlesOf(r, c, id, 0xFFFFFFFF);
    const uint32_t file = h["a.txt"], dir = h["dir"];
    CHECK(file && dir);
    nand->hidden = true;
    CHECK(Ask(r, c, OpDeleteObject, {file}).code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpGetObjectInfo, {file}).code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpGetObject, {file}).code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpGetObjectPropValue, {file, PropObjectSize}).code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpGetObjectPropList, {file, 0, 0xFFFFFFFF, 0, 0}).code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpGetObjectPropList, {dir, 0, 0xFFFFFFFF, 0, 1}).code == RespInvalidObjectHandle);
    CHECK(RenameTo(r, c, file, "b.txt").code == RespInvalidObjectHandle);
    CHECK(Ask(r, c, OpSendObjectInfo, {id, dir}, {Container(2, OpSendObjectInfo, {}, InfoOf("c.txt", FormatUndefined, 1))}).code == RespInvalidStorageId);
    CHECK(ReadFile(root + "/a.txt") == "a" && HandlesOf(r, c, StorageId(0), 0xFFFFFFFF).size() == 2);
    // shown again, they are what they were
    nand->hidden = false;
    CHECK(ReadName(Ask(r, c, OpGetObjectInfo, {file}).data) == "a.txt");
}

// The persistent identifier, by which a computer knows an object from one connection to the next.
static void PersistentIds(const std::string& root) {
    std::system(("rm -rf " + root + " && mkdir -p " + root + "/one/sub " + root + "/two").c_str());
    for (const char* f : {"/a.txt", "/b.txt", "/one/a.txt", "/one/sub/a.txt", "/two/a.txt"}) Write(root + f, "x");
    FakeCable c;
    const std::vector<uint32_t> roots = {StorageId(0), StorageId(1)};
    // every object of both storages: its identifier, by "<storage>:<path>"
    const auto all = [&](bool reverse, const std::string& first, const std::string& second) {
        auto one = std::make_shared<Sorted>(root, first), two = std::make_shared<Sorted>(root, second);
        one->reverse = two->reverse = reverse;
        Responder r(c, {one, two}, "NXDock", given);
        CHECK(Ask(r, c, OpOpenSession, {1}).code == RespOk);
        std::map<std::string, std::vector<uint8_t>> ids;
        const std::function<void(uint32_t, uint32_t, const std::string&)> walk = [&](uint32_t storage, uint32_t parent, const std::string& at) {
            for (const auto& [name, h] : HandlesOf(r, c, storage, parent)) {
                const auto value = Ask(r, c, OpGetObjectPropValue, {h, PropPersistentUid});
                CHECK(value.code == RespOk && value.data.size() == 16);
                ids[at + name] = value.data;
                // the list of properties says the same: count, handle, property, type, value
                const auto list = Ask(r, c, OpGetObjectPropList, {h, 0, PropPersistentUid, 0, 0});
                CHECK(list.data.size() == 4 + 8 + 16 && std::equal(value.data.begin(), value.data.end(), list.data.begin() + 12));
                Entry e;
                if (one->Stat(at.substr(2) + name, e) && e.dir) walk(storage, h, at + name + "/");
            }
        };
        walk(roots[0], 0xFFFFFFFF, "0:");
        walk(roots[1], 0xFFFFFFFF, "1:");
        CHECK(ids.size() == 2 * 8);
        return ids;
    };
    const auto ids = all(false, "microSD", "Saves");
    // the same in another connection, whatever the order they are listed in
    CHECK(ids == all(true, "microSD", "Saves"));
    // no two alike, also with the same path in two storages
    std::set<std::vector<uint8_t>> seen;
    for (const auto& [path, uid] : ids) seen.insert(uid);
    CHECK(seen.size() == ids.size());
    // and none alike when another folder has the place of one (which are shown is chosen in NXDock)
    for (const auto& [path, uid] : all(false, "microSD", "Album")) {
        if (path[0] == '1') CHECK(!seen.count(uid));
        else CHECK(ids.at(path) == uid);
    }
}

int main(int argc, char** argv) {
    const std::string root = std::string(argc > 1 ? argv[1] : "/tmp") + "/mtp_test";
    std::system(("rm -rf " + root + " && mkdir -p " + root + "/games").c_str());
    std::string big(1500, '\0');
    for (size_t i = 0; i < big.size(); i++) big[i] = char(i * 31);
    Write(root + "/hello.txt", "hello console");
    Write(root + "/games/big.bin", big);

    FakeCable cable;
    auto sd = std::make_shared<FolderStorage>(root, "SD card");
    auto install = std::make_shared<Refusing>();
    Responder r(cable, {sd, install}, "NXDock", given);

    // before a session: device info answers, the rest does not
    auto a = Ask(r, cable, OpGetDeviceInfo, {});
    CHECK(a.code == RespOk && a.data.size() > 40);
    {
        Reader rd(a.data.data(), a.data.size());
        uint16_t version;
        uint32_t ext;
        uint16_t ext_version;
        std::string desc;
        rd.U16(version);
        rd.U32(ext);
        rd.U16(ext_version);
        rd.Str(desc);
        CHECK(version == 100 && ext == 6 && desc.find("microsoft.com") != std::string::npos);
    }
    CHECK(Ask(r, cable, OpGetStorageIDs, {}).code == RespSessionNotOpen);
    CHECK(Ask(r, cable, OpOpenSession, {1}).code == RespOk);
    CHECK(Ask(r, cable, OpOpenSession, {1}).code == RespSessionAlreadyOpen);

    a = Ask(r, cable, OpGetStorageIDs, {});
    CHECK(a.code == RespOk && a.data.size() == 4 + 8);
    const uint32_t sd_id = StorageId(0), inst_id = StorageId(1);
    a = Ask(r, cable, OpGetStorageInfo, {sd_id});
    CHECK(a.code == RespOk);
    CHECK(Ask(r, cable, OpGetStorageInfo, {0x12345}).code == RespInvalidStorageId);

    // the root of the SD card: a folder and a file
    a = Ask(r, cable, OpGetObjectHandles, {sd_id, 0, 0xFFFFFFFF});
    CHECK(a.code == RespOk);
    auto top = HandlesOf(r, cable, sd_id, 0xFFFFFFFF);
    CHECK(top.size() == 2);
    const uint32_t hello = top["hello.txt"], games = top["games"];
    CHECK(hello && games);
    CHECK(Ask(r, cable, OpGetNumObjects, {sd_id, 0, 0xFFFFFFFF}).params.size() == 1);

    // reading: whole, partial, and a file whose data phase ends on a whole packet
    a = Ask(r, cable, OpGetObject, {hello});
    CHECK(a.code == RespOk && std::string(a.data.begin(), a.data.end()) == "hello console");
    a = Ask(r, cable, OpGetPartialObject, {hello, 6, 4});
    CHECK(a.code == RespOk && std::string(a.data.begin(), a.data.end()) == "cons" && a.params.size() == 1 && a.params[0] == 4);
    const uint32_t bigh = HandlesOf(r, cable, sd_id, games)["big.bin"];
    CHECK(bigh != 0);
    Write(root + "/games/big.bin", big.substr(0, 1024 - 12)); // header + data = 1024: two whole packets
    const int ends = cable.ends;
    a = Ask(r, cable, OpGetObject, {bigh});
    CHECK(a.code == RespOk && a.data.size() == 1024 - 12 && cable.ends == ends + 1);

    // the properties a file explorer lists
    a = Ask(r, cable, OpGetObjectPropsSupported, {0x3000});
    CHECK(a.code == RespOk && a.data.size() > 4);
    a = Ask(r, cable, OpGetObjectPropList, {0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 1});
    CHECK(a.code == RespOk && a.data.size() > 4 && a.data[0] >= 2 * 10);
    a = Ask(r, cable, OpGetObjectPropValue, {hello, PropObjectSize});
    CHECK(a.code == RespOk && a.data.size() == 8 && a.data[0] == 13);

    // writing a small file: the info, then the data with its header in one transfer
    {
        Writer info;
        info.U32(sd_id);
        info.U16(0x3000);
        info.U16(0);
        info.U32(5);
        info.U16(0);
        for (int i = 0; i < 6; i++) info.U32(0);
        info.U32(0);
        info.U16(0);
        info.U32(0);
        info.U32(0);
        info.Str("new.txt");
        info.Str("");
        info.Str("");
        info.Str("");
        a = Ask(r, cable, OpSendObjectInfo, {sd_id, 0xFFFFFFFF}, {Container(2, OpSendObjectInfo, {}, info.Bytes())});
        CHECK(a.code == RespOk && a.params.size() == 3);
        const std::string five = "12345";
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(five.begin(), five.end()))});
        CHECK(a.code == RespOk && ReadFile(root + "/new.txt") == "12345");
    }

    // a file announced with SendObjectPropList (as for files over 4 GB), sent in many transfers
    {
        std::string data(5000, 'x');
        for (size_t i = 0; i < data.size(); i++) data[i] = char('a' + i % 26);
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("über game.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, uint32_t(data.size())},
                {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk && a.params.size() == 4);
        std::vector<std::vector<uint8_t>> parts;
        const auto whole = Container(2, OpSendObject, {}, std::vector<uint8_t>(data.begin(), data.end()));
        parts.push_back(std::vector<uint8_t>(whole.begin(), whole.begin() + 12)); // the header alone
        for (size_t at = 12; at < whole.size(); at += 1000) {
            parts.push_back(std::vector<uint8_t>(whole.begin() + long(at), whole.begin() + long(std::min(whole.size(), at + 1000))));
        }
        a = Ask(r, cable, OpSendObject, {}, parts);
        CHECK(a.code == RespOk && ReadFile(root + "/games/über game.nsp") == data);
    }

    // a file of more than 4 GB through SendObjectInfo is refused (it needs SendObjectPropList)
    {
        Writer info;
        info.U32(sd_id);
        info.U16(0x3000);
        info.U16(0);
        info.U32(0xFFFFFFFF);
        info.U16(0);
        for (int i = 0; i < 6; i++) info.U32(0);
        info.U32(0);
        info.U16(0);
        info.U32(0);
        info.U32(0);
        info.Str("huge.xci");
        a = Ask(r, cable, OpSendObjectInfo, {sd_id, 0xFFFFFFFF}, {Container(2, OpSendObjectInfo, {}, info.Bytes())});
        CHECK(a.code == RespObjectTooLarge);
    }

    // a folder, a rename, a delete, and names that are refused
    {
        Writer info;
        info.U32(sd_id);
        info.U16(0x3001);
        info.U16(0);
        info.U32(0);
        info.U16(0);
        for (int i = 0; i < 6; i++) info.U32(0);
        info.U32(0);
        info.U16(1);
        info.U32(0);
        info.U32(0);
        info.Str("saves");
        a = Ask(r, cable, OpSendObjectInfo, {sd_id, 0xFFFFFFFF}, {Container(2, OpSendObjectInfo, {}, info.Bytes())});
        CHECK(a.code == RespOk);
        struct stat st{};
        CHECK(stat((root + "/saves").c_str(), &st) == 0 && S_ISDIR(st.st_mode));
    }
    {
        Writer name;
        name.Str("renamed.txt");
        a = Ask(r, cable, OpSetObjectPropValue, {hello, PropObjectFileName}, {Container(2, OpSetObjectPropValue, {}, name.Bytes())});
        CHECK(a.code == RespOk && ReadFile(root + "/renamed.txt") == "hello console");
        CHECK(ReadName(Ask(r, cable, OpGetObjectInfo, {hello}).data) == "renamed.txt");
        Writer bad;
        bad.Str("../evil");
        a = Ask(r, cable, OpSetObjectPropValue, {hello, PropObjectFileName}, {Container(2, OpSetObjectPropValue, {}, bad.Bytes())});
        CHECK(a.code == RespInvalidParameter);
    }
    CHECK(Ask(r, cable, OpDeleteObject, {hello}).code == RespOk && ReadFile(root + "/renamed.txt") == "<none>");
    CHECK(Ask(r, cable, OpGetObjectInfo, {hello}).code == RespInvalidObjectHandle);

    // an install folder that is busy says so, and the data that follows anyway is dropped
    {
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("game.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {inst_id, 0xFFFFFFFF, 0x3000, 0, 10}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespDeviceBusy);
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(10, 1))});
        CHECK(a.code == RespNoValidObjectInfo);
        install->busy = false;
        a = Ask(r, cable, OpSendObjectPropList, {inst_id, 0xFFFFFFFF, 0x3000, 0, 10}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespAccessDenied);
        Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(10, 1))});
    }

    // over USB 3 (1024-byte packets) the data of a file comes in one transfer with its header (#6)
    {
        cable.packet = 1024;
        std::string data(3000, 'u');
        for (size_t i = 0; i < data.size(); i++) data[i] = char('A' + i % 23);
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("usb3.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, uint32_t(data.size())},
                {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk && a.params.size() == 4);
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(data.begin(), data.end()))});
        CHECK(a.code == RespOk && ReadFile(root + "/games/usb3.nsp") == data);
        cable.packet = 512;
    }

    // a file announced, and the computer gives the copy up: no data phase, the next command comes.
    // The file is let go and the command is served, not taken as the data of the file
    {
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("gave-up.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, 20}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk);
        tid++;
        cable.out.clear();
        cable.in.push_back(Container(1, OpSendObject, {}));
        tid++;
        cable.in.push_back(Container(1, OpGetStorageIDs, {}));
        CHECK(r.Serve());
        CHECK(cable.out.empty()); // no answer to a SendObject with no data
        CHECK(r.Serve());
        CHECK(cable.out.size() == 2 && cable.out.back().size() == 12 && cable.out.back()[6] == (RespOk & 0xFF));
        CHECK(ReadFile(root + "/games/gave-up.nsp") == "<none>");
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(20, 1))});
        CHECK(a.code == RespNoValidObjectInfo);
    }

    // a data phase shorter than the file announced: the copy is incomplete and nothing is kept,
    // and the next command is still read as one
    {
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("short.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, 20}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk);
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(10, 1))});
        CHECK(a.code == RespIncompleteTransfer);
        CHECK(ReadFile(root + "/games/short.nsp") == "<none>");
        CHECK(Ask(r, cable, OpGetStorageIDs, {}).code == RespOk);
    }

    // a data phase of another transaction (one of a copy given up before) is not taken as the
    // file: it is dropped whole, the copy is incomplete, and the next command is read as one
    {
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("stale.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, 1536 * 1024}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk);
        auto stale = Container(2, OpSendObject, {}, std::vector<uint8_t>(1536 * 1024, 3));
        stale[8] = uint8_t(tid - 5); // the transaction of an earlier command
        a = Ask(r, cable, OpSendObject, {}, {stale});
        CHECK(a.code == RespIncompleteTransfer);
        CHECK(ReadFile(root + "/games/stale.nsp") == "<none>");
        CHECK(Ask(r, cable, OpGetStorageIDs, {}).code == RespOk);
    }

    // a header shorter than itself brings no file: the copy is incomplete, not taken as whole
    {
        Writer props;
        props.U32(1);
        props.U32(0);
        props.U16(PropObjectFileName);
        props.U16(0xFFFF);
        props.Str("odd.nsp");
        a = Ask(r, cable, OpSendObjectPropList, {sd_id, games, 0x3000, 0, 8}, {Container(2, OpSendObjectPropList, {}, props.Bytes())});
        CHECK(a.code == RespOk);
        a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, {}, 4)});
        CHECK(a.code == RespIncompleteTransfer);
        CHECK(ReadFile(root + "/games/odd.nsp") == "<none>");
        CHECK(Ask(r, cable, OpGetStorageIDs, {}).code == RespOk);
    }

    // a big data phase that comes on its own (no command before it) is passed over whole, and the
    // session goes on
    cable.in.push_back(Container(2, OpSendObject, {}, std::vector<uint8_t>(1536 * 1024, 9)));
    CHECK(r.Serve());
    CHECK(cable.in.empty());
    CHECK(Ask(r, cable, OpGetStorageIDs, {}).code == RespOk);

    CHECK(Ask(r, cable, 0x9999, {}).code == RespNotSupported);
    CHECK(Ask(r, cable, OpCloseSession, {}).code == RespOk);
    // a file of more than 1 MB sent with no session open is dropped whole: the next command is
    // read as one, not out of the middle of the file
    a = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(1536 * 1024, 7))});
    CHECK(a.code == RespSessionNotOpen);
    CHECK(Ask(r, cable, OpGetDeviceInfo, {}).code == RespOk);
    // the cable gone: Serve ends
    cable.in.clear();
    CHECK(!r.Serve());

    // the folder of mods of a game (17): only what stays inside it
    {
        std::string game, inner;
        CHECK(SplitModsPath("Game", game, inner) == ModsPath::No);
        CHECK(SplitModsPath("Game/Game [0100000000010000][v0].nsp", game, inner) == ModsPath::No);
        CHECK(SplitModsPath("Game/Mods & Cheats.txt", game, inner) == ModsPath::No);
        CHECK(SplitModsPath("Game/Mods & Cheats", game, inner) == ModsPath::Root && game == "Game" && inner.empty());
        CHECK(SplitModsPath("Game/Mods & Cheats/romfs/a.bin", game, inner) == ModsPath::Inside && game == "Game" && inner == "romfs/a.bin");
        CHECK(SplitModsPath("Game/Mods & Cheats/cheats", game, inner) == ModsPath::Inside && inner == "cheats");
        CHECK(SplitModsPath("Game/Mods & Cheats/../../x", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats/romfs/../../x", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats/./a", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats//a", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats/", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats/a\\..\\b", game, inner) == ModsPath::Bad);
        CHECK(SplitModsPath("Game/Mods & Cheats/sdmc:/x", game, inner) == ModsPath::Bad);
        CHECK(SafePath("romfs/a b.bin") && !SafePath("") && !SafePath("/abs") && !SafePath("a/") && !SafePath("..") && !SafePath("a/\x01"));
    }

    // the zips of the saves (18): the name a drop must have, one level down
    {
        CHECK(SaveZipName("Game", "Ana") == "Game \xC2\xB7 Ana.zip");
        CHECK(SaveZipName("A: B?", "Ana.") == "A_ B_ \xC2\xB7 Ana.zip");
        // the name NXDock shows is the name it takes back
        const std::string shown = SaveZipName(CleanName("Odd/Name*"), "User");
        CHECK(CleanName(shown) == shown);
        std::string game, file;
        CHECK(SaveDrop("Game/Game \xC2\xB7 Ana.zip", game, file) && game == "Game" && file == "Game \xC2\xB7 Ana.zip");
        CHECK(!SaveDrop("Game \xC2\xB7 Ana.zip", game, file));     // at the root
        CHECK(!SaveDrop("Game/sub/x.zip", game, file));            // deeper
        CHECK(!SaveDrop("Game/x.txt", game, file));                // not a zip
        CHECK(!SaveDrop("Game/.zip", game, file));
        CHECK(!SaveDrop("../x.zip", game, file) && !SaveDrop("/x.zip", game, file));
    }

    // the SD card (19): a file over 4 GB - 1 is kept in parts on FAT32; the storage opens each new
    // file with its size through what it is given
    {
        CHECK(!nxdock::fileops::NeedsParts(0xFFFFFFFFull) && nxdock::fileops::NeedsParts(0x100000000ull));
        std::string opened;
        uint64_t asked = 0;
        FolderStorage sized(root, "SD card", [&](const std::string& path, uint64_t size) {
            opened = path;
            asked = size;
            return std::fopen(path.c_str(), "wb");
        });
        Write(root + "/sized.bin.part", "old"); // left by a copy that broke off
        bool busy = true;
        auto sink = sized.Create("sized.bin", 3, busy);
        CHECK(sink && !busy && asked == 3 && opened == root + "/sized.bin.part");
        CHECK(sink && sink->Write("abc", 3) && sink->Close(true));
        CHECK(ReadFile(root + "/sized.bin") == "abc" && ReadFile(root + "/sized.bin.part") == "<none>");
    }

    // an install behind: the cable is still read, in pieces of 2 KB, and the file arrives whole
    {
        FakeCable c2;
        c2.packet = 1024;
        auto behind = std::make_shared<Behind>();
        Responder r2(c2, {behind}, "NXDock", given);
        CHECK(Ask(r2, c2, OpOpenSession, {1}).code == RespOk);
        const uint32_t id = StorageId(0);
        CHECK(Ask(r2, c2, OpSendObjectPropList, {id, 0xFFFFFFFF, 0x3000, 0, 20000},
                  {Container(2, OpSendObjectPropList, {}, NameProps("slow.nsp").Bytes())}).code == RespOk);
        std::string data(20000, 's');
        for (size_t i = 0; i < data.size(); i++) data[i] = char('a' + i % 26);
        behind->behind = 3;
        c2.sizes.clear();
        CHECK(Ask(r2, c2, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(data.begin(), data.end()))}).code == RespOk);
        CHECK(behind->got == data);
        CHECK(std::count(c2.sizes.begin(), c2.sizes.end(), size_t(2048)) == 3);
    }

    // data ending on a whole packet: its transfer of no bytes is read before the answer, over USB 2
    // and USB 3, in one transfer with its header and in two; any other length reads nothing more
    {
        FakeCable c3;
        auto into = std::make_shared<Behind>();
        Responder r3(c3, {into}, "NXDock", given);
        CHECK(Ask(r3, c3, OpOpenSession, {1}).code == RespOk);
        const uint32_t id = StorageId(0);
        struct Case {
            size_t packet, size;
            bool zlp;
        };
        const Case cases[] = {{512, 500, true}, {1024, 1012, true}, {1024, 2036, true}, {1024, 500, false}, {512, 1012, true}, {1024, 3000, false}};
        for (const auto& k : cases) {
            c3.packet = k.packet;
            into->got.clear();
            CHECK(Ask(r3, c3, OpSendObjectPropList, {id, 0xFFFFFFFF, 0x3000, 0, uint32_t(k.size)},
                      {Container(2, OpSendObjectPropList, {}, NameProps("zlp.nsz").Bytes())}).code == RespOk);
            std::vector<std::vector<uint8_t>> phase = {Container(2, OpSendObject, {}, std::vector<uint8_t>(k.size, 5))};
            if (k.zlp) phase.push_back({});
            c3.answers_before_zlp = 0;
            CHECK(Ask(r3, c3, OpSendObject, {}, phase).code == RespOk);
            CHECK(c3.answers_before_zlp == 0);
            CHECK(c3.in.empty());
            CHECK(into->got.size() == k.size);
            // the session goes on
            CHECK(Ask(r3, c3, OpGetStorageIDs, {}).code == RespOk);
        }
    }

    // a hidden storage (the internal memory before X, #21): not listed and not reachable, and
    // there again once shown
    {
        struct Hideable : Refusing {
            bool hidden = true;
            bool Hidden() const override { return hidden; }
        };
        FakeCable c4;
        auto shown = std::make_shared<Refusing>();
        auto nand = std::make_shared<Hideable>();
        Responder r4(c4, {shown, nand}, "NXDock", given);
        CHECK(Ask(r4, c4, OpOpenSession, {1}).code == RespOk);
        auto ids = Ask(r4, c4, OpGetStorageIDs, {});
        CHECK(ids.code == RespOk && ids.data.size() == 4 + 4);
        CHECK(Ask(r4, c4, OpGetStorageInfo, {StorageId(1)}).code == RespInvalidStorageId);
        CHECK(Ask(r4, c4, OpGetObjectHandles, {StorageId(1), 0, 0xFFFFFFFF}).code == RespInvalidStorageId);
        nand->hidden = false;
        ids = Ask(r4, c4, OpGetStorageIDs, {});
        CHECK(ids.code == RespOk && ids.data.size() == 4 + 8);
        CHECK(Ask(r4, c4, OpGetStorageInfo, {StorageId(1)}).code == RespOk);
    }

    // the list of files copied in a session
    {
        SessionFiles f;
        f.Add("a.nsp", 10);
        f.Add("b.xci", 20);
        f.Add("a.nsp", 30); // copied again: one entry, the new size
        std::vector<Entry> all;
        f.List(all);
        CHECK(all.size() == 2 && all[1].name == "a.nsp" && all[1].size == 30);
        all.clear();
        f.List(all, "b.xci");
        CHECK(all.size() == 1 && all[0].name == "a.nsp");
        CHECK(!f.Rename("a.nsp", "b.xci") && f.Rename("a.nsp", "c.nsp") && f.Has("c.nsp") && !f.Has("a.nsp"));
        CHECK(f.Remove("c.nsp") && !f.Remove("c.nsp"));
        f.Clear();
        CHECK(!f.Has("b.xci"));
    }

    // a file copied to an install folder can still be looked at, deleted and copied again in the
    // same session (Windows replaces a file this way when it is copied again)
    {
        FakeCable c4;
        auto kept = std::make_shared<Kept>();
        Responder r4(c4, {kept}, "NXDock", given);
        CHECK(Ask(r4, c4, OpOpenSession, {1}).code == RespOk);
        const uint32_t id = StorageId(0);
        for (int round = 0; round < 2; round++) {
            a = Ask(r4, c4, OpSendObjectPropList, {id, 0xFFFFFFFF, 0x3000, 0, 100}, {Container(2, OpSendObjectPropList, {}, NameProps("again.nsp").Bytes())});
            CHECK(a.code == RespOk && a.params.size() >= 3);
            const uint32_t h = a.params.size() >= 3 ? a.params[2] : 0;
            CHECK(Ask(r4, c4, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(100, 1))}).code == RespOk);
            const auto info = Ask(r4, c4, OpGetObjectInfo, {h});
            CHECK(info.code == RespOk && ReadName(info.data) == "again.nsp");
            CHECK(Ask(r4, c4, OpGetObjectPropList, {h, 0, 0xFFFFFFFF, 0, 0}).code == RespOk);
            CHECK(Ask(r4, c4, OpDeleteObject, {h}).code == RespOk);
            CHECK(Ask(r4, c4, OpGetObjectInfo, {h}).code == RespInvalidObjectHandle);
        }
    }

    // folders in the list of a session: made with their parents, listed by level, renamed and
    // deleted with what is in them
    {
        SessionFiles f;
        CHECK(f.AddDir("Games/More") && f.HasDir("Games") && f.HasDir("Games/More"));
        f.Add("Games/one.nsp", 10);
        f.Add("Games/More/two.xci", 20);
        f.Add("loose.nsp", 5);
        CHECK(!f.AddDir("loose.nsp"));
        std::vector<Entry> top, in;
        f.List("", top, "", true);
        CHECK(top.size() == 2);
        f.List("Games", in, "", true);
        CHECK(in.size() == 2 && in[0].name == "More" && in[0].dir && in[1].name == "one.nsp");
        Entry e;
        CHECK(f.Stat("Games/More/two.xci", e) && e.name == "two.xci" && e.size == 20 && !e.dir);
        CHECK(!f.Rename("Games", "Games/More/Games") && !f.Rename("loose.nsp", "Nowhere/loose.nsp"));
        CHECK(f.Rename("Games", "Mine") && f.Has("Mine/More/two.xci") && !f.Has("Games/one.nsp"));
        CHECK(f.Remove("Mine") && !f.Has("Mine/one.nsp") && !f.Has("Mine/More/two.xci") && f.Has("loose.nsp"));
        CHECK(InstallKindOf("a.nsp", "nsp") == InstallKind::Game && InstallKindOf("Games/a.xcz", "xcz") == InstallKind::Game);
        CHECK(InstallKindOf("a.txt", "") == InstallKind::Refuse && InstallKindOf("Games/a.txt", "") == InstallKind::Ignore);
    }

    // a folder dragged from Windows to an install folder: it is made first (with SendObjectInfo or
    // SendObjectPropList and the Association format), then each file is sent with it as its
    // parent; the games go to the queue one after another, also from a folder inside it, the rest
    // is taken without an error, and a busy queue makes the computer wait
    {
        FakeCable c5;
        auto folders = std::make_shared<Folders>();
        Responder r5(c5, {folders}, "NXDock", given);
        CHECK(Ask(r5, c5, OpOpenSession, {1}).code == RespOk);
        const uint32_t id = StorageId(0);
        // the folder, with SendObjectInfo
        a = Ask(r5, c5, OpSendObjectInfo, {id, 0xFFFFFFFF}, {Container(2, OpSendObjectInfo, {}, InfoOf("Games", FormatAssociation, 0))});
        CHECK(a.code == RespOk && a.params.size() == 3);
        const uint32_t games = a.params.size() == 3 ? a.params[2] : 0;
        CHECK(Names(r5, c5, id, 0xFFFFFFFF) == std::vector<std::string>{"Games"});
        const auto info = Ask(r5, c5, OpGetObjectInfo, {games});
        CHECK(info.code == RespOk && ReadName(info.data) == "Games" && info.data.size() > 6 && info.data[4] == 0x01 && info.data[5] == 0x30);
        // a folder inside it, with SendObjectPropList
        a = Ask(r5, c5, OpSendObjectPropList, {id, games, FormatAssociation, 0, 0},
                {Container(2, OpSendObjectPropList, {}, NameProps("More").Bytes())});
        CHECK(a.code == RespOk && a.params.size() >= 3);
        const uint32_t more = a.params.size() >= 3 ? a.params[2] : 0;
        // the first game, with SendObjectInfo
        CHECK(Ask(r5, c5, OpSendObjectInfo, {id, games}, {Container(2, OpSendObjectInfo, {}, InfoOf("one.nsp", FormatUndefined, 300))}).code == RespOk);
        CHECK(Ask(r5, c5, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(300, 1))}).code == RespOk);
        // a text next to it: taken and dropped, never queued
        CHECK(Ask(r5, c5, OpSendObjectPropList, {id, games, FormatUndefined, 0, 12},
                  {Container(2, OpSendObjectPropList, {}, NameProps("readme.txt").Bytes())}).code == RespOk);
        CHECK(Ask(r5, c5, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(12, 't'))}).code == RespOk);
        // the second game, in the folder inside, while the queue is still busy with the first:
        // the computer is told to wait, and its next try goes
        folders->busy = true;
        CHECK(Ask(r5, c5, OpSendObjectPropList, {id, more, FormatUndefined, 0, 400},
                  {Container(2, OpSendObjectPropList, {}, NameProps("two.xcz").Bytes())}).code == RespDeviceBusy);
        folders->busy = false;
        CHECK(Ask(r5, c5, OpSendObjectPropList, {id, more, FormatUndefined, 0, 400},
                  {Container(2, OpSendObjectPropList, {}, NameProps("two.xcz").Bytes())}).code == RespOk);
        CHECK(Ask(r5, c5, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(400, 2))}).code == RespOk);
        CHECK(folders->queued == (std::vector<std::string>{"Games/one.nsp", "Games/More/two.xcz"}));
        CHECK(folders->dropped == std::vector<std::string>{"Games/readme.txt"});
        // all stays listed for the session, by level
        CHECK(Names(r5, c5, id, games) == (std::vector<std::string>{"More", "one.nsp", "readme.txt"}));
        CHECK(Names(r5, c5, id, more) == std::vector<std::string>{"two.xcz"});
        // what is not a game, loose in the install folder, is still refused
        CHECK(Ask(r5, c5, OpSendObjectPropList, {id, 0xFFFFFFFF, FormatUndefined, 0, 5},
                  {Container(2, OpSendObjectPropList, {}, NameProps("loose.txt").Bytes())}).code == RespAccessDenied);
        // the folder deleted, with all in it
        CHECK(Ask(r5, c5, OpDeleteObject, {games}).code == RespOk);
        CHECK(Names(r5, c5, id, 0xFFFFFFFF).empty());
    }

    OldHandles(root + "_old");
    PersistentIds(root + "_ids");
    HiddenAgain(root + "_hidden");
    // what the computer deletes and renames on the card is written down, done or not
    {
        const std::string dir = root + "_notes";
        std::system(("rm -rf " + dir + " && mkdir -p " + dir + "/Music").c_str());
        Write(dir + "/a.txt", "a");
        Write(dir + "/Music/song.mp3", "song");
        std::vector<std::string> notes;
        FakeCable c;
        auto card = std::make_shared<FolderStorage>(dir, "microSD", nullptr, [&](const std::string& text) { notes.push_back(text); });
        Responder r1(c, {card}, "NXDock", given);
        CHECK(Ask(r1, c, OpOpenSession, {1}).code == RespOk);
        auto h = HandlesOf(r1, c, StorageId(0), 0xFFFFFFFF);
        CHECK(notes.empty());
        CHECK(RenameTo(r1, c, h["a.txt"], "b.txt").code == RespOk);
        CHECK(Ask(r1, c, OpDeleteObject, {h["Music"]}).code == RespOk);
        CHECK(Ask(r1, c, OpDeleteObject, {h["Music"]}).code == RespInvalidObjectHandle); // nothing was there: no line
        std::remove((dir + "/b.txt").c_str());
        CHECK(Ask(r1, c, OpDeleteObject, {h["a.txt"]}).code == RespAccessDenied);
        CHECK(RenameTo(r1, c, h["a.txt"], "c.txt").code == RespAccessDenied);
        CHECK(notes == (std::vector<std::string>{"renamed " + dir + "/a.txt, to " + dir + "/b.txt", "deleted the folder " + dir + "/Music",
                                                 "could not delete " + dir + "/b.txt",
                                                 "could not rename " + dir + "/b.txt, to " + dir + "/c.txt"}));
    }
    // with a limit of lines for each connection, and how many more there were
    {
        std::vector<std::string> lines;
        ChangeNotes changes([&](const std::string& line) { lines.push_back(line); }, 3);
        for (int i = 0; i < 3; i++) changes.Add("deleted " + std::to_string(i));
        changes.End();
        CHECK(lines == (std::vector<std::string>{"deleted 0", "deleted 1", "deleted 2"}));
        lines.clear();
        for (int i = 0; i < 1000; i++) changes.Add("deleted " + std::to_string(i));
        CHECK(lines.size() == 3);
        changes.End();
        CHECK(lines == (std::vector<std::string>{"deleted 0", "deleted 1", "deleted 2", "and 997 more deleted or renamed"}));
        lines.clear();
        changes.End();
        CHECK(lines.empty());
    }
    // the handles go round without the two that are not objects
    {
        Handles end(0xFFFFFFFD);
        CHECK(end.Next() == 0xFFFFFFFD && end.Next() == 0xFFFFFFFE && end.Next() == 1 && end.Next() == 2);
        Handles zero(0);
        CHECK(zero.Next() == 1);
    }

    // the command is waited for without a limit; the data of a file inside it may time out (a copy
    // cancelled on the computer's side must not hold the session for ever)
    CHECK(cable.reads_waiting > 0);
    CHECK(cable.reads_in_command > 0);
    CHECK(!cable.waiting);
    if (failures) {
        std::printf("mtp_test: %d failures\n", failures);
        return 1;
    }
    std::printf("mtp_test: ok\n");
    return 0;
}
