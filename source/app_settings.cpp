// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Settings: its rows, the help of the row in focus, the speed test, Wi-Fi and pairing with the library app.
#include "app_shared.hpp"
#include "brand.hpp"
#include "dump_name.hpp"

namespace nxdock {

using namespace appui;

namespace {

// the first row of each group
constexpr int kGroupStarts[] = {kRowLibrary, kRowDest, kRowSaveCopy, kRowFinish, kRowLanguage, kRowChild, kRowWizard, kRowSelfUpdate, kRowHome, kRowAddress};

// where the code and the license of NXDock are, for the QR of Code and license
constexpr const char* kCodeUrl = "https://github.com/DeLFuS77/NXDock";

constexpr int kGroups = int(std::size(kGroupStarts));

// The group a row is in.
int GroupOf(int row) {
    int group = 0;
    while (group + 1 < kGroups && kGroupStarts[group + 1] <= row) group++;
    return group;
}

// The picture of a group on the rail, 22 px, in one or two strokes: books, a tray with an arrow, a
// floppy, a bell, a half circle, a question, the dock, a house and a pencil.
void GroupIcon(NVGcontext* vg, int group, float cx, float cy, NVGcolor c) {
    nvgStrokeColor(vg, c);
    nvgFillColor(vg, c);
    nvgStrokeWidth(vg, 2.2f);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg);
    const auto line = [&](float x1, float y1, float x2, float y2) {
        nvgMoveTo(vg, cx + x1, cy + y1);
        nvgLineTo(vg, cx + x2, cy + y2);
    };
    switch (group) {
        case 0: // the library
            line(-9, -9, -9, 9);
            line(-3, -9, -3, 9);
            line(3, -8, 9, 9);
            break;
        case 1: // where to install
            line(0, -10, 0, 3);
            line(-5, -2, 0, 3);
            line(5, -2, 0, 3);
            line(-9, 9, 9, 9);
            break;
        case 2: // the saves
            nvgRoundedRect(vg, cx - 9, cy - 9, 18, 18, 3);
            line(-4, -9, -4, -3);
            line(-4, -3, 4, -3);
            line(4, -3, 4, -9);
            line(-4, 4, 4, 4);
            break;
        case 3: // the notices
            nvgMoveTo(vg, cx - 8, cy + 5);
            nvgBezierTo(vg, cx - 5, cy + 1, cx - 7, cy - 9, cx, cy - 9);
            nvgBezierTo(vg, cx + 7, cy - 9, cx + 5, cy + 1, cx + 8, cy + 5);
            nvgClosePath(vg);
            line(-2, 9.5f, 2, 9.5f);
            break;
        case 4: // the look
            nvgCircle(vg, cx, cy, 9);
            nvgStroke(vg);
            nvgBeginPath(vg);
            nvgArc(vg, cx, cy, 9, NVG_PI * 0.5f, NVG_PI * 1.5f, NVG_CW);
            nvgFill(vg);
            return;
        case 5: // the parental controls
            LockIcon(vg, cx, cy, 22, c, 0);
            return;
        case 6: // the help
            ui::Text(vg, cx, cy + 1, 24, c, "?", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            return;
        case 7: // NXDock
            nvgRoundedRect(vg, cx - 10, cy - 1, 20, 10, 3);
            nvgRoundedRect(vg, cx - 4.5f, cy - 10, 9, 9, 2);
            break;
        case 8: // the HOME menu
            nvgMoveTo(vg, cx - 10, cy - 1);
            nvgLineTo(vg, cx, cy - 10);
            nvgLineTo(vg, cx + 10, cy - 1);
            nvgMoveTo(vg, cx - 7, cy - 3);
            nvgLineTo(vg, cx - 7, cy + 9);
            nvgLineTo(vg, cx + 7, cy + 9);
            nvgLineTo(vg, cx + 7, cy - 3);
            break;
        default: // written by hand
            nvgMoveTo(vg, cx - 9, cy + 9);
            nvgLineTo(vg, cx - 7, cy + 3);
            nvgLineTo(vg, cx + 5, cy - 9);
            nvgLineTo(vg, cx + 9, cy - 5);
            nvgLineTo(vg, cx - 3, cy + 7);
            nvgClosePath(vg);
            break;
    }
    nvgStroke(vg);
}

// What a row of Settings does, for the panel on the right while it is in focus (S2 A of 14/11);
// nullptr for the rows of the network, which keep the speed test there, and for Style, its cards.
const char* SettingHelp(int row) {
    const Tools& tt = TrT();
    switch (row) {
        case kRowCable: return TrM().cb_go_sub;
        case kRowConnect: return TrM().of_row_help;
        case kRowUpdates: return tt.h_updates;
        case kRowVersionsList: return tt.h_versions;
        case kRowDest: return tt.h_dest;
        case kRowPick: return tt.h_pick;
        case kRowScreen: return tt.h_screen;
        case kRowSigpatch: return TrM().sg_help;
        case kRowModified: return TrM().md_help;
        case kRowDumpName: return tt.h_dump_name;
        case kRowSaveCopy: return tt.h_save_copy;
        case kRowSaveAuto: return tt.h_save_auto;
        case kRowFinish: return tt.h_finish;
        case kRowBattery: return tt.h_battery;
        case kRowNotifyDone: return tt.h_notify;
        case kRowLanguage: return tt.h_language;
        case kRowTheme: return tt.h_theme;
        case kRowSounds: return tt.h_sounds;
        case kRowAnim: return tt.h_anim;
        case kRowFocusView: return tt.h_focus_view;
        case kRowTouchRumble: return tt.h_touch_rumble;
        case kRowChild: return tt.ch_help;
        case kRowChildPin: return tt.ch_pin_help;
        case kRowChildAsk: return tt.ch_ask_help;
        case kRowChildGames: return tt.ch_games_help;
        case kRowChildHbl: return tt.ch_hbl_help;
        case kRowChildLock: return tt.ch_lock_help;
        case kRowWizard: return tt.h_wizard;
        case kRowReport: return TrM().rp_help;
        case kRowSelfUpdate: return tt.h_self_update;
        case kRowSelfNotice: return tt.h_self_notice;
        case kRowSelfBack: return tt.h_self_back;
        case kRowHome: return tt.h_home;
        case kRowHomeRemove: return tt.h_home_remove;
        case kRowLicense: return tt.h_license;
        case kRowCredits: return tt.h_credits;
        case kRowHosts: return tt.hb_set_help;
        case kRowCrash: return tt.cr_help;
        case kRowNtp: return tt.nt_help;
        case kRowHekate: return tt.hk_help;
        default: return nullptr;
    }
}

// the levels of the notice of little battery; 0 is off
constexpr int kBatterySteps[] = {0, 10, 15, 20, 30};

std::string Clip(std::string text, size_t max) {
    if (text.size() > max) {
        text = text.substr(0, max - 1) + "…";
    }
    return text;
}

} // namespace

void App::CheckWifi() {
    if (!m_nifm || m_time - m_wifi_checked < 3) {
        return;
    }
    m_wifi_checked = m_time;
    NifmInternetConnectionType type{};
    u32 strength = 0;
    NifmInternetConnectionStatus status{};
    if (R_FAILED(nifmGetInternetConnectionStatus(&type, &strength, &status))) {
        // not connected to any network
        m_wifi = -1;
        m_wifi_ssid.clear();
        m_wifi_ip = 0;
        return;
    }
    m_wifi_cable = type == NifmInternetConnectionType_Ethernet;
    m_wifi = m_wifi_cable ? 3 : int(std::min(strength, 3u));
    m_wifi_ssid.clear();
    if (!m_wifi_cable) {
        auto profile = std::make_unique<NifmNetworkProfileData>();
        if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(profile.get()))) {
            const auto& w = profile->wireless_setting_data;
            m_wifi_ssid.assign(w.ssid, strnlen(w.ssid, std::min<size_t>(w.ssid_len, sizeof(w.ssid))));
        }
    }
    u32 ip = 0;
    m_wifi_ip = R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) ? ip : 0;
}

