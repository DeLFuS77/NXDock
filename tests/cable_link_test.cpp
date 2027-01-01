// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The library over the USB cable, from the port to the pairing: a console that waits for a computer,
// pairs with it, loses the cable and has it back, meets the computer of another library, lends the
// port, and goes back to the library of the network with the pairing of each one kept. And the
// library put down by its user, who connects to it again by hand.
#include "cable_pretend.hpp"
#include "cable_http.hpp"
#include "cable_service.hpp"
#include "config.hpp"
#include "http.hpp"
#include "link.hpp"

#include <curl/curl.h>
#include <filesystem>
#include <memory>

using namespace nxdock;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using State = Link::State;

extern "C" void log_write(const char*, ...) {}

// the network, without any library
namespace nxdock {
std::vector<Library> Discover(const std::atomic<bool>&, const std::function<void(float)>&) { return {}; }
bool ReadHello(const std::string& body, const std::string& url, Library& out) {
    out = {http::JsonString(body, "id"), http::JsonString(body, "name"), "1", url, true};
    return !out.id.empty();
}
}

// A library app: it gives a key once its user accepts the console.
struct App {
    std::string id, key;
    std::atomic<bool> accepts = false, knows_key = true;
    std::atomic<int> pairings = 0, keys_seen = 0, requests = 0;
    std::atomic<bool> silent = false; // it takes what is asked and never answers

    std::string Answer(const std::string& head) {
        const auto is = [&](const char* path) { return head.find(std::string(" ") + path + " ") != std::string::npos; };
        const auto say = [](const char* status, const std::string& b) {
            return std::string("HTTP/1.1 ") + status + "\r\nContent-Length: " + std::to_string(b.size()) + "\r\n\r\n" + b;
        };
        requests++;
        if (silent) return "";
        if (head.find("Authorization:") != std::string::npos) keys_seen++;
        if (is("/install/hello")) return say("200 OK", "{\"id\":\"" + id + "\",\"name\":\"Library " + id + "\"}");
        if (is("/install/speedtest?size=1")) return knows_key && keys_seen ? say("200 OK", "x") : say("401 Unauthorized", "");
        if (is("/install/pair")) return pairings++, say("201 Created", "{\"id\":\"p\",\"code\":\"AB12-CD34\",\"expires\":600}");
        if (is("/install/pair/p")) return accepts ? say("200 OK", "{\"key\":\"" + key + "\",\"name\":\"Console\"}") : say("202 Accepted", "");
        return ""; // it never does
    }
};

// The port of the console, and what is at its other end.
struct TestPlug final : Plug {
    struct End {
        Cable cable;
        Computer computer{cable};
        Web web;
        explicit End(App& app) : web{computer, [&app](const std::string& head, const std::string&) { return app.Answer(head); }} {}
    };
    std::mutex mutex;
    std::vector<std::unique_ptr<End>> ends; // the last one is in use
    App* app = nullptr;
    std::atomic<bool> quit = false, made = false, taken = false;

    ~TestPlug() override { CHECK(!made); }
    bool Start() override {
        if (taken) return false;
        CHECK(!made);
        quit = false;
        return made = true;
    }
    void End() override { made = false; }
    bool WaitOpen() override {
        for (; !quit; std::this_thread::sleep_for(5ms)) {
            std::lock_guard lock(mutex);
            if (!app) continue;
            ends.push_back(std::make_unique<struct End>(*app));
            ends.back()->computer.Start();
            return true;
        }
        return false;
    }
    void Quit() override {
        quit = true;
        Cut();
    }
    bool Plugged() const override { return made && app; }
    void Cut() {
        std::lock_guard lock(mutex);
        if (!ends.empty()) ends.back()->cable.Stop();
    }
    void In(App& a) {
        std::lock_guard lock(mutex);
        app = &a;
    }
    void Out() {
        {
            std::lock_guard lock(mutex);
            app = nullptr;
        }
        Cut();
    }
    Cable& Now() {
        std::lock_guard lock(mutex);
        return ends.back()->cable;
    }
    bool Read(void* buf, size_t size, size_t* got) override { return !quit && Now().Read(buf, size, got); }
    bool Write(const void* buf, size_t size) override { return !quit && Now().Write(buf, size); }
    void Stop() override { Now().Stop(); }
};

static bool Until(const std::function<bool()>& yes, std::chrono::milliseconds most = 9s) {
    for (const auto end = Clock::now() + most; Clock::now() < end; std::this_thread::sleep_for(5ms)) {
        if (yes()) return true;
    }
    return yes();
}

static std::chrono::milliseconds Took(const std::function<void()>& what) {
    const auto at = Clock::now();
    what();
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - at);
}

