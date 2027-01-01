// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The saves over MTP, as NXDock shows them (mtp_more.cpp itself, over a console made up here): a zip
// dropped over the one shown restores the save, whether the computer deletes the one there first
// (Replace in a file explorer) or sends it straight; and nothing the computer deletes, renames or
// leaves half way ever touches a save.
#include "log.hpp"
#include "mods.hpp"
#include "mtp_cable.hpp"
#include "mtp_more.hpp"
#include "space.hpp"
#include "uninstall.hpp"
#include "usb_disks.hpp"
#include "vault.hpp"

#include <cstdlib>
#include <tuple>
#include <unistd.h>

FakeConsole g_console;

namespace {

constexpr u64 kGame = 0x0100000000010000, kOther = 0x0100000000020000;
constexpr const char* kCopy = "sdmc:/switch/NXDock/saves/0100000000010000/1-0-07000000-v0.zip"; // one the user made

using Key = std::tuple<u64, int, int>; // the game, the user, the kind
std::map<Key, std::string> g_saves;    // what each save holds
std::vector<std::string> g_before;     // the saves kept before a restore, in order
bool g_restore_fails = false;
int g_zips = 0; // zips made of a save

FsSaveDataInfo SaveOf(u64 app, unsigned char user) {
    FsSaveDataInfo i{};
    i.application_id = app;
    i.save_data_type = FsSaveDataType_Account;
    std::memcpy(&i.uid, &user, 1);
    return i;
}

} // namespace

// what mtp_more.cpp uses of the rest of NXDock
void log_write(const char*, ...) {}
namespace nxdock {
u64 OwnProgramId() { return 0x010000000000100D; }
std::shared_ptr<InstalledNsp> OpenInstalledNsp(unsigned long long, unsigned, unsigned char, bool) { return nullptr; }
std::vector<UsbDisk> UsbDisks() { return {}; }
std::string ContentsDir(unsigned long long) { return "contents"; }
Vault::Vault() {}
Vault::~Vault() {}
std::vector<Vault::User> Vault::Users(bool) {
    std::vector<User> out;
    for (const auto& [id, name] : std::map<int, std::string>{{7, "Ana"}, {8, "Bob"}, {1, "Lee"}, {2, "Lee"}}) {
        User u{};
        u.uid[0] = (unsigned char)id;
        u.name = name;
        out.push_back(u);
    }
    return out;
}
bool SaveZipTo(const unsigned char uid[16], unsigned long long app_id, int kind, const std::string& zip_path) {
    g_zips++;
    ::Write(zip_path, g_saves.at({app_id, uid[0], kind}));
    return true;
}
std::string RestoreSdZip(const unsigned char uid[16], const std::string&, int kind, unsigned long long app_id, const std::string& zip,
                         const std::string&) {
    auto& save = g_saves.at({app_id, uid[0], kind});
    g_before.push_back(save);
    if (g_restore_fails) return "failed";
    save = ReadFile(zip);
    return {};
}
std::string ShownVersion(unsigned long long, unsigned, unsigned char, ContentPlace) { return {}; }
} // namespace nxdock

