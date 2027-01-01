// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The list of the games NXDock compressed, and the look for sigpatches on an SD card made up here
// (24A).
#include "compress_meta.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void Touch(const std::string& p, const char* text = "") {
    if (FILE* f = std::fopen(p.c_str(), "w")) {
        std::fputs(text, f);
        std::fclose(f);
    }
}

int main() {
    const std::string root = "/tmp/compress_meta";
    std::system(("rm -rf " + root + " && mkdir -p " + root).c_str());
    {
        const std::string path = root + "/compressed.txt";
        CHECK(LoadCompressed(path).empty());
        std::vector<CompressedGame> games = {{0x0100BB801B79C000ull, "0123456789ABCDEF0123456789ABCDEF", 3900000000ull, 1794300000},
                                             {0x01003DA0254A4000ull, "FEDCBA9876543210FEDCBA9876543210", 20000000ull, 1794300100}};
        CHECK(SaveCompressed(path, games));
        const auto back = LoadCompressed(path);
        CHECK(back.size() == 2 && back[0].app_id == games[0].app_id && back[0].program == games[0].program && back[0].saved == games[0].saved &&
              back[1].when == games[1].when);
        CHECK(SaveCompressed(path, {}) && LoadCompressed(path).empty());
        // cut between taking the old list away and putting the new one in its place: the new one,
        // whole in .tmp, is read (the mark keeps an official update off a compressed game)
        CHECK(SaveCompressed(path, games));
        std::rename(path.c_str(), (path + ".tmp").c_str());
        CHECK(LoadCompressed(path).size() == 2);
        std::remove((path + ".tmp").c_str());
    }
    {
        // what every mark saves: a game and its DLC are told apart by their IDs, and what is no
        // longer installed does not count
        const unsigned long long game = 0x0100ABCD12340000ull, dlc = 0x0100ABCD12341001ull, second = 0x0100ABCD12341002ull, other = 0x0100BB801B79C000ull;
        const std::vector<CompressedGame> marks = {{game, "", 3000, 0}, {dlc, "", 200, 0}, {second, "", 50, 0}, {other, "", 7, 0}};
        CHECK(!IsDlc(game) && IsDlc(dlc) && DlcGame(dlc) == game && DlcGame(second) == game);
        CHECK(DlcSaved(marks, game) == 250 && DlcSaved(marks, other) == 0);
        CHECK(SavedNow(marks, [](unsigned long long) { return true; }) == 3257);
        CHECK(SavedNow(marks, [&](unsigned long long id) { return id != other && id != second; }) == 3200);
        CHECK(SavedNow(marks, [](unsigned long long) { return false; }) == 0 && SavedNow({}, [](unsigned long long) { return true; }) == 0);
    }
    {
        // the records of a game written down before a merge changes them, and read back whole
        const std::string path = root + "/records.txt";
        const std::vector<PendingRecord> recs = {{0x0100ABCD12340000ull, 196608, 0x80, 5}, {0x0100ABCD12341001ull, 65536, 0x82, 4}};
        CHECK(SavePendingRecords(path, 0x0100ABCD12340000ull, recs));
        unsigned long long app = 0;
        std::vector<PendingRecord> back;
        CHECK(LoadPendingRecords(path, app, back) && app == 0x0100ABCD12340000ull && back.size() == 2 && back[0].version == 196608 &&
              back[1].type == 0x82 && back[1].storage == 4);
        // cut while it was written: nothing is pushed from it
        std::FILE* f = std::fopen(path.c_str(), "w");
        std::fputs("0100ABCD12340000 2\n0100ABCD12340000 196608 128 5\n", f);
        std::fclose(f);
        CHECK(!LoadPendingRecords(path, app, back));
        CHECK(!LoadPendingRecords(root + "/none.txt", app, back));
    }
    {
        // no patches, then each of the three ways
        const std::string sd = root + "/sd";
        std::system(("mkdir -p " + sd + "/atmosphere/kip_patches/fs_patches/empty " + sd + "/bootloader").c_str());
        CHECK(!FindSigpatches(sd).found); // an empty folder is not patches
        Touch(sd + "/bootloader/patches.ini", "[Loader:1]\n.nosigchk=0:0x0:0x1,00\n");
        CHECK(!FindSigpatches(sd).found);
        Touch(sd + "/bootloader/patches.ini", "[FS:0123456789ABCDEF]\n.nosigchk=0:0x0:0x1,00\n");
        auto s = FindSigpatches(sd);
        CHECK(s.found && s.how == "bootloader/patches.ini");
        Touch(sd + "/atmosphere/kip_patches/fs_patches/empty/ABCDEF.ips");
        s = FindSigpatches(sd);
        CHECK(s.found && s.how == "atmosphere/kip_patches/fs_patches");
        std::system(("rm -rf " + sd + " && mkdir -p " + sd + "/atmosphere/contents/420000000000000B").c_str());
        Touch(sd + "/atmosphere/contents/420000000000000B/exefs.nsp");
        s = FindSigpatches(sd);
        CHECK(s.found && s.how == "sys-patch");
        // the Atmosphère with the patches inside it (#204): asked of exosphère, or told by its
        // template of exosphere.ini; the template of the Atmosphère of Atmosphere-NX is not it
        std::system(("rm -rf " + sd + " && mkdir -p " + sd + "/atmosphere/config_templates").c_str());
        CHECK(!FindSigpatches(sd).found);
        s = FindSigpatches(sd, true);
        CHECK(s.found && s.how == "Atmosphère+");
        Touch(sd + "/atmosphere/config_templates/exosphere.ini", "[exosphere]\ndebugmode=1\nblank_prodinfo_sysmmc=0\n");
        CHECK(!FindSigpatches(sd).found);
        Touch(sd + "/atmosphere/config_templates/exosphere.ini",
              "[exosphere]\ndebugmode=1\n\n[loader]\nenable_es_patches_sysmmc=u8!0x1\nenable_es_patches_emummc=u8!0x1\n");
        s = FindSigpatches(sd);
        CHECK(s.found && s.how == "Atmosphère+");
        // with old .ips left beside it, the Atmosphère is the one told
        std::system(("mkdir -p " + sd + "/atmosphere/kip_patches/fs_patches/old").c_str());
        Touch(sd + "/atmosphere/kip_patches/fs_patches/old/ABCDEF.ips");
        CHECK(FindSigpatches(sd).how == "Atmosphère+");
        CHECK(!AtmosphereEmbedsPatches()); // on the computer, never
    }
    {
        // the line on the page of a game: every time without sigpatches with its option on; the
        // SD card read once, and again only after Refresh (NXDock back in focus)
        const std::string none = root + "/none", patched = root + "/sd";
        std::system(("rm -rf " + none + " && mkdir -p " + none).c_str());
        SigpatchCache cache;
        CHECK(SigpatchLine(true, cache, none));
        CHECK(SigpatchLine(true, cache, none)); // not only once
        CHECK(!SigpatchLine(false, cache, none)); // the option off
        std::system(("mkdir -p " + none + "/atmosphere/contents/420000000000000B").c_str());
        Touch(none + "/atmosphere/contents/420000000000000B/exefs.nsp");
        CHECK(SigpatchLine(true, cache, none)); // kept: the SD card is not read every frame
        cache.Refresh();
        CHECK(!SigpatchLine(true, cache, none) && cache.Get(none).how == "sys-patch"); // read again
        SigpatchCache off;
        CHECK(!SigpatchLine(false, off, none));
        SigpatchCache found;
        CHECK(!SigpatchLine(true, found, patched));
    }
    if (failures) std::printf("%d failed\n", failures);
    else std::printf("compress_meta: all passed\n");
    return failures ? 1 : 0;
}
