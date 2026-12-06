// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Mods on the computer: where each kind of package puts its files, a package put and taken
// away leaving nothing behind, and a second package that would write over the first refused.
#include "mods.hpp"
#include "mod_name.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <sys/stat.h>

using namespace nxdock;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static bool Exists(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

int main() {
    const unsigned long long id = 0x0100000000010000ull;
    {
        // what stops working when the game goes to another build (19A)
        const std::string atm = "/tmp/mods_risk/atmosphere";
        std::system(("rm -rf /tmp/mods_risk && mkdir -p " + atm + "/contents/0100000000010000/cheats " + atm +
                     "/exefs_patches/60fps " + atm + "/contents/0100000000010000/exefs").c_str());
        auto touch = [](const std::string& p) { if (FILE* f = std::fopen(p.c_str(), "w")) std::fclose(f); };
        touch(atm + "/contents/0100000000010000/cheats/AAAAAAAAAAAAAAAA.txt");
        touch(atm + "/contents/0100000000010000/cheats/aaaaaaaaaaaabbbb.txt");
        touch(atm + "/exefs_patches/60fps/AAAAAAAAAAAAAAAA0000000000000000.ips");
        touch(atm + "/exefs_patches/60fps/CCCCCCCCCCCCCCCC0000000000000000.ips");
        auto r = ModsAtRiskFor(atm, id, "AAAAAAAAAAAAAAAA", "BBBBBBBBBBBBBBBB");
        CHECK(r.cheats == 2 && r.patches == 1 && !r.exefs && r.Any());
        touch(atm + "/contents/0100000000010000/exefs/main");
        r = ModsAtRiskFor(atm, id, "AAAAAAAAAAAAAAAA", "BBBBBBBBBBBBBBBB");
        CHECK(r.exefs);
        CHECK(!ModsAtRiskFor(atm, id, "AAAAAAAAAAAAAAAA", "aaaaaaaaaaaaaaaa").Any()); // the same build
        CHECK(!ModsAtRiskFor(atm, id, "AAAAAAAAAAAAAAAA", "").Any());                 // the new one not known
        touch(atm + "/contents/0100000000010000/cheats/BBBBBBBBBBBBBBBB.txt");
        r = ModsAtRiskFor(atm, id, "", "BBBBBBBBBBBBBBBB");
        CHECK(r.cheats == 0 && r.patches == 0 && r.exefs); // cheats for the new build there already
        CHECK(!ModsAtRiskFor(atm, 0x0100000000020000ull, "AAAAAAAAAAAAAAAA", "BBBBBBBBBBBBBBBB").cheats);
    }
    CHECK(ModTarget("atmosphere/contents/0100000000010000/romfs/a.bin", id) == "romfs/a.bin");
    CHECK(ModTarget("contents/0100000000010000/exefs/main.npdm", id) == "exefs/main.npdm");
    CHECK(ModTarget("0100000000010000/romfs/x/y.txt", id) == "romfs/x/y.txt");
    CHECK(ModTarget("60fps/exefs/patch.ips", id) == "exefs/patch.ips");
    CHECK(ModTarget("romfs/data.arc", id) == "romfs/data.arc");
    CHECK(ModTarget("RomFS/data.arc", id) == "romfs/data.arc");
    CHECK(ModTarget("contents/0100000000020000/romfs/a.bin", id).empty()); // another game
    CHECK(ModTarget("readme.txt", id).empty());
    CHECK(ModTarget("romfs/../../evil", id).empty());
    CHECK(ModTarget("romfs/", id).empty());

    const std::string root = "/tmp/mods_test";
    std::system(("rm -rf " + root + " && mkdir -p " + root + "/mods/0100000000010000 " + root + "/contents").c_str());
    const std::string py = "python3 -c \"import zipfile; "
                           "z=zipfile.ZipFile('" + root + "/mods/0100000000010000/HD.zip','w',zipfile.ZIP_DEFLATED); "
                           "z.writestr('HD/romfs/tex/a.bin','A'*5000); z.writestr('HD/romfs/tex/b.bin','B'); z.writestr('HD/readme.txt','x'); z.close(); "
                           "z=zipfile.ZipFile('" + root + "/mods/Clash.zip','w'); "
                           "z.writestr('atmosphere/contents/0100000000010000/romfs/tex/a.bin','C'); z.close(); "
                           "z=zipfile.ZipFile('" + root + "/mods/Other.zip','w'); "
                           "z.writestr('contents/0100000000099000/romfs/z.bin','Z'); z.close()\"";
    CHECK(std::system(py.c_str()) == 0);
    const std::string state = root + "/mods/.installed", contents = root + "/contents/0100000000010000";

    auto pkgs = ModPackages(root + "/mods", state, id);
    CHECK(pkgs.size() == 2); // HD and Clash; Other is for another game
    const ModPackage* hd = nullptr;
    const ModPackage* clash = nullptr;
    for (const auto& p : pkgs) {
        if (p.name == "HD") hd = &p;
        if (p.name == "Clash") clash = &p;
    }
    CHECK(hd && hd->files == 2 && !hd->on);
    std::string conflict;
    if (hd && clash) {
        CHECK(InstallMod(*hd, id, contents, state, conflict));
        CHECK(Exists(contents + "/romfs/tex/a.bin") && Exists(contents + "/romfs/tex/b.bin"));
        CHECK(ModPackages(root + "/mods", state, id)[1].on || ModPackages(root + "/mods", state, id)[0].on);
        // the other package would write over a.bin: refused, nothing written
        CHECK(!InstallMod(*clash, id, contents, state, conflict) && conflict == "romfs/tex/a.bin");
        // putting the same package again is fine (its own files)
        CHECK(InstallMod(*hd, id, contents, state, conflict));
        CHECK(RemoveMod(*hd, id, contents, state));
        CHECK(!Exists(contents + "/romfs/tex/a.bin") && !Exists(contents + "/romfs"));
        CHECK(Exists(contents)); // the game's own folder stays
        CHECK(InstallMod(*clash, id, contents, state, conflict));
        CHECK(RemoveMod(*clash, id, contents, state));
    }
    // #14: an add-on over its base, with a copy of what it replaces
    if (hd && clash) {
        auto read = [](const std::string& p) {
            std::string out;
            if (FILE* f = std::fopen(p.c_str(), "rb")) {
                char b[16];
                size_t n;
                while ((n = std::fread(b, 1, sizeof(b), f)) > 0) out.append(b, n);
                std::fclose(f);
            }
            return out;
        };
        const std::string a = contents + "/romfs/tex/a.bin";
        CHECK(InstallMod(*hd, id, contents, state, conflict));
        ModConflict found;
        CHECK(!InstallMod(*clash, id, contents, state, conflict, false, &found));
        CHECK(found.owner == "HD" && found.files == 1 && !found.before);
        CHECK(read(a).size() == 5000); // nothing written without asking
        CHECK(InstallMod(*clash, id, contents, state, conflict, true, &found));
        CHECK(read(a) == "C");
        CHECK(ModsOver(state, id, "HD") == std::vector<std::string>{"Clash"});
        for (const auto& p : ModPackages(root + "/mods", state, id)) {
            if (p.name == "Clash") CHECK(p.on && p.over == "HD" && !p.over_before);
        }
        CHECK(InstallMod(*clash, id, contents, state, conflict)); // again: its own files now
        CHECK(read(a) == "C");
        CHECK(RemoveMod(*clash, id, contents, state)); // the add-on off: the base's file comes back
        CHECK(read(a).size() == 5000 && Exists(contents + "/romfs/tex/b.bin"));
        CHECK(!Exists(state + "/0100000000010000/Clash.over") && !Exists(state + "/0100000000010000/Clash.backup"));
        CHECK(ModsOver(state, id, "HD").empty());
        // the base off first: the add-on's file stays, and goes with it
        CHECK(InstallMod(*clash, id, contents, state, conflict, true));
        CHECK(RemoveMod(*hd, id, contents, state));
        CHECK(read(a) == "C" && !Exists(contents + "/romfs/tex/b.bin"));
        CHECK(RemoveMod(*clash, id, contents, state));
        CHECK(!Exists(a) && !Exists(contents + "/romfs"));
    }
    // a file that was there before is written over only when asked, and comes back
    std::system(("mkdir -p " + contents + "/romfs/tex && echo mine > " + contents + "/romfs/tex/b.bin").c_str());
    if (hd) {
        ModConflict found;
        CHECK(!InstallMod(*hd, id, contents, state, conflict, false, &found) && conflict == "romfs/tex/b.bin");
        CHECK(found.before && found.owner.empty() && found.files == 1);
        CHECK(InstallMod(*hd, id, contents, state, conflict, true));
        CHECK(RemoveMod(*hd, id, contents, state));
        CHECK(Exists(contents + "/romfs/tex/b.bin") && !Exists(contents + "/romfs/tex/a.bin"));
    }

    {
        // #15: a zip named in Korean, copied by hand, turns on and off with its state files under
        // a safe name; one from the library shows the name of its mark
        const std::string korean = "\xEA\xB7\xB8\xEB\x9E\x98\xED\x94\xBD"; // 그래픽
        const std::string dir = root + "/mods/0100000000010000/";
        const std::string pyk = "python3 -c \"import zipfile,sys; z=zipfile.ZipFile(sys.argv[1],'w'); "
                                "z.writestr('romfs/k/k.bin','K'); z.close(); "
                                "z=zipfile.ZipFile(sys.argv[2],'w'); z.writestr('romfs/l/l.bin','L'); z.close()\" '" +
                                dir + korean + ".zip' '" + dir + "mod-123abc.zip'";
        CHECK(std::system(pyk.c_str()) == 0);
        std::system(("mkdir -p " + state + "/0100000000010000").c_str());
        if (FILE* f = std::fopen(ModMarkPath(state, id, "mod-123abc.zip").c_str(), "w")) {
            std::fprintf(f, "library\n%s.zip\n", korean.c_str());
            std::fclose(f);
        }
        const auto all = ModPackages(root + "/mods", state, id);
        const ModPackage* k = nullptr;
        const ModPackage* l = nullptr;
        const ModPackage* h = nullptr;
        for (const auto& p : all) {
            if (p.name == korean) k = &p;
            if (p.name == "mod-123abc") l = &p;
            if (p.name == "HD") h = &p;
        }
        CHECK(k && k->title == korean);
        CHECK(l && l->title == korean); // the name in the library, not the one on the card
        CHECK(h && h->title == "HD");   // a zip of the user's own, as before
        if (k) {
            CHECK(InstallMod(*k, id, contents, state, conflict));
            const std::string safe = state + "/0100000000010000/" + SafeModName(korean) + ".txt";
            CHECK(Exists(safe) && SafeModName(korean) != korean);
            bool on = false;
            for (const auto& p : ModPackages(root + "/mods", state, id)) {
                if (p.name == korean) on = p.on;
            }
            CHECK(on);
            CHECK(RemoveMod(*k, id, contents, state));
            CHECK(!Exists(safe) && !Exists(contents + "/romfs/k/k.bin"));
        }
        CHECK(ModTitleOf(all, "mod-123abc") == korean);
        CHECK(ModTitleOf(all, "unknown") == "unknown");

        // a mod with accents turned on before #15 kept its state under its own name: it is still
        // on, its state moves to the safe name, and it turns off leaving nothing
        const std::string cafe = "Caf\xC3\xA9"; // Café
        const std::string pyc = "python3 -c \"import zipfile,sys; z=zipfile.ZipFile(sys.argv[1],'w'); "
                                "z.writestr('romfs/c/c.bin','C'); z.close()\" '" + dir + cafe + ".zip'";
        CHECK(std::system(pyc.c_str()) == 0);
        std::system(("mkdir -p " + contents + "/romfs/c && echo C > " + contents + "/romfs/c/c.bin").c_str());
        if (FILE* f = std::fopen((state + "/0100000000010000/" + cafe + ".txt").c_str(), "w")) {
            std::fprintf(f, "romfs/c/c.bin\n");
            std::fclose(f);
        }
        const ModPackage* c = nullptr;
        const auto now = ModPackages(root + "/mods", state, id);
        for (const auto& p : now) {
            if (p.name == cafe) c = &p;
        }
        CHECK(c && c->on);
        const std::string moved = state + "/0100000000010000/" + SafeModName(cafe) + ".txt";
        CHECK(Exists(moved) && !Exists(state + "/0100000000010000/" + cafe + ".txt"));
        if (c) {
            CHECK(InstallMod(*c, id, contents, state, conflict)); // its own file, not a clash
            CHECK(RemoveMod(*c, id, contents, state));
            CHECK(!Exists(moved) && !Exists(contents + "/romfs/c/c.bin"));
        }

        // its state can't all move (its copies, here because a folder is in the way): none of it
        // moves, and turning it off puts back the file it went over instead of deleting it
        const std::string old = "Vie\xC3\xA9";
        const std::string gs = state + "/0100000000010000/";
        const std::string pyo = "python3 -c \"import zipfile,sys; z=zipfile.ZipFile(sys.argv[1],'w'); "
                                "z.writestr('romfs/d/d.bin','MOD'); z.close()\" '" + dir + old + ".zip'";
        CHECK(std::system(pyo.c_str()) == 0);
        std::system(("mkdir -p " + contents + "/romfs/d '" + gs + old + ".backup/romfs/d' '" + gs + SafeModName(old) + ".backup/x' && "
                     "echo MOD > " + contents + "/romfs/d/d.bin && echo ORIG > '" + gs + old + ".backup/romfs/d/d.bin' && "
                     "printf 'romfs/d/d.bin\\n' > '" + gs + old + ".txt' && printf 'romfs/d/d.bin\\t\\n' > '" + gs + old + ".over'").c_str());
        const ModPackage* o = nullptr;
        const auto pk = ModPackages(root + "/mods", state, id);
        for (const auto& p : pk) {
            if (p.name == old) o = &p;
        }
        CHECK(o && o->on && o->over_before);
        CHECK(Exists(gs + old + ".txt") && Exists(gs + old + ".over") && Exists(gs + old + ".backup/romfs/d/d.bin"));
        CHECK(!Exists(gs + SafeModName(old) + ".txt") && !Exists(gs + SafeModName(old) + ".over"));
        if (o) {
            CHECK(RemoveMod(*o, id, contents, state));
            std::string back;
            if (FILE* f = std::fopen((contents + "/romfs/d/d.bin").c_str(), "rb")) {
                char b[16] = {};
                back.assign(b, std::fread(b, 1, sizeof(b), f));
                std::fclose(f);
            }
            CHECK(back == "ORIG\n");
            CHECK(!Exists(gs + old + ".txt"));
        }
    }
    {
        // #17: a zip of the library is offered only when it is not here with its size, and never
        // over a zip of the user's own; one that came under its own name keeps it
        const std::string game = root + "/lib/0100000000010000", st = root + "/lib/.installed";
        std::system(("rm -rf " + root + "/lib && mkdir -p " + game + " " + st + "/0100000000010000 && printf 12345 > " + game +
                     "/mine.zip && printf 123 > " + game + "/lib.zip && touch " + st + "/0100000000010000/lib.zip.library && printf 1 > '" +
                     game + "/Caf\xC3\xA9.zip'").c_str());
        CHECK(LibraryZipWanted(game, st, id, "new.zip", 10));       // not here
        CHECK(!LibraryZipWanted(game, st, id, "mine.zip", 5));      // here with its size: listed while it came down
        CHECK(!LibraryZipWanted(game, st, id, "mine.zip", 0));      // size not known: here is enough
        CHECK(!LibraryZipWanted(game, st, id, "mine.zip", 9));      // another size, but the user's own
        CHECK(LibraryZipWanted(game, st, id, "lib.zip", 9));        // a newer one of the library
        CHECK(LibraryZipFile(game, "Caf\xC3\xA9.zip") == "Caf\xC3\xA9.zip");
        CHECK(LibraryZipFile(game, "\xEA\xB7\xB8.zip") == SafeModFile("\xEA\xB7\xB8.zip"));
        CHECK(LibraryZipFile(game, "plain.zip") == "plain.zip");
    }
    {
        // the build ID of cheats from the library is a file name: 16 hex digits or nothing
        CHECK(CheatBuild("0123456789abcdef") == "0123456789ABCDEF");
        CHECK(CheatBuild("../../../../XXXX").empty());
        CHECK(CheatBuild("0123456789ABCDEG").empty());
        CHECK(CheatBuild("0123456789ABCDEF0").empty());
        CHECK(CheatBuild("").empty());
    }
    if (failures) {
        std::printf("mods_test: %d failures\n", failures);
        return 1;
    }
    std::printf("mods_test: ok\n");
    return 0;
}
