// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "config.hpp"
#include "discovery.hpp"

namespace nxdock {

// The link with the library app, so nobody types an address or a key:
//  - remembered: at start NXDock checks the app it was paired with, and finds it again by its id
//    if its address changed;
//  - the first time: it looks for the app on the network, picks it when there is only one, asks
//    to be paired and shows the code; once the code is accepted in the app, the key comes by
//    itself and is kept on the SD card when "Remember" is on;
//  - over the USB cable, the same once a computer whose app answers is at the other end.
// The work runs on its own thread; the interface reads a snapshot every frame.
class Link {
public:
    enum class State {
        Idle,
        Off,          // paired, and put down by the user, or not asked for when NXDock opened
        Reconnecting, // checking the app it was paired with
        Plug,         // over the USB cable: waiting for a computer whose app answers
        Searching,    // asking the network
        Choose,       // several apps found, or none: the user picks or types an address
        Asking,       // asking the chosen app to be paired
        Waiting,      // the code is shown, waiting for Accept in the app
        Connected,
        Refused,      // refused in the app
        Expired,      // nobody accepted in time
        Offline,      // paired, but the app does not answer now
        Failed,
    };

    struct View {
        State state = State::Idle;
        float progress = 0;
        std::vector<Library> found;
        int chosen = -1;
        std::string code;     // as shown: ABCD-EFGH
        int seconds_left = 0; // until the code runs out
        std::string url, name, app_name;
        bool cable = false;   // the one chosen, or in use, goes over the USB cable
        bool remember = true;
        bool enabled = true; // the app installs over the network now
        std::string error;
    };

    ~Link();
    // Starts with what the SD card holds: reconnects when paired, unless the user connects by hand
    // (`connect` off), else looks for the app.
    void Start(const Config& config, bool connect = true);
    // Puts the library down, the one of the cable or the one of the network: it stays paired, and
    // nothing is asked of it until Connect.
    void Pause(bool cable);
    void Connect();
    void Search();
    // The library on the USB cable (cable_service.hpp): the one it was paired with, or a new one.
    void UseCable();
    // Back to the network from it: the one it was paired with there, or a search.
    void UseNetwork();
    // The cable is back with its library in use: whether it is still the same one. Connected
    // meanwhile, and after it unless another computer is at the other end.
    void CableBack();
    // The app it is paired with, asked again where it was (after waking its computer).
    void Reconnect();
    void Choose(int index);
    // An address typed by hand (an app outside home, or behind a proxy).
    void UseAddress(const std::string& url);
    // An address and a key typed by hand, as before pairing existed.
    void UseKey(const std::string& url, const std::string& key);
    void Forget();
    void SetRemember(bool remember);
    void Stop();

    View Snapshot();
    // Only the state, without copying the rest of the view (asked every frame).
    State CurrentState();
    bool OverCable() const { return m_cable; }
    Config CurrentConfig();
    void SaveTheme(bool light);
    // The MAC address the app tells in its catalog, kept with the link it belongs to (wake.hpp).
    void SaveWake(const std::string& mac);

private:
    void Run(void (Link::*job)());
    void JobReconnect();
    void JobSearch();
    void JobPair();
    // the app the console was paired with, at a new address the user picked (M13)
    void JobMoved();
    // With https: keeps the key of the app the first time (see tls_pin.hpp).
    void TakePin(const std::string& url);
    void JobAddress();
    void JobCable();
    // pairs with m_target; false when the USB cable was pulled before there was a code
    bool Pair();
    // m_mutex held: which way the link goes, with the one it was paired with that way
    void GoOver(bool cable);
    // m_mutex held: whether the link in use is the one on the SD card for its way, and keeping it
    // there; the one of the other way stays as it was
    bool Remembered() const;
    void Keep();
    void Set(State state);
    void Fail(State state, const std::string& error);
    bool CheckKey(const std::string& url, const std::string& key, bool& enabled, std::string& error, long* status = nullptr);

    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_cable{false}; // m_view.cable, asked every frame
    bool m_quiet = false;             // JobCable: the library is in use, nothing is said while it looks
    std::mutex m_mutex;
    View m_view;
    Config m_config;      // what is on the SD card
    Config m_session;     // the link in use (also when not remembered)
    Library m_target;     // the app being paired
    Library m_moved;      // the app paired with, found at a new address: the key goes only once it is picked
    std::string m_typed;  // an address typed by hand
};

} // namespace nxdock