int main(int, char** argv) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    // the SD card
    const std::filesystem::path card = std::filesystem::path(argv[1]) / "cable-link-test";
    std::filesystem::remove_all(card);
    std::filesystem::create_directories(card / "sdmc:/config/NXDock");
    std::filesystem::current_path(card);

    // two links in the file, and the one in use
    Config two;
    two.url = "http://127.0.0.1:1"; // nobody there
    two.key = "NET";
    two.id = "net";
    two.name = "Of the network";
    two.wake = "00:11:22:33:44:55";
    CHECK(two.Save());
    Config read = Config::Load();
    CHECK(read.url == two.url && read.key == "NET" && read.wake == two.wake && !read.other.Linked());
    read.Prefer(false);
    CHECK(read.key == "NET");
    read.Prefer(true);
    CHECK(!read.Linked() && read.other.key == "NET");
    read.Prefer(true);
    CHECK(!read.Linked());
    read.Prefer(false);
    CHECK(read.key == "NET" && !read.other.Linked());

    App home{.id = "home", .key = "K1"}, work{.id = "work", .key = "K2"};
    TestPlug plug;
    {
        Service service(plug);
        CHECK(service.Now() == Line::Off);
        service.Stop(); // nothing to stop
        Link link;
        const auto state = [&](State s) { return Until([&] { return link.CurrentState() == s; }); };
        link.Start(Config::Load());
        CHECK(!link.OverCable() && state(State::Offline));

        // the cable is chosen: it waits for a computer, shows the code and is accepted
        service.Start();
        link.UseCable();
        CHECK(link.OverCable() && link.CurrentState() == State::Plug && service.Now() == Line::Loose);
        std::this_thread::sleep_for(300ms);
        CHECK(link.CurrentState() == State::Plug);
        plug.In(home);
        CHECK(state(State::Waiting) && service.Now() == Line::Ready);
        CHECK(link.Snapshot().code == "AB12-CD34" && link.Snapshot().cable);
        // pulled while it waits to be accepted: the same code when it is back
        plug.Out();
        CHECK(Until([&] { return service.Now() == Line::Loose; }));
        plug.In(home);
        CHECK(Until([&] { return service.Now() == Line::Ready; }) && link.CurrentState() == State::Waiting);
        home.accepts = true;
        CHECK(state(State::Connected) && home.pairings == 1);
        CHECK(link.CurrentConfig().url == "http://cable" && link.CurrentConfig().key == "K1");
        read = Config::Load();
        CHECK(read.url == "http://cable" && read.key == "K1" && read.id == "home" && read.wake.empty());
        CHECK(read.other.url == two.url && read.other.key == "NET" && read.other.name == two.name && read.other.wake == two.wake);

        // a request nobody answers, and the cable is pulled: it ends at once
        http::Response answer{};
        std::thread asks([&] { answer = http::Get("http://cable/never", "K1", 20000); });
        std::this_thread::sleep_for(200ms);
        plug.Out();
        CHECK(Took([&] { asks.join(); }) < 1s && answer.status == 0);
        CHECK(Until([&] { return service.Now() == Line::Loose; }) && link.CurrentState() == State::Connected);
        // back: it is the same library, which is never left
        const int seen = home.keys_seen;
        plug.In(home);
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
        link.CableBack();
        CHECK(!Until([&] { return link.CurrentState() != State::Connected; }, 700ms));
        CHECK(home.keys_seen > seen && home.pairings == 1);

        // the port is lent, with a request in flight, and is had back
        std::thread waits([&] { answer = http::Get("http://cable/never", "K1", 20000); });
        std::this_thread::sleep_for(200ms);
        CHECK(Took([&] { service.Stop(); }) < 1s);
        CHECK(!plug.made && service.Now() == Line::Off);
        waits.join();
        CHECK(Took([&] { CHECK(http::Get("http://cable/install/hello", "", 20000).status == 0); }) < 1s);
        service.Start();
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
        CHECK(http::Get("http://cable/install/hello", "", 5000).status == 200);

        // the computer of another library: it is not told the key, and asks to be accepted
        plug.Out();
        CHECK(Until([&] { return service.Now() == Line::Loose; }));
        plug.In(work);
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
        link.CableBack();
        CHECK(state(State::Waiting) && work.pairings == 1 && work.keys_seen == 0);

        // back to the network: its own library, whose pairing is kept
        link.UseNetwork();
        CHECK(!link.OverCable() && state(State::Offline) && link.CurrentConfig().key == "NET");
        link.Stop();
        service.Stop();
    }
    {
        // NXDock opened again: the library on the cable answers without a new code
        plug.Out();
        Service service(plug);
        Link link;
        service.Start();
        link.Start(Config::Load());
        CHECK(link.OverCable() && Until([&] { return link.CurrentState() == State::Reconnecting; }));
        plug.In(home);
        CHECK(Until([&] { return link.CurrentState() == State::Connected; }) && home.pairings == 1);

        // chosen by hand with the cable out: it says to plug it in at once, and goes on by itself
        plug.Out();
        CHECK(Until([&] { return service.Now() == Line::Loose; }));
        link.UseCable();
        for (int i = 0; i < 30; i++) {
            CHECK(link.CurrentState() == State::Plug);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        plug.In(home);
        CHECK(Until([&] { return link.CurrentState() == State::Connected; }) && home.pairings == 1);

        // its key was taken away there: a new code
        home.knows_key = home.accepts = false;
        link.Reconnect();
        CHECK(Until([&] { return link.CurrentState() == State::Waiting; }) && home.pairings == 2);

        // forgotten: only that one, and the one of the network is in use again
        link.Forget();
        CHECK(!link.OverCable() && link.CurrentConfig().key == "NET" && link.CurrentConfig().wake == two.wake);
        const Config kept = Config::Load();
        CHECK(kept.key == "NET" && !kept.other.Linked());
        CHECK(Until([&] { return link.CurrentState() == State::Offline; }));

        // not remembered: it lasts until NXDock is closed
        link.SetRemember(false);
        home.accepts = true;
        link.UseCable();
        CHECK(Until([&] { return link.CurrentState() == State::Connected; }) && link.CurrentConfig().key == "K1");
        CHECK(Config::Load().key == "NET" && !Config::Load().other.Linked());
        link.Stop();
    }
    {
        // NXDock opened without connecting: nothing is asked until the button
        home.knows_key = home.accepts = true;
        plug.Out();
        Service service(plug);
        Link link;
        const auto state = [&](State s) { return Until([&] { return link.CurrentState() == s; }); };
        const auto quiet = [&] {
            const int asked = home.requests;
            std::this_thread::sleep_for(300ms);
            return link.CurrentState() == State::Off && home.requests == asked;
        };
        Config cable;
        cable.url = "http://cable";
        cable.key = "K1";
        cable.id = "home";
        cable.other = two;
        CHECK(cable.Save());
        service.Start();
        plug.In(home);
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
        link.Start(Config::Load(), false);
        CHECK(link.CurrentState() == State::Off && link.OverCable() && link.Snapshot().app_name.empty() && quiet());
        link.Connect();
        CHECK(state(State::Connected) && link.Snapshot().app_name == "Library home");
        // its name is kept, to say which one it is before it is connected
        CHECK(Config::Load().app == "Library home" && Config::Load().other.app.empty());
        {
            Link later;
            later.Start(Config::Load(), false);
            CHECK(later.CurrentState() == State::Off && later.Snapshot().app_name == "Library home");
        }
        // put down: it stays paired, and the cable plugged in again does not wake it
        const int pairings = home.pairings;
        link.Pause(link.OverCable());
        CHECK(link.CurrentState() == State::Off && link.CurrentConfig().key == "K1" && Config::Load().key == "K1");
        link.CableBack();
        CHECK(quiet());
        // one that does not answer is let go at once, and it is connected to again afterwards
        home.silent = true;
        link.Connect();
        CHECK(link.CurrentState() == State::Reconnecting);
        std::this_thread::sleep_for(300ms);
        CHECK(Took([&] { link.Pause(true); }) < 1500ms && link.CurrentState() == State::Off);
        home.silent = false;
        link.Connect();
        CHECK(state(State::Connected) && home.pairings == pairings);
        // another one is looked for, and back to the one that was put down
        link.Pause(true);
        link.Search();
        CHECK(!link.OverCable());
        link.Pause(true);
        CHECK(link.OverCable() && link.CurrentConfig().key == "K1" && link.Snapshot().app_name == "Library home" && quiet());
        link.Stop();
        // none yet: there is nothing to put down, and it looks for one
        Link none;
        none.Start(Config{}, false);
        CHECK(none.CurrentState() != State::Off);
        none.Stop();
        service.Stop();
        plug.Out();
        plug.In(home);
    }
    {
        // something else has the port
        plug.taken = true;
        Service service(plug);
        service.Start();
        CHECK(Until([&] { return service.Now() == Line::Failed; }));
        service.Stop();
        plug.taken = false;
        service.Start();
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
        // started and stopped at once, many times
        for (int i = 0; i < 50; i++) {
            service.Stop();
            service.Start();
        }
        CHECK(Until([&] { return service.Now() == Line::Ready; }));
    }
    CHECK(!plug.made);
    if (failures == 0) std::printf("cable link: ok\n");
    return failures ? 1 : 0;
}