void App::DrawWifiCard(NVGcontext* vg) {
    const bool usb = m_link.OverCable();
    if (!m_wifi_open || (m_wifi < -1 && !usb)) {
        return;
    }
    const Theme& t = m_theme;
    const auto& m = TrM();
    const float w = 330, y = 80;
    const float x = std::clamp(m_wifi_rect.x + m_wifi_rect.w / 2 - w / 2, 16.f, float(kWidth) - 16 - w);
    struct Row {
        const char* label;
        std::string value;
    };
    if (usb) {
        // the library over the USB cable: which one, and whether it answers
        const Config c = m_link.CurrentConfig();
        const cable::Line line = m_cable.Now();
        const bool ready = line == cable::Line::Ready && m_link.CurrentState() == Link::State::Connected;
        std::string says = m_link.CurrentState() == Link::State::Off ? m.of_off : ready ? m.cb_back : line == cable::Line::Loose ? m.cb_loose : m_cable_failed ? m.usb_failed : m.cb_step_app;
        if (const char* user = CableUser()) {
            char text[300];
            std::snprintf(text, sizeof(text), m.cb_lent, user);
            says = text;
        }
        const std::string name = !c.Linked() ? std::string() : c.name.empty() ? m_link.Snapshot().app_name : c.name;
        const float top = name.empty() ? 46 : 74, h = top + BoxHeight(vg, w - 36, 15, says.c_str()) + 18;
        m_wifi_card = {x, y, w, h, 0};
        draw::Popup(vg, t, x, y, w, h, 14);
        ui::StrokeRound(vg, x + .5f, y + .5f, w - 1, h - 1, 14, t.line, 1);
        ui::UsbMark(vg, x + 30, y + 26, 26, ready ? t.work : t.muted);
        ui::Text(vg, x + 52, y + 26, 18, t.text, m.cb_name);
        if (!name.empty()) ui::Marquee(vg, x + 18, y + 56, w - 36, 15, t.text, name.c_str(), m_time);
        TextBox(vg, x + 18, y + top, w - 36, 15, t.muted, says.c_str());
        return;
    }
    std::vector<Row> rows;
    const char* words[] = {m.wf_l0, m.wf_l1, m.wf_l2, m.wf_l3};
    if (m_wifi >= 0) {
        if (!m_wifi_cable) {
            rows.push_back({m.wf_network, m_wifi_ssid.empty() ? std::string("-") : m_wifi_ssid});
            char level[96];
            std::snprintf(level, sizeof(level), m.wf_level_fmt, words[std::clamp(m_wifi, 0, 3)], m_wifi);
            rows.push_back({m.wf_coverage, level});
        }
        if (m_wifi_ip) {
            char ip[24];
            std::snprintf(ip, sizeof(ip), "%u.%u.%u.%u", m_wifi_ip & 0xFF, (m_wifi_ip >> 8) & 0xFF, (m_wifi_ip >> 16) & 0xFF,
                          m_wifi_ip >> 24);
            rows.push_back({m.wf_console, ip});
        }
        const Config c = m_link.CurrentConfig();
        if (!c.url.empty()) {
            rows.push_back({m.wf_library, LibraryPlace(c.url)});
        }
    }
    const bool weak = m_wifi == 1 && !m_wifi_cable;
    const float h = m_wifi < 0 ? 110 : 72 + 30 * float(rows.size()) + (weak ? 46 : 0);
    m_wifi_card = {x, y, w, h, 0};
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x, y + 6, w, h, 14);
    nvgFillPaint(vg, nvgBoxGradient(vg, x, y + 6, w, h, 14, 24, nvgRGBAf(0, 0, 0, 0.35f), nvgRGBAf(0, 0, 0, 0)));
    nvgFill(vg);
    ui::FillRound(vg, x, y, w, h, 14, t.panel);
    ui::StrokeRound(vg, x + .5f, y + .5f, w - 1, h - 1, 14, t.line, 1);
    const char* title = m_wifi < 0 ? m.wf_none : m_wifi_cable ? m.wf_cable : m.wf_title;
    ui::Text(vg, x + 18, y + 26, 18, t.text, title);
    if (m_wifi < 0) {
        TextBox(vg, x + 18, y + 46, w - 36, 15, t.muted, m.wf_none_hint);
        return;
    }
    float ry = y + 44;
    if (!m_wifi_cable) {
        // the coverage as a bar, in the colour of the fan
        const std::array<float, 4> pct{0.08f, 0.35f, 0.68f, 0.96f};
        const NVGcolor lit = m_wifi <= 0 ? t.muted : m_wifi == 1 ? t.warn : t.work;
        ui::FillRound(vg, x + 18, ry, w - 36, 6, 3, t.panel2);
        ui::FillRound(vg, x + 18, ry, (w - 36) * pct[size_t(std::clamp(m_wifi, 0, 3))], 6, 3, lit);
        ry += 22;
    } else {
        ry += 8;
    }
    for (const auto& r : rows) {
        ui::Text(vg, x + 18, ry + 10, 15, t.muted, r.label);
        nvgSave(vg);
        nvgScissor(vg, x + 120, ry - 4, w - 138, 28);
        ui::Text(vg, x + w - 18, ry + 10, 15, t.text, r.value.c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgRestore(vg);
        ry += 30;
    }
    if (weak) {
        TextBox(vg, x + 18, ry + 2, w - 36, 14, t.warn, m.wf_weak);
    }
}

void App::JumpSettingGroup(int group) {
    m_setting = kGroupStarts[std::clamp(group, 0, kGroups - 1)];
    m_settings_jump = true;
}

void App::StepSettingGroup(int by) {
    const int group = GroupOf(m_setting);
    // ZL inside a group goes to its start first
    if (by < 0 && m_setting != kGroupStarts[group]) JumpSettingGroup(group);
    else JumpSettingGroup(group + by);
}

