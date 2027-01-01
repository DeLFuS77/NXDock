// Tests of the catalog NXDock reads from the app, run on the computer: tools/test.sh
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "../source/catalog.hpp"

using namespace nxdock;

static int failures = 0;

static void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        failures++;
    }
}

int main() {
    // as /install/catalog gives it
    const std::string json = R"({"app":{"app":"switch-library-manager-web","id":"ab","name":"Switch Library Manager","version":"2.0.3","port":3000,"enabled":true},
      "games":[
        {"key":"0100000000010","name":"Game","titleId":"0100000000010000","cover":"/install/cover/c.jpg","files":[
          {"id":"f1","kind":"game","titleId":"0100000000010000","version":0,"size":1000,"format":"nsp","name":"Game [0100000000010000][v0].nsp","requiredSystem":251658240,"url":"/install/f/f1/Game%20%5B0100000000010000%5D%5Bv0%5D.nsp"},
          {"id":"f2","kind":"update","titleId":"0100000000010800","version":131072,"size":300,"format":"nsz","name":"u2.nsz","url":"/install/f/f2/u2.nsz"},
          {"id":"f3","kind":"update","titleId":"0100000000010800","version":65536,"size":200,"format":"nsp","name":"u1.nsp","url":"/install/f/f3/u1.nsp"},
          {"id":"f4","kind":"dlc","titleId":"0100000000011001","version":0,"size":50,"format":"nsp","name":"d.nsp","dlcName":"Extra","url":"/install/f/f4/d.nsp"}]},
        {"key":"0100000000020","name":"Only an update","files":[
          {"id":"f5","kind":"update","titleId":"0100000000020800","version":65536,"size":10,"format":"nsp","name":"o.nsp","url":"/install/f/f5/o.nsp"}]},
        {"key":"x","name":"No files","files":[]}
      ]})";
    std::vector<Game> games;
    Expect(ParseCatalog(json, games), "it reads");
    Expect(games.size() == 2, "a game without files is left out");
    const Game& g = games[0];
    Expect(g.name == "Game" && g.title_id == 0x0100000000010000ull && g.cover == "/install/cover/c.jpg", "the game");
    Expect(g.files.size() == 4, "its files");
    Expect(g.Base() && g.Base()->required_system == 251658240u, "the base and its firmware");
    Expect(g.NewestUpdate() && g.NewestUpdate()->version == 131072u, "the newest update");
    Expect(g.Dlc().size() == 1 && g.Dlc()[0]->dlc_name == "Extra" && g.Dlc()[0]->title_id == 0x0100000000011001ull, "the DLC");
    Expect(g.SizeOfAll() == 1000 + 300 + 50, "the size of all: the base, the newest update, the DLC");

    // what the console has changes what is offered
    Game installed = g;
    Expect(!installed.UpdateAvailable() && !installed.MissingDlc(), "nothing to offer when not installed");
    installed.installed.base = true;
    installed.installed.patch = 65536;
    Expect(installed.UpdateAvailable(), "a newer update than the one installed");
    Expect(installed.MissingDlc(), "a DLC not installed");
    installed.installed.patch = 131072;
    installed.installed.dlc.insert(0x0100000000011001ull);
    Expect(!installed.UpdateAvailable() && !installed.MissingDlc(), "up to date");

    // what is marked to install of a game (its page, and several games at once)
    using Picks = std::vector<char>;
    Expect(PicksOf(g, 0) == Picks({1, 1, 0, 1}), "a game not installed: the game, its newest update, its DLC");
    Expect(PicksOf(g, 1) == Picks({1, 0, 0, 0}) && PicksOf(g, 2) == Picks({1, 1, 0, 0}), "only the game, or the game and its update");
    Expect(PicksOf(installed, 0) == Picks({0, 0, 0, 0}), "nothing of a game up to date");
    installed.installed.patch = 65536;
    Expect(PicksOf(installed, 0) == Picks({0, 1, 0, 0}), "only the newer update");
    installed.installed.dlc.clear();
    Expect(PicksOf(installed, 0) == Picks({0, 1, 0, 1}), "and the DLC it lacks");

    // a game merged with its update is installed at the version of it, with no update apart: that
    // update is not offered again, a newer one is (NXDock #25)
    Game merged = g;
    merged.installed.base = true;
    merged.installed.version = 131072;
    merged.installed.dlc.insert(0x0100000000011001ull);
    Expect(merged.installed.Version() == 131072 && !merged.UpdateAvailable(), "the update merged into the game is not missing");
    Expect(PicksOf(merged, 0) == Picks({0, 0, 0, 0}), "nor marked to install");
    merged.installed.version = 65536;
    Expect(merged.UpdateAvailable() && PicksOf(merged, 0) == Picks({0, 1, 0, 0}), "a newer one than the merged one is");
    merged.installed.patch = 131072;
    Expect(merged.installed.Version() == 131072 && !merged.UpdateAvailable(), "the newer one over a merged game");
    // the game of the library holds the update: with it goes no other, unless it is newer
    Game holds = g;
    holds.files[0].version = 131072;
    Expect(PicksOf(holds, 0) == Picks({1, 0, 0, 1}) && PicksOf(holds, 2) == Picks({1, 0, 0, 0}), "a file of the game with its update inside goes alone");
    Expect(holds.SizeOfAll() == 1000 + 50, "and its size counts no other update");
    holds.files[0].version = 65536;
    Expect(PicksOf(holds, 2) == Picks({1, 1, 0, 0}) && holds.SizeOfAll() == 1000 + 300 + 50, "a newer update goes with it");

    // a game known only by its update belongs to its application
    Expect(games[1].title_id == 0x0100000000020000ull, "the application of an update");

    // a game the app sends without a name (only its update, not in titledb): named from its file,
    // not a "?" on its cover
    std::vector<Game> unnamed;
    Expect(ParseCatalog(R"({"games":[
        {"key":"a","name":"","files":[{"id":"u","kind":"update","titleId":"0100000000030800","version":65536,"format":"nsp",
          "name":"Some Game [0100000000030800][v65536].nsp","url":"/install/f/u/x.nsp"}]},
        {"key":"b","files":[{"id":"d","kind":"dlc","titleId":"0100000000041001","format":"nsz",
          "name":"[0100000000041001][v0].nsz","dlcName":"Some Game - Extra","url":"/install/f/d/y.nsz"}]},
        {"key":"c","name":"  ","files":[{"id":"e","kind":"update","titleId":"0100000000050800","format":"nsp",
          "name":"[0100000000050800][v0].nsp","url":"/install/f/e/z.nsp"}]}]})", unnamed), "games without a name");
    Expect(unnamed.size() == 3 && unnamed[0].name == "Some Game", "named from the file of its update");
    Expect(unnamed.size() == 3 && unnamed[1].name == "Some Game - Extra", "named from its DLC");
    Expect(unnamed.size() == 3 && unnamed[2].name == "0100000000050000", "with nothing else, its title ID");

    // #16: the names in the language asked come later when the app says "language": ""
    std::vector<Game> lang;
    bool later = true;
    Expect(ParseCatalog(R"({"games":[],"language":"ko"})", lang, &later) && !later, "names in the language asked");
    Expect(ParseCatalog(R"({"games":[],"language":""})", lang, &later) && later, "names later");
    Expect(ParseCatalog(R"({"games":[]})", lang, &later) && !later, "an older app says nothing");

    std::string mac = "x";
    Expect(ParseCatalog(R"({"games":[],"wake":"a4:bb:6d:01:2f:ee"})", lang, nullptr, &mac) && mac == "a4:bb:6d:01:2f:ee", "the MAC address to wake the computer");
    Expect(ParseCatalog(R"({"games":[]})", lang, nullptr, &mac) && mac.empty(), "an app that tells none");
    Expect(ParseCatalog(R"({"games":[],"wake":"nonsense"})", lang, nullptr, &mac) && mac.empty(), "something that is not one");
    Expect(!ParseCatalog("not json", games), "not JSON");
    Expect(!ParseCatalog(R"({"games":3})", games), "no list of games");

    // what the web sends (/install/push/wait)
    std::vector<PushItem> pushed;
    Expect(ParsePush(R"({"items":[
        {"id":"p1","fileId":"f1","url":"/install/f/f1/Game.nsz","game":"Game","titleId":"0100000000010000","kind":"game","version":0,"size":123,"format":"nsz","name":"Game.nsz","from":"ana"},
        {"id":"p2","fileId":"f2","url":"http://elsewhere/x.nsp","game":"Game","kind":"update"},
        {"id":"p3","fileId":"f3","url":"//elsewhere/x.nsp","game":"Game","kind":"update"}]})", pushed), "push: it reads");
    Expect(pushed.size() == 1 && pushed[0].id == "p1" && pushed[0].from == "ana" && pushed[0].size == 123 &&
               pushed[0].title_id == 0x0100000000010000ull && pushed[0].url == "/install/f/f1/Game.nsz",
           "push: a file of the app only, never another address");
    Expect(pushed.size() == 1 && pushed[0].action == "install" && !pushed[0].Remove(), "push: an install when no action is said");
    pushed.clear();
    Expect(ParsePush(R"({"items":[{"id":"v1","action":"verify-all"},{"id":"v2","action":"verify-stop"},{"id":"v3","action":"explode"}]})", pushed) &&
               pushed.size() == 2 && pushed[0].action == "verify-all" && pushed[1].action == "verify-stop" && pushed[1].id == "v2",
           "push: checking every game, and stopping it");
    Expect(!ParsePush("nope", pushed) && !ParsePush(R"({"items":1})", pushed), "push: not an answer");

    // asked for from the parental controls and accepted in the library
    Expect(ParsePush(R"({"items":[{"id":"a1","fileId":"f1","url":"/install/f/f1/Game.nsp","kind":"game","asked":true},
        {"id":"a2","fileId":"f2","url":"/install/f/f2/Game.nsp","kind":"game"}]})", pushed) &&
               pushed.size() == 2 && pushed[0].asked && !pushed[1].asked, "push: one that was asked for is marked");

    // a game the library asks to remove (2bA): its application, never without an id or a title
    Expect(ParsePush(R"({"items":[
        {"id":"r1","action":"remove","titleId":"0100000000010000","game":"Game One","from":"ana"},
        {"id":"r2","action":"remove","titleId":"0100000000020800","game":"Game Two"},
        {"id":"r3","action":"remove","titleId":"0100000000031002","game":"Game Three"},
        {"id":"r4","action":"remove","game":"No title"},
        {"action":"remove","titleId":"0100000000040000"},
        {"id":"r5","action":"eject","titleId":"0100000000050000","url":"/install/f/f5/x.nsp"},
        {"id":"p6","action":"install","fileId":"f6","url":"/install/f/f6/Game.nsp","game":"Game","kind":"game"}]})", pushed),
           "push remove: it reads");
    Expect(pushed.size() == 4, "push remove: one without an id or a title, or of an action not known, is left out");
    Expect(pushed.size() == 4 && pushed[0].Remove() && pushed[0].id == "r1" && pushed[0].title_id == 0x0100000000010000ull &&
               pushed[0].game == "Game One" && pushed[0].url.empty(),
           "push remove: the game, without a file");
    Expect(pushed.size() == 4 && pushed[1].title_id == 0x0100000000020000ull, "push remove: an update names its game");
    Expect(pushed.size() == 4 && pushed[2].title_id == 0x0100000000030000ull, "push remove: a DLC names its game");
    Expect(pushed.size() == 4 && !pushed[3].Remove() && pushed[3].id == "p6", "push remove: an install said as such stays one");

    // what the console answers (/install/push/answer)
    Expect(PushAnswerJson("p1", true) == R"({"id":"p1","accepted":true})", "answer: an install");
    Expect(PushAnswerJson("r1", false) == R"({"id":"r1","accepted":false})", "answer: kept");
    Expect(PushAnswerJson("r1", true, "removed") == R"({"id":"r1","accepted":true,"result":"removed"})", "answer: removed");
    Expect(PushAnswerJson("r2", true, "failed") == R"({"id":"r2","accepted":true,"result":"failed"})", "answer: failed");
    Expect(PushAnswerJson("r3", false, "missing") == R"({"id":"r3","accepted":false,"result":"missing"})", "answer: not there");
    Expect(PushAnswerJson("a\"b", true) == R"({"id":"a\"b","accepted":true})", "answer: the id escaped");

    // the inventory, only sent when the user says yes
    const std::string inv = InventoryJson({{0x0100000000010000ull, 0x80, 0, false}, {0x0100000000010800ull, 0x81, 65536, true}});
    Expect(inv == R"({"items":[{"titleId":"0100000000010000","type":"game","version":0,"storage":"sd"},{"titleId":"0100000000010800","type":"update","version":65536,"storage":"nand"}]})",
           "inventory: the JSON of the app");
    Expect(InventoryJson({}) == R"({"items":[]})", "inventory: empty");

    // with the console and the play time: "items" stays as it was, the rest after it
    ConsoleFacts facts;
    facts.firmware = "19.0.1";
    facts.atmosphere = "1.8.0";
    facts.emummc = 1;
    facts.sd_free = 123;
    facts.sd_total = 456;
    facts.nand_free = 789;
    facts.nand_total = 1011;
    facts.sigpatches = "sys-patch";
    facts.mem_used = 5; // only for a report
    const std::vector<PlayEntry> play = {{0x0100000000010000ull, 2040, 57, 1763400000}, {0x0100000000020000ull, -1, -1, 0}};
    Expect(InventoryJson({{0x0100000000010000ull, 0x80, 0, false}}, &facts, &play) ==
               R"({"items":[{"titleId":"0100000000010000","type":"game","version":0,"storage":"sd"}],)"
               R"("console":{"firmware":"19.0.1","atmosphere":"1.8.0","emummc":true,"sdFree":123,"sdTotal":456,"nandFree":789,"nandTotal":1011,"sigpatches":"sys-patch"},)"
               R"("play":[{"titleId":"0100000000010000","minutes":2040,"launches":57,"lastPlayed":1763400000},)"
               R"({"titleId":"0100000000020000","minutes":0,"launches":0,"lastPlayed":0}]})",
           "inventory: the console and the play time, unknowns as 0");
    // unknown facts: no Atmosphère, emuMMC not known, sizes not read; text escaped
    ConsoleFacts unknown;
    unknown.firmware = "19.0.1 \"x\"\\\n";
    const std::vector<PlayEntry> none;
    Expect(InventoryJson({}, &unknown, &none) ==
               R"({"items":[],"console":{"firmware":"19.0.1 \"x\"\\\n","atmosphere":"","emummc":false,"sdFree":0,"sdTotal":0,"nandFree":0,"nandTotal":0,"sigpatches":""},"play":[]})",
           "inventory: unknown facts and escaped text");
    Expect(InventoryJson({}, nullptr, &none) == R"({"items":[],"play":[]})", "inventory: play without the console");

    // a list the system gives by pages: all of it, whatever its length (a game with many DLC, #25)
    for (const int total : {0, 1, 31, 32, 33, 64, 100}) {
        std::vector<int> got;
        int asked = 0, page[32];
        EachOfPages(
            page,
            [&](int from, int* to, int room, int* given) {
                asked++;
                *given = std::max(0, std::min(room, total - from));
                for (int i = 0; i < *given; i++) to[i] = from + i;
                return true;
            },
            [&](int entry) { got.push_back(entry); });
        bool right = int(got.size()) == total;
        for (int i = 0; right && i < total; i++) right = got[size_t(i)] == i;
        Expect(right && asked == total / 32 + 1, ("pages: a list of " + std::to_string(total)).c_str());
    }
    {
        // a page that fails: what came before it stays
        int got = 0, page[32];
        EachOfPages(
            page, [](int from, int*, int room, int* given) { return *given = room, from == 0; }, [&](int) { got++; });
        Expect(got == 32, "pages: a failure keeps what was read");
    }

    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