namespace {

const std::string kAna = "Game \xC2\xB7 Ana.zip", kBob = "Game \xC2\xB7 Bob.zip", kLee = "Other \xC2\xB7 Lee.zip";

// A computer connected to NXDock, with the saves open: one for each connection.
struct Computer {
    FakeCable cable;
    Responder r;
    const uint32_t id = StorageId(0);
    uint32_t game = 0, other = 0;
    explicit Computer(const std::vector<std::shared_ptr<Storage>>& storages) : r(cable, storages, "NXDock", given) {
        CHECK(Ask(r, cable, OpOpenSession, {1}).code == RespOk);
        const auto games = HandlesOf(r, cable, id, 0xFFFFFFFF);
        CHECK(games.size() == 2 && games.count("Game") && games.count("Other"));
        if (games.count("Game")) game = games.at("Game");
        if (games.count("Other")) other = games.at("Other");
    }
    std::vector<std::string> Shown() { return Names(r, cable, id, game); }
    // 0, no handle at all, when it is not shown
    uint32_t HandleOf(const std::string& zip) { return HandleOf(zip, game); }
    uint32_t HandleOf(const std::string& zip, uint32_t folder) { return HandlesOf(r, cable, id, folder)[zip]; }
    uint16_t Delete(uint32_t handle) { return Ask(r, cable, OpDeleteObject, {handle}).code; }
    std::string Read(uint32_t handle) {
        const auto a = Ask(r, cable, OpGetObject, {handle});
        return a.code == RespOk ? std::string(a.data.begin(), a.data.end()) : "<refused>";
    }
    // a zip announced to a game: its handle, or 0 with the answer in `code`
    uint16_t code = 0;
    uint32_t Announce(const std::string& name, size_t size) {
        const auto a = Ask(r, cable, OpSendObjectPropList, {id, game, FormatUndefined, 0, uint32_t(size)},
                           {Container(2, OpSendObjectPropList, {}, NameProps(name).Bytes())});
        code = a.code;
        return code == RespOk && a.params.size() >= 3 ? a.params[2] : 0;
    }
    uint32_t Send(const std::string& name, const std::string& data) {
        const uint32_t h = Announce(name, data.size());
        if (h) code = Ask(r, cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(data.begin(), data.end()))}).code;
        return h;
    }
};

const std::vector<std::string> kBoth = {kAna, kBob};