void App::ActivateSetting(int row) {
    const auto& s = Tr();
    const Config current = m_link.CurrentConfig();
    switch (row) {
        case kRowTheme:
            // light, dark, as the console
            ApplyTheme(((m_ui.theme_auto ? 2 : m_theme.dark ? 1 : 0) + 1) % 3);
            break;
        case kRowStyle:
            // the next style, its wave from its card
            SetStyle((m_ui.style + 1) % kStyles, -1, -1);
            break;
        case kRowLanguage:
            // the console's, then each language NXDock speaks
            m_ui.language = (m_ui.language + 2) % (LanguageCount() + 1) - 1;
            UseLanguage(m_ui.language);
            m_ui.Save();
            break;
        case kRowSounds:
            m_ui.sounds = !m_ui.sounds;
            m_ui.Save();
            break;
        case kRowChild:
        case kRowChildPin:
        case kRowChildAsk:
        case kRowChildGames:
        case kRowChildHbl:
        case kRowChildLock:
            ActivateChildSetting(row);
            break;
        case kRowWizard:
            OpenWizard();
            break;
        case kRowReport:
            // to the library, for an issue (4A); without one paired it says how to pair
            SendReport();
            break;
        case kRowSelfUpdate:
            AskSelfUpdate();
            break;
        case kRowSelfNotice:
            m_ui.self_update_notice = !m_ui.self_update_notice;
            m_ui.Save();
            break;
        case kRowSelfBack:
            if (m_update_has_old) {
                OpenDialog(DialogKind::SelfBack);
            }
            break;
        case kRowHome:
            AskHomeShortcut(false);
            break;
        case kRowHosts:
            // blocked from here too, or the block taken away (6A of 01/12)
            if (m_hosts_blocked) {
                std::string file;
                HostsBlocked(&file);
                OpenDialog(DialogKind::HostsUnblock);
                m_dialog.text = file;
            } else {
                BlockNintendo();
            }
            break;
        case kRowDumpName: OpenDumpNames(); break;
        case kRowCrash:
            if (m_crash_count > 0) OpenCrashReports();
            break;
        case kRowNtp:
            SyncTime();
            break;
        case kRowHekate:
            if (m_hekate_ok) OpenDialog(DialogKind::Hekate);
            break;
        case kRowHomeRemove:
            AskHomeShortcut(true);
            break;
        case kRowScreen: {
            // normal, dimmed after a minute, off for a long queue (and dimmed for a short one)
            const int next = ((m_ui.screen_off_auto ? 2 : m_ui.saver ? 1 : 0) + 1) % 3;
            m_ui.saver = next >= 1;
            m_ui.screen_off_auto = next == 2;
            m_ui.Save();
            break;
        }
        case kRowDest:
            // the SD card, or asking each time; the internal memory is only ever chosen for one install
            m_ui.dest = m_ui.dest == 2 ? 0 : 2;
            m_ui.Save();
            break;
        case kRowPick:
            m_ui.pick = (m_ui.pick + 1) % 3;
            m_ui.Save();
            break;
        case kRowSigpatch:
            // the orange line of the page of a game when no sigpatches are found (5B)
            m_ui.sigpatch_notice = !m_ui.sigpatch_notice;
            m_ui.Save();
            break;
        case kRowModified:
            // a file some tool changed: warn (the default), allow without a mark, refuse (#10)
            m_prefs.modified = (m_prefs.modified + 1) % 3;
            m_prefs.Save();
            if (m_queue) m_queue->SetOptions(m_prefs.connections, m_prefs.download_test, m_prefs.modified);
            break;
        case kRowFinish:
            m_ui.finish_effect = !m_ui.finish_effect;
            m_ui.Save();
            break;
        case kRowBattery: {
            int at = 0;
            for (int k = 1; k < 5; k++) {
                if (m_ui.battery_notice && m_ui.battery_level == kBatterySteps[k]) at = k;
            }
            const int next = (at + 1) % 5;
            m_ui.battery_notice = next != 0;
            if (next) m_ui.battery_level = kBatterySteps[next];
            m_ui.Save();
            break;
        }
        case kRowUpdates:
            m_ui.check_updates = !m_ui.check_updates;
            m_ui.Save();
            break;
        case kRowVersionsList:
            m_ui.versions_list = !m_ui.versions_list;
            m_ui.Save();
            break;
        case kRowSaveCopy:
            m_ui.save_copy = !m_ui.save_copy;
            m_ui.Save();
            break;
        case kRowSaveAuto: {
            // no, every 1, 3, 7, 14 or 30 days
            static constexpr int steps[] = {0, 1, 3, 7, 14, 30};
            int at = 0;
            for (int k = 0; k < 6; k++) {
                if (m_ui.save_auto_days == steps[k]) at = k;
            }
            m_ui.save_auto_days = steps[(at + 1) % 6];
            m_ui.Save();
            break;
        }
        case kRowNotifyDone:
            m_ui.notify_done = !m_ui.notify_done;
            m_ui.Save();
            break;
        case kRowAnim:
            m_ui.anim = (m_ui.anim + 1) % 3;
            ui::SetMotion(m_ui.anim);
            m_ui.Save();
            break;
        case kRowFocusView:
            // the game in focus: a band under the covers, or a panel on the right (2A, 2B)
            m_ui.focus_view = m_ui.focus_view == 1 ? 0 : 1;
            m_ui.Save();
            GridSize(m_ui.library_size, m_ui.focus_view == 1);
            m_scroll = m_scroll_target = 0;
            KeepFocusVisible();
            break;
        case kRowTouchRumble:
            m_ui.touch_rumble = !m_ui.touch_rumble;
            m_ui.Save();
            TouchTick(); // felt at once when it is turned on
            break;
        case kRowLibrary:
            // the pairing screen, or the library when linked
            m_tab = Tab::Library;
            if (!current.Linked() && !m_link.OverCable()) {
                m_link.Search();
            }
            break;
        case kRowCable:
            // from one to the other: the library of each way is kept, so neither asks for a new code
            m_speed.Cancel();
            m_speed_kept = false;
            m_tab = Tab::Library;
            if (m_link.OverCable()) LeaveCable();
            else ChooseCable();
            break;
        case kRowConnect:
            m_ui.connect = !m_ui.connect;
            m_ui.Save();
            break;
        case kRowForget:
            if (current.Linked()) {
                // asked first: pairing again needs a new code
                OpenDialog(DialogKind::Forget);
            }
            break;
        case kRowAddress: {
            std::string url;
            if (AskText(s.address, !m_manual_url.empty() ? m_manual_url : current.url.empty() || m_link.OverCable() ? "http://" : current.url, false, url)) {
                m_manual_url = url;
            }
            break;
        }
        case kRowKey: {
            std::string key;
            const std::string url = !m_manual_url.empty() ? m_manual_url : current.url;
            if (!url.empty() && AskText(s.console_key, "", true, key)) {
                m_link.UseKey(url, key);
            }
            break;
        }
        case kRowShare:
            m_prefs.share_installed = m_prefs.share_installed == 1 ? 0 : 1;
            m_prefs.Save();
            if (m_prefs.share_installed == 0) {
                m_push->SendInventory("{\"off\":true}"); // the app forgets it
            }
            m_inventory_sent = ~0u;
            break;
        case kRowSpeed:
            if (m_speed.Running()) {
                m_speed.Cancel();
            } else if (current.Linked() && m_link.CurrentState() != Link::State::Off) {
                m_speed_kept = false;
                m_speed.Start(current.url, current.key);
            }
            break;
    }
}

void App::ActivatePairRow(int row, const Link::View& v) {
    if (row < int(v.found.size())) {
        m_link.Choose(row);
        return;
    }
    if (row == int(v.found.size())) {
        ChooseCable();
        return;
    }
    std::string url;
    if (AskText(Tr().address, "http://", false, url)) {
        m_link.UseAddress(url);
    }
}

void App::UpdatePairing(u64 down, u64 held, const Link::View& v) {
    const bool offline = NoNetwork() && v.state != Link::State::Waiting;
    if ((down & HidNpadButton_B) && offline) {
        // no network, before any library is linked: B leaves NXDock, as its hint says (#19)
        LeaveNxdock();
        return;
    }
    if ((down & HidNpadButton_A) && offline) {
        ChooseCable(); // the card of the screen without network
        return;
    }
    if (WakeForLink(v.state)) {
        // the library it is paired with does not answer: wake its computer (app_wake.cpp)
        UpdateWake(down, false);
        return;
    }
    if (LinkOff(v.state)) {
        UpdateOff(down, v); // put down, with a button to connect to it again (app_off.cpp)
        return;
    }
    if ((down & HidNpadButton_B) && m_tab == Tab::Library && !m_wizard) {
        // back to the library that was put down, or out of NXDock
        if (m_off_back) PutDownLibrary(m_off_cable);
        else LeaveNxdock();
        return;
    }
    const int rows = int(v.found.size()) + 2; // the apps found, the USB cable and "Type the address"
    if (int(v.found.size()) != m_pair_found) {
        // the rows after the apps found move with them; a focus nobody moved stays on the first
        if (m_pair_moved && m_pair_focus >= m_pair_found) m_pair_focus += int(v.found.size()) - m_pair_found;
        m_pair_found = int(v.found.size());
    }
    const u64 up = HidNpadButton_AnyUp, dn = HidNpadButton_AnyDown;
    if (Repeat(down, held, up) && m_pair_focus > 0) m_pair_focus--, m_pair_moved = true;
    if (Repeat(down, held, dn) && m_pair_focus < rows - 1) m_pair_focus++, m_pair_moved = true;
    m_pair_focus = std::clamp(m_pair_focus, 0, rows - 1);
    // the cable does not wait for the search of the network
    const bool busy = v.state == Link::State::Reconnecting || (v.state == Link::State::Searching && m_pair_focus != int(v.found.size()));
    if ((down & HidNpadButton_A) && !busy) {
        ActivatePairRow(m_pair_focus, v);
        return;
    }
    if ((down & HidNpadButton_X) && v.cable) {
        LeaveCable();
    } else if (down & HidNpadButton_X) {
        // a new code from the same app, or a new look at the network
        if (v.chosen >= 0 && v.chosen < int(v.found.size()) && v.state != Link::State::Offline) {
            m_link.Choose(v.chosen);
        } else {
            m_link.Search();
        }
    }
    if (down & HidNpadButton_Y) {
        m_link.SetRemember(!v.remember);
    }
}