void Fresh() {
    g_saves = {{{kGame, 7, 0}, "ana now"}, {{kGame, 8, 0}, "bob now"}, {{kOther, 1, 0}, "lee one"}, {{kOther, 2, 0}, "lee two"}};
    g_before.clear();
    g_restore_fails = false;
    g_zips = 0;
    g_console.running = 0;
}
const std::string& Ana() { return g_saves.at({kGame, 7, 0}); }
// every save but the one of Ana is as it was, and so is the copy the user made
bool RestAsItWas() {
    return g_saves.size() == 4 && g_saves.at({kGame, 8, 0}) == "bob now" && g_saves.at({kOther, 1, 0}) == "lee one" &&
           g_saves.at({kOther, 2, 0}) == "lee two" && ReadFile(kCopy) == "a copy of mine";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || chdir(argv[1]) != 0) return 2;
    std::system("rm -rf sdmc: && mkdir -p sdmc:/switch/NXDock/tmp sdmc:/switch/NXDock/saves/0100000000010000");
    Write(kCopy, "a copy of mine");
    g_console.saves = {SaveOf(kGame, 7), SaveOf(kGame, 8), SaveOf(kOther, 1), SaveOf(kOther, 2)};
    nxdock::MtpSetInstalled([] {
        std::vector<nxdock::InstalledApp> apps(2);
        apps[0].app_id = kGame;
        apps[0].name = "Game";
        apps[1].app_id = kOther;
        apps[1].name = "Other";
        return apps;
    });
    // the storages live from one connection to the next, as mtp.cpp keeps them
    const auto start = [] {
        nxdock::MtpMoreStop();
        Fresh();
        std::vector<std::shared_ptr<Storage>> storages;
        nxdock::MtpAddMore(storages, 2);
        return storages;
    };

    // Replace in a file explorer: the zip there deleted, then the other one sent with its name
    {
        const auto storages = start();
        Computer pc(storages);
        CHECK(pc.Shown() == kBoth);
        const uint32_t was = pc.HandleOf(kAna);
        CHECK(pc.Read(was) == "ana now");
        for (const std::string data : {"ana of the zip", "ana of another zip"}) { // and once more in the same connection
            const std::string before = Ana();
            g_before.clear();
            const uint32_t old = pc.HandleOf(kAna);
            CHECK(pc.Delete(old) == RespOk);
            CHECK(Ana() == before && g_before.empty()); // the save is not touched by the delete
            CHECK(pc.Shown() == std::vector<std::string>{kBob});
            CHECK(Ask(pc.r, pc.cable, OpGetObjectInfo, {old}).code == RespInvalidObjectHandle);
            const uint32_t h = pc.Send(kAna, data);
            CHECK(h && pc.code == RespOk);
            CHECK(Ana() == data && g_before == std::vector<std::string>{before});
            // the computer finds what it has just made, which is the save as it is now
            const auto info = Ask(pc.r, pc.cable, OpGetObjectInfo, {h});
            CHECK(info.code == RespOk && ReadName(info.data) == kAna);
            CHECK(pc.Read(h) == data);
            CHECK(pc.Shown() == kBoth);
        }
        CHECK(RestAsItWas());
    }

    // a computer that sends it straight over the one there
    {
        const auto storages = start();
        Computer pc(storages);
        CHECK(pc.Shown() == kBoth);
        CHECK(pc.Send(kAna, "straight") && pc.code == RespOk);
        CHECK(Ana() == "straight" && g_before == std::vector<std::string>{"ana now"} && RestAsItWas());
        CHECK(pc.Shown() == kBoth);
    }

    // Windows asks for the format of every object of the storage after the first delete of a session
    // (R-YaTian/libhaze#4): a zip is made to tell its size or to be read, never to tell what it is,
    // so replacing one does not wait for the zips of all the saves
    {
        const auto storages = start();
        Computer pc(storages);
        const auto walk = [&] {
            size_t files = 0;
            for (const uint32_t folder : {pc.game, pc.other}) {
                const auto list = Ask(pc.r, pc.cable, OpGetObjectHandles, {pc.id, 0, folder});
                Reader rd(list.data.data(), list.data.size());
                uint32_t n = 0, h = 0;
                rd.U32(n);
                for (uint32_t i = 0; i < n && rd.U32(h); i++) {
                    files++;
                    const auto value = Ask(pc.r, pc.cable, OpGetObjectPropValue, {h, PropObjectFormat});
                    CHECK(value.code == RespOk && value.data == (std::vector<uint8_t>{0x00, 0x30})); // a file
                    const auto props = Ask(pc.r, pc.cable, OpGetObjectPropList, {h, 0, PropObjectFormat, 0, 0});
                    CHECK(props.code == RespOk && props.data.size() == 4 + 4 + 2 + 2 + 2 && props.data[0] == 1 && props.data[12] == 0x00 && props.data[13] == 0x30);
                    Ask(pc.r, pc.cable, OpGetObjectPropList, {h, 0, 0, 8, 0});
                }
                const auto folder_is = Ask(pc.r, pc.cable, OpGetObjectPropValue, {folder, PropObjectFormat});
                CHECK(folder_is.code == RespOk && folder_is.data == (std::vector<uint8_t>{0x01, 0x30}));
            }
            return files;
        };
        CHECK(walk() == 4 && g_zips == 0);
        CHECK(pc.Shown() == kBoth && g_zips == 2); // the folder of a game opened: the two in it, for their sizes
        CHECK(pc.Delete(pc.HandleOf(kAna)) == RespOk);
        CHECK(walk() == 3);
        CHECK(pc.Send(kAna, "ana of the zip") && pc.code == RespOk);
        CHECK(Ana() == "ana of the zip" && RestAsItWas());
        CHECK(g_zips == 2);
        CHECK(pc.Shown() == kBoth && g_zips == 3); // only the one restored is made again
    }

    // only deleted: the save stays as it was, and its zip is there again for the next connection
    {
        const auto storages = start();
        {
            Computer pc(storages);
            CHECK(pc.Delete(pc.HandleOf(kAna)) == RespOk && pc.Delete(pc.HandleOf(kBob)) == RespOk);
            CHECK(pc.Shown().empty());
        }
        CHECK(Ana() == "ana now" && g_before.empty() && RestAsItWas());
        Computer again(storages);
        CHECK(again.Shown() == kBoth);
        CHECK(again.Read(again.HandleOf(kAna)) == "ana now");
    }

    // deleted, and the other one breaks off half way, or cannot be restored: the save and its zip stay
    {
        const auto storages = start();
        Computer pc(storages);
        CHECK(pc.Delete(pc.HandleOf(kAna)) == RespOk);
        CHECK(pc.Announce(kAna, 100));
        CHECK(Ask(pc.r, pc.cable, OpSendObject, {}, {Container(2, OpSendObject, {}, std::vector<uint8_t>(10, 'x'))}).code == RespIncompleteTransfer);
        CHECK(Ana() == "ana now" && g_before.empty());
        CHECK(pc.Shown() == kBoth);
        g_restore_fails = true;
        CHECK(pc.Delete(pc.HandleOf(kAna)) == RespOk);
        CHECK(pc.Send(kAna, "bad") && pc.code == RespIncompleteTransfer);
        CHECK(Ana() == "ana now" && RestAsItWas());
        CHECK(pc.Shown() == kBoth);
    }

    // its game is running: neither deleted nor restored, so nothing goes out of sight for nothing
    {
        const auto storages = start();
        Computer pc(storages);
        const uint32_t h = pc.HandleOf(kAna);
        g_console.running = kGame;
        CHECK(pc.Delete(h) == RespAccessDenied);
        CHECK(!pc.Send(kAna, "x") && pc.code == RespAccessDenied);
        CHECK(pc.Shown() == kBoth);
        // opened between the two: the zip is there again, as its save is
        g_console.running = 0;
        CHECK(pc.Delete(h) == RespOk);
        g_console.running = kGame;
        CHECK(!pc.Send(kAna, "x") && pc.code == RespAccessDenied);
        CHECK(pc.Shown() == kBoth);
        CHECK(Ana() == "ana now" && g_before.empty() && RestAsItWas());
    }

    // the rest is still refused: the folder of a game, a new name, a folder made, a zip that is of no
    // save, and one of two saves with the same name (which of them is not known)
    {
        const auto storages = start();
        Computer pc(storages);
        CHECK(pc.Delete(pc.game) == RespAccessDenied);
        CHECK(RenameTo(pc.r, pc.cable, pc.HandleOf(kAna), "mine.zip").code == RespAccessDenied);
        CHECK(RenameTo(pc.r, pc.cable, pc.game, "Mine").code == RespAccessDenied);
        CHECK(Ask(pc.r, pc.cable, OpSendObjectInfo, {pc.id, pc.game}, {Container(2, OpSendObjectInfo, {}, InfoOf("New", FormatAssociation, 0))}).code ==
              RespAccessDenied);
        CHECK(!pc.Send("other.zip", "x") && pc.code == RespAccessDenied);
        CHECK(pc.Delete(pc.HandleOf(kLee, pc.other)) == RespAccessDenied);
        CHECK(Names(pc.r, pc.cable, pc.id, pc.other).size() == 2);
        CHECK(pc.Shown() == kBoth);
        CHECK(Ana() == "ana now" && g_before.empty() && RestAsItWas());
    }

    // what the computer asked, in mtp.log
    nxdock::MtpNotesEnd();
    const std::string log = ReadFile("sdmc:/switch/NXDock/mtp.log");
    CHECK(log.find(" saves: Game/" + kAna + " left out of the list: the computer deleted it, its save was not touched\n") != std::string::npos);
    CHECK(log.find(" saves: Game/" + kAna + " refused: not deleted, 0100000000010000 is running\n") != std::string::npos);
    CHECK(log.find(" saves: Game refused: only a zip can be deleted\n") != std::string::npos);
    nxdock::MtpMoreStop();
    CHECK(ReadFile(kCopy) == "a copy of mine");
    if (failures) {
        std::printf("mtp_saves_test: %d failures\n", failures);
        return 1;
    }
    std::printf("mtp_saves_test: ok\n");
    return 0;
}