void App::DrawSettings(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    const bool running = m_speed.Running();
    const Link::View link = m_link.Snapshot();
    const Config current = m_link.CurrentConfig();
    const bool linked = current.Linked(), off = link.state == Link::State::Off;
    ReadStudyFacts(); // Nintendo blocked, hekate, the crash reports (01/12)

    // the rows in their groups (the recommended option A of the visual test of 11/11)
    std::string library = s.not_linked;
    if (linked) {
        library = (current.name.empty() ? link.app_name : current.name) + " · " + (off ? std::string(m.of_off) : LibraryPlace(current.url));
    }
    const std::string address = !m_manual_url.empty() ? Clip(m_manual_url, 32) : s.not_set;
    const char* picks[] = {s.wiz_pick_missing, s.wiz_pick_base, s.wiz_pick_base_update};
    const char* screens[] = {m.st_scr_normal, m.st_scr_dim, m.st_scr_off};
    char battery[64];
    if (m_ui.battery_notice) std::snprintf(battery, sizeof(battery), m.st_battery_fmt, m_ui.battery_level);
    else std::snprintf(battery, sizeof(battery), "%s", s.no_word);
    const std::string language = m_ui.language < 0 ? std::string(s.wiz_console_lang) + " · " + LanguageName(ConsoleLanguage())
                                                   : std::string(LanguageName(m_ui.language));
    const int theme = m_ui.theme_auto ? 2 : t.dark ? 1 : 0;
    const char* themes[] = {s.light, s.dark, s.wiz_theme_auto};
    // a row of yes and no shows a switch, as the wizard does; its word stays for the panel of help
    struct Row { const char* label; std::string value; bool accent; bool toggle = false; };
    const auto yes = [&](const char* label, bool on) { return Row{label, on ? s.yes_word : s.no_word, on, true}; };
    // how often the saves are copied by themselves (9A)
    char save_auto[64];
    if (m_ui.save_auto_days > 0) std::snprintf(save_auto, sizeof(save_auto), TrT().sv_auto_fmt, m_ui.save_auto_days);
    else std::snprintf(save_auto, sizeof(save_auto), "%s", s.no_word);
    // the version, and the newer one when it was found (5A)
    const Updater::View up = m_updater ? m_updater->Snapshot() : Updater::View{};
    const bool self_newer = up.stage == Updater::Stage::Newer;
    char self_update[160];
    // a program built without NXDOCK_OFFICIAL says so after its version, in orange (brand.hpp)
    const bool unofficial = !brand::kOfficial && !self_newer;
    if (self_newer) std::snprintf(self_update, sizeof(self_update), TrT().up_have_new_fmt, NXDOCK_VERSION, up.version.c_str());
    else if (unofficial) std::snprintf(self_update, sizeof(self_update), "%s · %s", NXDOCK_VERSION, TrT().ub_version);
    else std::snprintf(self_update, sizeof(self_update), TrT().up_have_fmt, NXDOCK_VERSION);
    const Row rows[kSettingRows] = {
        {s.library, library, linked},
        yes(m.cb_row, link.cable),
        yes(m.of_row, m_ui.connect),
        {s.forget, "", false},
        yes(s.share_row, m_prefs.share_installed == 1),
        yes(m.st_updates, m_ui.check_updates),
        yes(TrT().ms_row, m_ui.versions_list),
        {s.speed_test, running ? s.cancel : s.start, linked && !off},
        {m.st_dest, m_ui.dest == 2 ? s.wiz_ask_each : s.sd_card, true},
        {m.st_pick, picks[std::clamp(m_ui.pick, 0, 2)], true},
        {m.st_screen, screens[m_ui.screen_off_auto ? 2 : m_ui.saver ? 1 : 0], m_ui.saver || m_ui.screen_off_auto},
        yes(m.sg_row, m_ui.sigpatch_notice),
        {m.md_row, m_prefs.modified == 0 ? m.md_refuse : m_prefs.modified == 2 ? m.md_allow : m.md_warn, m_prefs.modified == 1},
        {TrT().hb_set_row, m_hosts_blocked ? TrT().hb_set_on : TrT().hb_set_off, m_hosts_blocked},
        {TrT().dn_set_row, DumpNameExample(), m_ui.dump_name != kDumpNames[0]},
        yes(m.sc_row, m_ui.save_copy),
        {TrT().sv_auto_row, save_auto, m_ui.save_auto_days > 0},
        yes(m.st_finish, m_ui.finish_effect),
        {m.st_battery, battery, m_ui.battery_notice},
        yes(m.qw_notify_row, m_ui.notify_done),
        {s.wiz_language, language, true},
        {s.theme, themes[theme], true},
        {m.style_row, StyleName(m_ui.style), true},
        yes(s.sounds_row, m_ui.sounds),
        {m.anim_row, m_ui.anim == 2 ? m.anim_none : m_ui.anim == 1 ? m.anim_soft : m.anim_full, m_ui.anim != 2},
        {m.st_focus_row, m_ui.focus_view == 1 ? m.st_focus_panel : m.st_focus_band, true},
        yes(m.st_touch_rumble, m_ui.touch_rumble),
        yes(TrT().ch_row, m_child.on),
        {TrT().ch_pin_row, "", false},
        yes(TrT().ch_ask_row, m_child.ask),
        {TrT().ch_games_row, ChildGamesText(), true},
        yes(TrT().ch_hbl_row, !m_hbl.opens),
        {TrT().ch_lock_row, "", false},
        {s.wiz_row, s.wiz_repeat, true},
        {m.rp_row, "", false},
        {TrT().cr_row, CrashCountText(), m_crash_count > 0},
        {TrT().nt_row, m_ntp_result, false},
        {TrT().hk_row, m_hekate_ok ? "" : TrT().hk_none, false},
        {TrT().lic_row, "", false},
        {TrT().cd_row, "", false},
        {TrT().up_row, self_update, self_newer},
        yes(TrT().up_notice_row, m_ui.self_update_notice),
        {TrT().up_back_row, m_update_has_old ? TrT().up_back_kept : TrT().up_back_none, false},
        {m.hm_row, m_home.running_from ? m.hm_in_use : m_home.installed ? m.hm_on : s.no_word, m_home.installed},
        {m.hm_remove_row, "", false},
        {s.manual_address, address, !m_manual_url.empty()},
        {s.manual_key, linked ? s.key_saved : s.not_set, linked},
    };
    const char* groups[kGroups] = {m.st_g_library, m.st_g_install, TrT().st_g_saves, m.st_g_notices, m.st_g_look, TrT().ch_group, m.st_g_help, TrT().st_g_nxdock, m.st_g_home, m.st_g_manual};
    const float x = 104, w = 484, h = 56, gap = 8, head = 34;
    // Code and license is taller: under its name, who makes NXDock and its license
    const auto height = [&](int row) { return row == kRowLicense || row == kRowCredits ? 80.f : h; };
    // where each row goes: a title before the first of each group
    float top_of[kSettingRows];
    float at = 0;
    for (int i = 0; i < kSettingRows; i++) {
        if (std::find(std::begin(kGroupStarts), std::end(kGroupStarts), i) != std::end(kGroupStarts)) at += head;
        top_of[i] = at;
        at += height(i) + gap;
    }
    // the rows scroll when they do not fit, keeping the one in focus (and its title) in sight
    const float view_top = 88, view_bottom = 652;
    const float list_h = at + 8 + 70;
    const bool first_of_group = std::find(std::begin(kGroupStarts), std::end(kGroupStarts), m_setting) != std::end(kGroupStarts);
    const float focus_top = top_of[m_setting] - (first_of_group ? head : 0);
    float target = m_settings_scroll;
    if (focus_top - target < 0) target = focus_top;
    const float focus_h = height(m_setting);
    if (top_of[m_setting] + focus_h + 12 - target > view_bottom - view_top) target = top_of[m_setting] + focus_h + 12 - (view_bottom - view_top);
    if (m_settings_jump) target = focus_top; // a group chosen on the rail: its title on top
    m_settings_jump = false;
    if (m_setting == kSettingRows - 1) target = std::max(target, list_h - (view_bottom - view_top));
    m_settings_scroll = std::clamp(target, 0.f, std::max(0.f, list_h - (view_bottom - view_top)));
    // the groups on a rail at the left: a tap, or ZL and ZR; the light slides to the one shown
    const float rail_x = 44, rail_h = 46, rail_step = 54, rail_y = view_top + 16;
    const int group_now = GroupOf(m_setting);
    ui::FillRound(vg, rail_x, rail_y + m_glide_set_group.Step(group_now * rail_step), rail_h, rail_h, 13, t.work);
    for (int g = 0; g < kGroups; g++) {
        const float gy = rail_y + g * rail_step;
        if (g != group_now) {
            NVGcolor back = t.panel2;
            back.a *= 0.7f;
            ui::FillRound(vg, rail_x, gy, rail_h, rail_h, 13, back);
        }
        GroupIcon(vg, g, rail_x + rail_h / 2, gy + rail_h / 2, g == group_now ? t.on_work : t.muted);
        AddHit(rail_x - 6, gy - 6, rail_h + 12, rail_step, HitKind::SettingsGroup, g, 13);
    }
    nvgSave(vg);
    nvgScissor(vg, x - 12, view_top - 8, 600 - x + 12, view_bottom - view_top + 8);
    // the rows glide to where they go, and the focus glides from row to row
    const float shown = m_glide_set_scroll.Step(m_settings_scroll);
    const float y0 = view_top + 8 - shown;
    int group = 0;
    for (int i = 0; i < kSettingRows; i++) {
        const float y = y0 + top_of[i];
        if (group < kGroups && kGroupStarts[group] == i) {
            if (y > view_top - 8 && y - 26 < view_bottom) draw::Section(vg, t, x + 6, y - 13, groups[group]);
            group++;
        }
        const float rh = height(i);
        // only the rows in sight are drawn (the GPU has room for so many strokes a frame)
        if (y + rh + 12 < view_top - 8 || y - 12 > view_bottom) continue;
        const bool dim = ((i == kRowForget || i == kRowSpeed || i == kRowShare) && !linked) || (i == kRowSpeed && off) ||
                         (i == kRowHomeRemove && (!m_home.installed || m_home.running_from)) ||
                         (i == kRowHome && m_home.running_from) || (i == kRowSelfBack && !m_update_has_old) ||
                         (i == kRowReport && !linked) || (i == kRowHekate && !m_hekate_ok) || (i == kRowCrash && m_crash_count == 0) ||
                         (i > kRowChild && i <= kRowChildLock && i != kRowChildHbl && !m_child.on);
        nvgGlobalAlpha(vg, dim ? 0.45f : 1.f);
        Panel(vg, t, x, y, w, rh, ui::kRowR);
        // only the part in sight can be tapped
        const float hit_top = std::max(y, view_top - 8), hit_bottom = std::min(y + rh, view_bottom);
        if (hit_bottom > hit_top) {
            AddHit(x, hit_top, w, hit_bottom - hit_top, HitKind::SettingsRow, i, ui::kRowR);
        }
        const char* value = rows[i].value.c_str();
        float vsize = 16;
        float vw = ui::TextWidth(vg, 16, value);
        bool runs = false;
        if (vw > 260) {
            // a long value (the name and the address of the library, the version of an unofficial
            // build) is said whole: in the room its name leaves, a little smaller when even that is
            // short, and running from its start when it is longer still
            const float room = std::max(260.f, w - 44 - ui::TextWidth(vg, 18, rows[i].label) - 24);
            if (vw > room) vsize = std::max(13.f, 16 * room / vw);
            vw = ui::TextWidth(vg, vsize, value);
            runs = vw > room + 0.5f;
            vw = std::min(room, vw);
        }
        if (rows[i].toggle) vw = 52;
        nvgSave(vg);
        nvgIntersectScissor(vg, x + 16, y, w - 32 - vw - 14, rh);
        if (i == kRowReport) {
            // the report (4A): what it is for, small, under its name; a ring while it goes
            ui::Text(vg, x + 22, y + rh / 2 - 10, 18, t.text, rows[i].label);
            ui::Text(vg, x + 22, y + rh / 2 + 13, 13, t.muted, m.rp_row_sub);
        } else if (i == kRowLicense) {
            // its name, and under it who makes NXDock, its license and that it has no warranty
            ui::Text(vg, x + 22, y + 28, 18, t.text, rows[i].label);
            ui::Text(vg, x + 22, y + 54, 15, t.muted, TrT().lic_sub);
        } else if (i == kRowCredits) {
            // its name, and under it who makes NXDock and who tests it, each with the badge of
            // their initial (the creator filled, the tester ringed), as in NXPress
            ui::Text(vg, x + 22, y + 28, 18, t.text, rows[i].label);
            float cx = x + 22;
            const auto person = [&](const char* initial, const char* name, const char* role, bool filled) {
                const float r = 10, cy = y + 54;
                nvgBeginPath(vg);
                nvgCircle(vg, cx + r, cy, r);
                if (filled) {
                    nvgFillColor(vg, t.work);
                    nvgFill(vg);
                } else {
                    nvgStrokeColor(vg, t.work);
                    nvgStrokeWidth(vg, 1.5f);
                    nvgStroke(vg);
                }
                ui::Text(vg, cx + r, cy, 12, filled ? t.on_work : t.work, initial, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                cx += 2 * r + 8;
                cx = ui::Text(vg, cx, cy, 15, t.text, name) + 6; // Text gives where it ends
                cx = ui::Text(vg, cx, cy, 15, t.muted, role) + 22;
            };
            person("D", "DeLFuS77", TrT().cd_author, true);
            person("G", "gosseux", TrT().cd_tester, false);
        } else {
            // a name longer than the room its value leaves gets a little smaller, never cut
            const float room = w - 22 - 22 - vw - 16;
            const float lw = ui::TextWidth(vg, 18, rows[i].label);
            ui::Text(vg, x + 22, y + rh / 2, lw > room ? std::max(13.f, 18 * room / lw) : 18.f, i == kRowForget ? t.warn : t.text, rows[i].label);
        }
        nvgRestore(vg);
        if (i == kRowReport && m_lib_report_running) ui::Spinner(vg, x + w - 34, y + rh / 2, 9, t.work, m_time);
        nvgSave(vg);
        nvgIntersectScissor(vg, x + w - 22 - vw, y, vw, rh);
        const NVGcolor tone = i == kRowSelfUpdate && unofficial ? t.warn : rows[i].accent ? t.work : t.muted;
        if (rows[i].toggle) {
            char key[16];
            std::snprintf(key, sizeof(key), "set%d", i);
            draw::Toggle(vg, t, x + w - 22 - 52, y + rh / 2, rows[i].accent, key);
        } else if (runs) {
            ui::Marquee(vg, x + w - 22 - vw, y + rh / 2, vw, vsize, tone, value, m_time);
        } else {
            ui::Text(vg, x + w - 22, y + rh / 2, vsize, tone, value, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
        nvgRestore(vg);
        nvgGlobalAlpha(vg, 1.f);
    }
    ui::Focus(vg, t, x, y0 + m_glide_set_focus.Step(top_of[m_setting]), w, m_glide_set_h.Step(height(m_setting)), ui::kRowR, m_time);
    const float end_y = y0 + at;
    if (linked && !link.enabled) {
        TextBox(vg, x, end_y + 4, w, 15, t.warn, s.link_off_warning);
    } else if (!linked) {
        TextBox(vg, x, end_y + 4, w, 15, t.muted, s.need_config);
    }
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, x + w + 14, view_top, view_bottom - view_top, shown, view_bottom - view_top, list_h, "settings");

    // on the right: the cards of Style, the help of the row in focus (S2 A), or the speed test for
    // the rows of the network; a short fade when it changes
    if (m_setting != m_help_row) {
        m_help_prev = m_help_row;
        m_help_row = m_setting;
        m_help_at = m_time;
    }
    const auto panel_of = [](int row) { return row == kRowStyle ? 1 : SettingHelp(row) ? 2 : 0; };
    const auto draw_panel = [&](int row, float alpha) {
        const float px = 620, py = 96, pw = kWidth - 620 - 48, ph = 548;
        switch (panel_of(row)) {
            case 1: DrawStylePanel(vg, px, py, pw, ph); break;
            case 2: {
                // "Now: …" for a choice; the rows that do something say their state as it is, or nothing
                std::string pill = rows[row].value;
                const bool action = row == kRowWizard || row == kRowSelfUpdate || row == kRowSelfBack || row == kRowHome || row == kRowHomeRemove ||
                                    row == kRowReport;
                if (row == kRowWizard) pill.clear();
                if (!action && !pill.empty()) {
                    char now[200];
                    std::snprintf(now, sizeof(now), TrT().st_now_fmt, pill.c_str());
                    pill = now;
                }
                const NVGcolor tone = row == kRowSelfUpdate && unofficial ? t.warn : rows[row].accent ? t.work : t.muted;
                // Code and license: the QR of the code under its help, for a phone
                DrawSettingHelp(vg, px, py, pw, ph, rows[row].label, pill.c_str(), tone, SettingHelp(row), alpha,
                                row == kRowLicense ? kCodeUrl : nullptr);
                break;
            }
            default: DrawSpeedPanel(vg, px, py, pw, ph); break;
        }
    };
    const float change = ui::EaseOut(ui::Appear(m_help_at, 0.3f));
    const bool plain = m_help_prev < 0 || m_help_prev >= kSettingRows ||
                       (panel_of(m_help_prev) != 2 && panel_of(m_help_prev) == panel_of(m_setting));
    if (change >= 1 || plain) {
        draw_panel(m_setting, 1);
    } else {
        nvgSave(vg);
        nvgTranslate(vg, 0, -12 * change);
        nvgGlobalAlpha(vg, 1 - change);
        draw_panel(m_help_prev, 1 - change);
        nvgRestore(vg);
        nvgSave(vg);
        nvgTranslate(vg, 0, 14 * (1 - change));
        nvgGlobalAlpha(vg, change);
        draw_panel(m_setting, change);
        nvgRestore(vg);
        nvgGlobalAlpha(vg, 1);
    }

    // A changes a choice; the rows that open something say what they do
    const char* act = m.st_change;
    if (m_setting == kRowAddress || m_setting == kRowKey) act = s.edit;
    else if (m_setting == kRowLibrary || m_setting == kRowWizard) act = m.open;
    else if (m_setting == kRowForget) act = m.fg_go;
    else if (m_setting == kRowSpeed) act = running ? s.cancel : s.start;
    else if (m_setting == kRowHome) act = m_home.installed ? m.hm_update : m.hm_make;
    else if (m_setting == kRowSelfUpdate) act = m.open;
    else if (m_setting == kRowSelfBack) act = TrT().up_back_go;
    else if (m_setting == kRowHomeRemove) act = m.hm_remove_go;
    else if (m_setting == kRowReport) act = m.rp_send;
    else if (m_setting == kRowChildGames) act = m.open;
    else if (m_setting == kRowChildLock) act = TrT().ch_lock_row;
    static const std::string group_glyphs = std::string(ui::glyph::ZL) + " " + ui::glyph::ZR;
    if (m_setting == kRowStyle) {
        ui::HintBar(vg, t, nullptr, {{ui::glyph::DPad, act, HidNpadButton_AnyRight}, {group_glyphs.c_str(), TrT().set_section, HidNpadButton_ZR},
                                      {ui::glyph::B, s.back, HidNpadButton_B}}, m_hint_rects);
        return;
    }
    if (m_setting == kRowLicense || m_setting == kRowCredits) {
        // only read: nothing to change with A
        ui::HintBar(vg, t, nullptr, {{ui::glyph::X, running ? s.cancel : s.speed_test, HidNpadButton_X}, {group_glyphs.c_str(), TrT().set_section, HidNpadButton_ZR},
                     {ui::glyph::B, s.back, HidNpadButton_B}},
                    m_hint_rects);
        return;
    }
    ui::HintBar(vg, t, nullptr,
                {{ui::glyph::A, act, HidNpadButton_A}, {ui::glyph::X, running ? s.cancel : s.speed_test, HidNpadButton_X},
                 {group_glyphs.c_str(), TrT().set_section, HidNpadButton_ZR}, {ui::glyph::B, s.back, HidNpadButton_B}},
                m_hint_rects);
}

void App::DrawNoNetwork(NVGcontext* vg, const char* retry, bool cable) {
    const Theme& t = m_theme;
    const More& m = TrM();
    // the fan of the WiFi, empty, and what to do
    const float cx = kWidth / 2, cy = cable ? 190 : 270;
    NVGcolor c = t.muted;
    for (int i = 1; i <= 3; i++) {
        nvgBeginPath(vg);
        nvgArc(vg, cx, cy + 22, 14.f * float(i), -2.36f, -0.79f, NVG_CW);
        nvgStrokeColor(vg, c);
        nvgStrokeWidth(vg, 4);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    }
    nvgBeginPath(vg);
    nvgCircle(vg, cx, cy + 22, 4);
    nvgFillColor(vg, c);
    nvgFill(vg);
    ui::Text(vg, cx, cy + 74, 24, t.text, m.nn_title, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgSave(vg);
    nvgFontFace(vg, "ui");
    nvgFontSize(vg, 17);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
    nvgTextLineHeight(vg, 1.3f);
    nvgFillColor(vg, t.muted);
    // in two lines alike, never with a word alone in the second
    const char* hint = cable ? m.cb_none_hint : m.wf_none_hint;
    const float all = nvgTextBounds(vg, 0, 0, hint, nullptr, nullptr), room = all > 660 && all < 1100 ? all / 2 + 70 : 660;
    nvgTextBox(vg, cx - room / 2, cy + 100, room, hint, nullptr);
    nvgRestore(vg);
    if (cable) DrawCableCard(vg, 392);
    std::vector<ui::Hint> hints;
    if (cable) hints.push_back({ui::glyph::A, m.cb_go_key, HidNpadButton_A});
    hints.push_back({ui::glyph::X, retry, HidNpadButton_X});
    if (m_tab == Tab::Library && !m_wizard) {
        // in the Library, B leaves NXDock (#19); in the first steps, B goes a step back
        hints.push_back({ui::glyph::B, m.quit_go, HidNpadButton_B});
        ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
    } else {
        ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
        HomeToLeave(vg);
    }
}

void App::DrawPairing(NVGcontext* vg, const Link::View& v) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    using State = Link::State;
    if (NoNetwork() && v.state != State::Waiting) {
        // no network: only the USB cable can work, said in large
        DrawNoNetwork(vg, s.search_again, true);
        return;
    }
    if (WakeForLink(v.state)) {
        DrawWake(vg, false);
        return;
    }
    if (LinkOff(v.state)) {
        DrawOff(vg, v);
        return;
    }
    // B, in the Library: back to the library that was put down, or out of NXDock
    const ui::Hint leave{ui::glyph::B, m_off_back ? s.back : TrM().quit_go, HidNpadButton_B};
    const bool can_leave = m_tab == Tab::Library && !m_wizard;
    const float top = 100, ph = 520;
    const float lx = 48, lw = 560, rx = 640, rw = kWidth - 640 - 48;

    // Reconnecting with a remembered library: just say so.
    if (v.state == State::Reconnecting) {
        ui::Spinner(vg, kWidth / 2, 330, 20, t.work, m_time);
        ui::Text(vg, kWidth / 2, 384, 20, t.muted, s.reconnecting, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        ui::HintBar(vg, t, nullptr, can_leave ? std::vector<ui::Hint>{leave} : std::vector<ui::Hint>{}, m_hint_rects);
        return;
    }

    // Left: the libraries found, and typing an address.
    Panel(vg, t, lx, top, lw, ph, 16);
    ui::Text(vg, lx + 26, top + 36, 22, t.text, s.find_library);
    TextBox(vg, lx + 26, top + 56, lw - 52, 15, t.muted, s.found_hint);
    float y = top + 100;
    const int rows = int(v.found.size()) + 2, usb = int(v.found.size());
    // lower with many apps found, so the last row and what is said under it fit
    const float rh = std::clamp((ph - 100 - 56) / float(rows) - 10, 48.f, 64.f), line1 = rh * 0.375f, line2 = rh * 0.72f;
    for (int i = 0; i < rows; i++) {
        const bool typed = i == usb + 1;
        ui::FillRound(vg, lx + 22, y, lw - 44, rh, 12, t.panel2);
        ui::StrokeRound(vg, lx + 22.5f, y + .5f, lw - 45, rh - 1, 12, t.line, 1);
        if (i == m_pair_focus) {
            ui::Focus(vg, t, lx + 22, y, lw - 44, rh, 12, m_time);
        }
        AddHit(lx + 22, y, lw - 44, rh, HitKind::PairRow, i);
        if (typed) {
            ui::Text(vg, lx + 44, y + line1, 17, t.text, s.type_address);
            ui::Text(vg, lx + 44, y + line2, 14, t.muted, s.type_address_hint);
        } else if (i == usb) {
            const char* sub = TrM().cb_row_sub;
            const float room = lw - 88 - 48, tw = ui::TextWidth(vg, 14, sub);
            ui::Text(vg, lx + 44, y + line1, 17, t.text, TrM().cb_row);
            ui::Text(vg, lx + 44, y + line2, tw > room ? 14 * room / tw : 14, t.muted, sub);
            ui::UsbMark(vg, lx + lw - 58, y + rh / 2, 32, t.work);
        } else {
            const auto& lib = v.found[i];
            ui::Text(vg, lx + 44, y + line1, 17, t.text, lib.name.c_str());
            const std::string where = LibraryPlace(lib.url) + "  ·  " + lib.version;
            ui::Text(vg, lx + 44, y + line2, 14, t.muted, where.c_str());
            if (i == v.chosen) {
                const float cw = ui::TextWidth(vg, 14, s.chosen);
                ui::Text(vg, lx + lw - 44, y + rh / 2, 14, t.ok, s.chosen, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                nvgBeginPath(vg);
                nvgCircle(vg, lx + lw - 44 - cw - 14, y + rh / 2, 9);
                nvgFillColor(vg, t.ok);
                nvgFill(vg);
                ui::CheckMark(vg, lx + lw - 44 - cw - 14, y + rh / 2, 10, t.panel, 2.2f);
            }
        }
        y += rh + 10;
    }
    if (v.state == State::Searching) {
        ui::Spinner(vg, lx + 36, y + 18, 8, t.work, m_time);
        ui::Text(vg, lx + 54, y + 18, 15, t.muted, s.searching);
        ui::Progress(vg, t, lx + 26, y + 40, lw - 52, 5, v.progress, t.work, m_time);
    } else if (v.state == State::Choose && v.found.empty()) {
        TextBox(vg, lx + 26, y + 6, lw - 52, 15, t.warn, s.none_found);
    } else if (v.state == State::Offline) {
        // it says what to check already; X, to look again, is in the hint bar
        TextBox(vg, lx + 26, y + 6, lw - 52, 15, t.warn, v.error.c_str());
    }

    // Right: the code and what to do with it.
    Panel(vg, t, rx, top, rw, ph, 16);
    const auto keys = PairKeys(v);
    const auto hints = [&] {
        std::vector<ui::Hint> all = {{ui::glyph::A, keys[0], HidNpadButton_A}, {ui::glyph::X, keys[1], HidNpadButton_X}, {ui::glyph::Y, TrM().pr_remember, HidNpadButton_Y}};
        if (can_leave) all.push_back(leave);
        ui::HintBar(vg, t, nullptr, all, m_hint_rects);
    };
    if (v.cable) {
        // over the USB cable: plug it in, and the same code (app_cable.cpp)
        DrawCablePair(vg, v, rx, top, rw);
        DrawRemember(vg, v, rx, rw, top + ph - 50);
        hints();
        return;
    }
    ui::Text(vg, rx + 26, top + 36, 22, t.text, s.approve_title);
    TextBox(vg, rx + 26, top + 56, rw - 52, 15, t.muted, s.approve_hint);

    const float cy = top + 118, bh = 66;
    DrawPairCode(vg, v, rx, rw, cy);
    // The QR (4A): the address of the app chosen, so a phone opens the library; the app shows the
    // notice to pair on any of its pages. The steps go on its right.
    const float qy = cy + bh + 26, qs = 150;
    std::string chosen_url;
    if (v.chosen >= 0 && v.chosen < int(v.found.size())) {
        chosen_url = v.found[v.chosen].url;
    } else if (!v.url.empty()) {
        chosen_url = v.url;
    }
    if (!chosen_url.empty()) {
        ui::Qr(vg, rx + 26, qy, qs, chosen_url + "/");
        const float tx = rx + 26 + qs + 22, tw = rw - 52 - qs - 22;
        const std::string host = LibraryPlace(chosen_url);
        TextBox(vg, tx, qy + 18, tw, 15, t.muted, s.qr_scan);
        const float h1 = BoxHeight(vg, tw, 15, s.qr_scan);
        nvgSave(vg);
        nvgScissor(vg, tx, qy, tw, qs);
        ui::Text(vg, tx, qy + 18 + h1 + 16, 18, t.text, host.c_str());
        nvgRestore(vg);
    } else {
        ui::FillRound(vg, rx + 26, qy, qs, qs, 10, t.panel2);
        ui::StrokeRound(vg, rx + 26.5f, qy + .5f, qs - 1, qs - 1, 10, t.line, 1);
        ui::Text(vg, rx + 26 + qs / 2, qy + qs / 2, 22, t.muted, "QR", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    }

    // What happens now.
    const float sy = qy + qs + 34;
    if (v.state == State::Waiting) {
        char line[160];
        std::snprintf(line, sizeof(line), s.waiting_accept, v.seconds_left / 60, v.seconds_left % 60);
        ui::Spinner(vg, rx + 36, sy, 8, t.work, m_time);
        ui::Text(vg, rx + 54, sy, 16, t.work, line);
    } else if (v.state == State::Asking) {
        ui::Spinner(vg, rx + 36, sy, 8, t.work, m_time);
    } else if (!v.error.empty() && v.state != State::Offline) {
        // what happened, and what to do now: another code
        CompactError(vg, t, rx + 26, sy - 12, rw - 52, v.error, v.state == State::Failed ? t.err : t.warn, TrM().pr_todo_code);
    }

    DrawRemember(vg, v, rx, rw, top + ph - 70);
    hints();
}

void App::DrawPairCode(NVGcontext* vg, const Link::View& v, float x, float w, float y) {
    const Theme& t = m_theme;
    const bool has_code = v.state == Link::State::Waiting && !v.code.empty();
    // eight boxes in two groups, as the app shows the code
    const float bw = 50, bh = 66, bg = 8, dash = 22;
    const float total = 8 * bw + 6 * bg + dash + 2 * bg;
    float bx = x + (w - total) / 2;
    size_t ci = 0;
    for (int i = 0; i < 8; i++) {
        if (i == 4) {
            ui::Text(vg, bx + dash / 2, y + bh / 2, 30, t.muted, "–", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            bx += dash + bg;
        }
        ui::FillRound(vg, bx, y, bw, bh, 10, t.panel2);
        ui::StrokeRound(vg, bx + .5f, y + .5f, bw - 1, bh - 1, 10, has_code ? t.work : t.line, has_code ? 1.5f : 1);
        if (has_code) {
            while (ci < v.code.size() && v.code[ci] == '-') ci++;
            if (ci < v.code.size()) {
                const char c[2] = {v.code[ci++], 0};
                ui::Text(vg, bx + bw / 2, y + bh / 2 + 2, 34, t.text, c, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            }
        }
        bx += bw + bg;
    }
}

void App::DrawRemember(NVGcontext* vg, const Link::View& v, float x, float w, float y) {
    // on by default; off, the link lasts until NXDock closes
    const Theme& t = m_theme;
    AddHit(x + 16, y - 8, w - 32, 52, HitKind::Remember);
    ui::FillRound(vg, x + 26, y, 30, 30, 8, v.remember ? t.work : t.panel2);
    if (!v.remember) {
        ui::StrokeRound(vg, x + 26.5f, y + .5f, 29, 29, 8, t.muted, 1.5f);
    } else {
        ui::CheckMark(vg, x + 41, y + 15, 16, t.on_work, 2.6f);
    }
    // its button right after its words
    const float after = ui::Text(vg, x + 68, y + 15, 17, t.text, Tr().remember);
    ui::Text(vg, after + 12, y + 16, 22, t.muted, ui::glyph::Y);
}

void App::DrawSettingHelp(NVGcontext* vg, float x, float y, float w, float h, const char* name, const char* value, NVGcolor tone,
                          const char* help, float alpha, const char* qr) {
    const Theme& t = m_theme;
    nvgGlobalAlpha(vg, alpha);
    draw::Panel(vg, t, x, y, w, h, 16);
    const float px = x + 28, pw = w - 56;
    // the mark of help, then the name of the row
    NVGcolor ring = t.work;
    ring.a = 0.16f;
    nvgBeginPath(vg);
    nvgCircle(vg, px + 18, y + 42, 18);
    nvgFillColor(vg, ring);
    nvgFill(vg);
    ui::Text(vg, px + 18, y + 43, 20, t.work, "i", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFontFace(vg, "ui");
    nvgFontSize(vg, 21);
    nvgTextLineHeight(vg, 1.3f);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    float b[4];
    nvgTextBoxBounds(vg, px + 50, y + 28, pw - 50, name, nullptr, b);
    nvgFillColor(vg, t.text);
    nvgTextBox(vg, px + 50, y + 28, pw - 50, name, nullptr);
    nvgTextBox(vg, px + 50.5f, y + 28, pw - 50, name, nullptr); // drawn twice, as titles are
    float cy = std::max(y + 66, b[3]) + 18;
    if (value && value[0]) {
        // what it is now, in a pill
        const char* now = value;
        const float nw = std::min(pw, ui::TextWidth(vg, 15, now) + 28);
        NVGcolor fill = tone;
        fill.a = 0.16f;
        ui::FillRound(vg, px, cy, nw, 30, 15, fill);
        nvgSave(vg);
        nvgIntersectScissor(vg, px, cy, nw, 30);
        ui::Text(vg, px + 14, cy + 15, 15, tone, now);
        nvgRestore(vg);
        cy += 52;
    }
    cy += draw::Box(vg, px, cy, pw, 18, t.text, help);
    if (qr) {
        // a QR for a phone, as the pairing screen draws one, and the address under it to type
        const float qs = 180, qy = cy + 26;
        ui::Qr(vg, px, qy, qs, qr);
        const char* plain = std::strstr(qr, "://");
        ui::Text(vg, px, qy + qs + 24, 15, t.muted, plain ? plain + 3 : qr);
    }
    nvgGlobalAlpha(vg, 1);
}

void App::DrawSpeedPanel(NVGcontext* vg, float x, float y, float w, float h) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const SpeedTest::View v = m_speed.Snapshot();
    const bool running = m_speed.Running();
    Panel(vg, t, x, y, w, h, 16);
    const float px = x + 24, pw = w - 48;
    ui::Text(vg, px, y + 34, 21, t.text, s.speed_test);

    // The mode: an applet gets small buffers, which caps the speed.
    const bool applet = net::IsAppletMode();
    TextBox(vg, px, y + 58, pw, 14, applet ? t.warn : t.muted, applet ? s.applet_warning : s.app_mode);

    // The gauge: what is measured now, or the best of the network once done. Its scale is a round
    // number above what was measured, so it does not change at every reading.
    const int best = (v.net[0] >= v.net[1] && v.net[0] >= v.net[2]) ? 0 : (v.net[1] >= v.net[2] ? 1 : 2);
    const bool sd_now = v.stage == SpeedTest::Stage::Sd;
    const double value = running ? v.live : v.net[best];
    // (of the network, or of the SD card while it is measured)
    const double most = sd_now ? std::max(v.sd, v.live) : std::max({v.net[0], v.net[1], v.net[2], value});
    double scale = 25;
    while (scale < most) scale *= 2;
    const NVGcolor ink = running && sd_now ? t.orange : t.work;
    const float cx = x + w / 2, cy = y + 264, r = 132;
    nvgLineCap(vg, NVG_ROUND);
    nvgStrokeWidth(vg, 20);
    nvgBeginPath(vg);
    nvgArc(vg, cx, cy, r, NVG_PI, NVG_PI * 2, NVG_CW);
    nvgStrokeColor(vg, t.panel2);
    nvgStroke(vg);
    const float fill = std::clamp(m_glide_speed.Step(float(value / scale) * 1000) / 1000, 0.f, 1.f);
    if (fill > 0.004f) {
        nvgBeginPath(vg);
        nvgArc(vg, cx, cy, r, NVG_PI, NVG_PI * (1 + fill), NVG_CW);
        nvgStrokeColor(vg, ink);
        nvgStroke(vg);
    }
    nvgLineCap(vg, NVG_BUTT);
    char text[96];
    std::snprintf(text, sizeof(text), "%.0f", scale);
    ui::Text(vg, cx - r, cy + 26, 13, t.muted, "0", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    ui::Text(vg, cx + r, cy + 26, 13, t.muted, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    if (value > 0) std::snprintf(text, sizeof(text), value < 10 ? "%.1f" : "%.0f", value);
    else std::snprintf(text, sizeof(text), "%s", "–");
    ui::Title(vg, cx, cy - 38, 52, value > 0 ? t.text : t.muted, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    ui::Text(vg, cx, cy - 2, 16, t.muted, "MB/s", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

    // under it, what is being measured; once done, what is best and what sets the limit
    const char* names[] = {s.conn1, s.conn2, s.conn4, s.sd_write};
    const double values[] = {v.net[0], v.net[1], v.net[2], v.sd};
    const SpeedTest::Stage stages[] = {SpeedTest::Stage::Net1, SpeedTest::Stage::Net2, SpeedTest::Stage::Net4, SpeedTest::Stage::Sd};
    int now = -1;
    for (int i = 0; i < 4; i++) {
        if (running && v.stage == stages[i]) now = i;
    }
    const auto centred = [&](float ty, float size, NVGcolor c, const char* str) {
        // a longer language gets it a little smaller, never cut
        const float tw = ui::TextWidth(vg, size, str);
        ui::Text(vg, cx, ty, tw > pw ? size * pw / tw : size, c, str, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    };
    if (now >= 0) {
        centred(cy + 58, 20, t.text, names[now]);
    } else if (v.stage == SpeedTest::Stage::Done && v.net[best] > 0) {
        std::snprintf(text, sizeof(text), TrT().sp_best_fmt, names[best]);
        centred(cy + 58, 20, t.text, text);
        if (v.sd > 0) {
            char limit[200];
            if (v.sd < v.net[best]) std::snprintf(limit, sizeof(limit), TrT().sp_limit_sd_fmt, v.sd);
            else std::snprintf(limit, sizeof(limit), "%s", TrT().sp_limit_net);
            centred(cy + 86, 15, t.muted, limit);
        }
    } else {
        centred(cy + 58, 17, t.muted, s.waiting_test);
    }

    // the four measures side by side
    const float gap = 10, bw = (pw - 3 * gap) / 4, bh = 66, my = cy + 112;
    for (int i = 0; i < 4; i++) {
        const float bx = px + i * (bw + gap);
        const bool top = v.stage == SpeedTest::Stage::Done && i == best && values[i] > 0;
        ui::FillRound(vg, bx, my, bw, bh, 12, t.panel2);
        if (i == now || top) ui::StrokeRound(vg, bx + 1, my + 1, bw - 2, bh - 2, 12, i == 3 ? t.orange : t.work, 2);
        const float lw = ui::TextWidth(vg, 13, names[i]);
        ui::Text(vg, bx + bw / 2, my + 20, lw > bw - 12 ? 13 * (bw - 12) / lw : 13.f, t.muted, names[i], NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        if (values[i] > 0) std::snprintf(text, sizeof(text), "%.1f", values[i]);
        else std::snprintf(text, sizeof(text), "%s", i == now ? "…" : "–");
        ui::Text(vg, bx + bw / 2, my + 45, 19, values[i] > 0 ? t.text : t.muted, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    }

    // Progress of the stage running, or the error, or what the test does.
    const float by = y + h - 70;
    if (v.stage == SpeedTest::Stage::Failed) {
        CompactError(vg, t, px, by - 8, pw, v.error, t.err, TrM().sp_todo);
    } else if (running) {
        ui::Progress(vg, t, px, by + 8, pw, 6, v.progress, t.muted, m_time, true);
    } else {
        TextBox(vg, px, by, pw, 14, t.muted, s.test_note);
    }
}

} // namespace nxdock
