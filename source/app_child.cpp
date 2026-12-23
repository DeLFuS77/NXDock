// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The parental controls: while it is locked NXDock is only Play and Ask, with a padlock that a PIN of four
// digits opens. Everything else (the tabs, the questions, what the library sends) is neither drawn
// nor reached, by the buttons or by a finger; a question that comes meanwhile waits for a grown-up.
// It is a brake for children, not a safe: the HOME menu and the settings of the console stay as they are.
#include "app_shared.hpp"

#include "ascii.hpp"
#include "console_order.hpp"
#include "hbl_ini.hpp"
#include "http.hpp"
#include "log.hpp"
#include "queue_mark.hpp"
#include "sdfile.hpp"

namespace nxdock {

using namespace appui;

namespace {

constexpr const char* kChildPath = "sdmc:/config/NXDock/child.ini";
constexpr const char* kOverridePath = "sdmc:/atmosphere/config/override_config.ini";

constexpr double kRelock = 300;     // seconds with no input until it locks by itself
constexpr double kHold = 0.7;       // the padlock held
constexpr double kAskEvery = 15;    // the answers of the library, asked again this often
constexpr float kBarH = 76;         // the bar on top
constexpr int kCols = 4;
constexpr float kCoverS = 216, kGapX = 56, kPitchY = 282;
constexpr float kLeft = (kWidth - (kCols * kCoverS + (kCols - 1) * kGapX)) / 2;
constexpr float kGridY = 104, kGridBottom = 652;
constexpr int kKeyBack = 9, kKeyZero = 10, kKeyClose = 11, kKeys = 12;

void Sha(const std::uint8_t* d, std::size_t n, std::uint8_t out[32]) { sha256CalculateHash(out, d, n); }

std::string IconOf(unsigned long long app) {
    char path[24];
    std::snprintf(path, sizeof(path), "ns:%016llX", app);
    return path;
}

std::string AppHex(unsigned long long app) {
    char text[20];
    std::snprintf(text, sizeof(text), "%016llX", app);
    return text;
}

// A hand up, for Ask.
void HandIcon(NVGcontext* vg, float cx, float cy, NVGcolor c) {
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, 3.4f);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgBeginPath(vg);
    const float x[] = {-4.6f, -0.6f, 3.4f, 7.2f}, top[] = {-8, -10.5f, -9, -5};
    for (int i = 0; i < 4; i++) {
        nvgMoveTo(vg, cx + x[i], cy + top[i]);
        nvgLineTo(vg, cx + x[i], cy + 2);
    }
    nvgStroke(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, cx - 6.2f, cy);
    nvgLineTo(vg, cx + 8.8f, cy);
    nvgLineTo(vg, cx + 8.8f, cy + 4);
    nvgBezierTo(vg, cx + 8.8f, cy + 13, cx - 3, cy + 13, cx - 5.5f, cy + 8);
    nvgLineTo(vg, cx - 10, cy + 1.5f);
    nvgBezierTo(vg, cx - 10.5f, cy - 1.5f, cx - 7.5f, cy - 1.5f, cx - 6.2f, cy + 1);
    nvgClosePath(vg);
    nvgFillColor(vg, c);
    nvgFill(vg);
}

void PlayIcon(NVGcontext* vg, float cx, float cy, float s, NVGcolor c) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, cx - s * 0.62f, cy - s);
    nvgLineTo(vg, cx + s, cy);
    nvgLineTo(vg, cx - s * 0.62f, cy + s);
    nvgClosePath(vg);
    nvgFillColor(vg, c);
    nvgFill(vg);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, 3);
    nvgStroke(vg);
}

} // namespace

// A padlock of side `s`; `open` 0..1 lifts its bow and turns it to the side.
void LockIcon(NVGcontext* vg, float cx, float cy, float s, NVGcolor c, float open) {
    const float w = s * 0.78f, h = s * 0.56f, top = cy - s * 0.06f, r = s * 0.23f;
    nvgSave(vg);
    nvgLineCap(vg, NVG_ROUND);
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, std::max(2.f, s * 0.11f));
    nvgSave(vg);
    nvgTranslate(vg, cx + r, top);
    nvgRotate(vg, 0.5f * open);
    nvgTranslate(vg, -r, -s * 0.09f * open);
    nvgBeginPath(vg);
    nvgMoveTo(vg, -r, 0);
    nvgLineTo(vg, -r, -s * 0.18f);
    nvgArc(vg, 0, -s * 0.18f, r, NVG_PI, 2 * NVG_PI, NVG_CW);
    nvgLineTo(vg, r, 0);
    nvgStroke(vg);
    nvgRestore(vg);
    ui::FillRound(vg, cx - w / 2, top, w, h, s * 0.13f, c);
    nvgRestore(vg);
}

// ---- its file ----

void App::LoadChild() {
    std::string text;
    if (sdfile::Read(kChildPath, text)) m_child = ParseChild(text);
    if (PinWaits(m_child.fails)) m_child_wait_until = m_time + kPinWait; // closing NXDock does not skip the wait
    m_child_locked = m_child.on;
    if (m_child_locked) m_tab = Tab::Library;
}

bool App::SaveChild() {
    if (sdfile::Write(kChildPath, ChildText(m_child), false)) return true;
    log_write("[NXDock] parental controls: its file could not be written\n");
    NoticeError(TrT().ch_save_failed);
    return false;
}

// ---- the lock ----

void App::LockChild() {
    if (!m_child.on || m_child_locked) return;
    m_child_locked = true;
    m_child_pad = ChildPad::None;
    m_child_pin.clear();
    m_child_first.clear();
    m_child_pick = false;
    m_child_ask_tab = false;
    m_child_focus = 0;
    m_child_scroll = m_child_target = 0;
    m_child_at = m_time;
    m_child_hold_at = -1;
    m_child_read_at = -100;
    // a menu or a card left open is closed; a question stays, to be answered once it is unlocked
    m_menu = m_act = m_wifi_open = false;
    m_quick = -1;
    // a shop left: the library again, which is what a child asks for
    if (m_tab == Tab::Shops) m_tab = Tab::Library;
    m_touching = m_dragging = m_swipe = m_press_live = false;
    m_swipe_dx = 0;
    m_fling_v = 0;
    m_list_fling = 0;
    m_drag_pending = 0;
}

void App::UnlockChild() {
    m_child_locked = false;
    m_child_pad = ChildPad::None;
    m_child_pin.clear();
    m_child_hold_at = -1;
    m_last_input = m_time;
    m_wave_at = m_time;                                               // the covers of the library come in
    if (m_dialog.kind != DialogKind::None) m_dialog_at = m_time;      // and a question that waited
    NoticeOk(TrT().ch_unlocked);
}

void App::FollowChild() {
    if (m_child_relock) {
        // back from the HOME menu, or from sleep: locked again before anything is drawn
        m_child_relock = false;
        if (!m_wizard) LockChild();
    }
    if (m_child.on && !m_child_locked && !m_wizard && m_time - m_last_input > kRelock) LockChild();
    FollowChildAsks();
    if (!ChildScreen()) return;
    // the games of the console: read once, and again when the queue ends one
    if (!m_space) m_space = std::make_unique<Space>();
    const unsigned version = m_queue ? m_queue->Version() : 0;
    if (m_console_scanned_for != version && !m_space->Busy() && m_space->StartScan()) m_console_scanned_for = version;
    if (m_time - m_child_list_at > 0.5) {
        m_child_list_at = m_time;
        BuildChildLists();
    }
    // the grid goes to its row, or on with the finger
    const float max = ChildMaxScroll();
    const float dt = float(std::clamp(m_time - m_child_step_at, 0.0, 0.1));
    m_child_step_at = m_time;
    if (m_child_drag) return;
    if (m_child_fling != 0) {
        m_child_target = std::clamp(m_child_target + m_child_fling * dt, 0.f, max);
        m_child_scroll = m_child_target;
        m_child_fling *= std::exp(-dt * 4.f);
        if (std::fabs(m_child_fling) < 40) m_child_fling = 0;
    }
    m_child_target = std::clamp(m_child_target, 0.f, max);
    m_child_scroll += (m_child_target - m_child_scroll) * (ui::Still() ? 1.f : 1.f - std::exp(-dt * 14.f));
}

void App::BuildChildLists() {
    // what can be played: the game itself on the console and on the HOME menu, no homebrew shortcuts
    m_child_scanned = m_space && m_space->Snapshot().scanned;
    m_child_games.clear();
    if (m_child_scanned) {
        for (const auto& a : m_space->Snapshot().apps) {
            if (!ConsoleCanPlay(a) || NotOnHome(a) || IsShortcut(a)) continue;
            if (!m_child_pick && !m_child.Shows(a.app_id)) continue;
            m_child_games.push_back({a.app_id, a.name, a.idle_minutes});
        }
        if (m_child_pick && m_child_pick_all) {
            // every game was shown: all of them start marked
            m_child_pick_all = false;
            for (const auto& g : m_child_games) m_child_marks.insert(g.app);
        }
    }
    const bool pick = m_child_pick;
    std::sort(m_child_games.begin(), m_child_games.end(), [pick](const ChildGame& a, const ChildGame& b) {
        // the last ones played first, then by name; by name when they are chosen in Settings
        if (!pick && (a.idle >= 0 || b.idle >= 0) && a.idle != b.idle) return b.idle < 0 || (a.idle >= 0 && a.idle < b.idle);
        return AsciiLower(a.name) < AsciiLower(b.name);
    });
    // what can be asked for: the games of the library that the console has not
    const unsigned version = m_queue ? m_queue->Version() : 0;
    if (m_child_wish_for != std::make_pair(m_games_epoch, version) && !m_shop_active) {
        m_child_wish_for = {m_games_epoch, version};
        std::vector<std::pair<std::string, int>> names;
        for (size_t i = 0; i < m_games.size(); i++) {
            const Game& g = m_games[i];
            if (!g.title_id || g.installed.base) continue;
            if (std::none_of(g.files.begin(), g.files.end(), [](const CatalogFile& f) { return f.kind == CatalogFile::Kind::Game; })) continue;
            names.emplace_back(AsciiLower(g.name), int(i));
        }
        std::sort(names.begin(), names.end());
        m_child_wishes.clear();
        for (const auto& n : names) m_child_wishes.push_back(n.second);
    }
    m_child_focus = std::clamp(m_child_focus, 0, std::max(0, ChildCount() - 1));
}

int App::ChildCount() const { return int(m_child_ask_tab ? m_child_wishes.size() : m_child_games.size()); }

float App::ChildMaxScroll() const {
    const int rows = (ChildCount() + kCols - 1) / kCols;
    return std::max(0.f, float(rows) * kPitchY - (kGridBottom - kGridY));
}

void App::ChildTab(bool ask) {
    if (m_child_pick || (ask && !m_child.ask) || ask == m_child_ask_tab) return;
    m_child_ask_tab = ask;
    m_child_focus = 0;
    m_child_scroll = m_child_target = m_child_fling = 0;
    m_child_at = m_time;
    m_child_tab_at = m_time;
    if (ask) m_child_read_at = -100; // what became of what was asked for
}

// ---- asking the library ----

void App::FollowChildAsks() {
    if (m_child_ask_job.valid() && m_child_ask_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const ChildAnswer r = m_child_ask_job.get();
        const Tools& tt = TrT();
        const bool good = r.status == 200 && ParseAsks(r.body, m_child_asks);
        // a library from before this has no such path, and refuses it to the key of a console
        m_child_ask_old = r.status == 404 || r.status == 403 || r.status == 405;
        if (r.app) {
            const auto it = m_child_asks.find(r.app);
            if (good && it != m_child_asks.end() && it->second != AskState::Declined) {
                char text[300];
                std::snprintf(text, sizeof(text), tt.ch_asked_fmt, m_child_ask_name.c_str());
                NoticeOk(text);
            } else if (good) {
                Notice(tt.ch_no_note);
            } else {
                Notice(m_child_ask_old ? tt.ch_ask_old : r.status == 429 ? tt.ch_ask_full : tt.ch_ask_failed);
            }
        }
    }
    if (m_child_ask_job.valid() || !m_child_locked || !m_child.ask || !m_child_ask_tab) return;
    if (m_time - m_child_read_at < kAskEvery || m_link.CurrentState() != Link::State::Connected) return;
    m_child_read_at = m_time;
    AskLibrary(0, {});
}

// `app` 0: only what became of what was asked for.
void App::AskLibrary(unsigned long long app, const std::string& name) {
    const Config c = m_link.CurrentConfig();
    if (!c.Linked() || m_child_ask_job.valid()) return;
    m_child_ask_name = name;
    m_child_ask_job = std::async(std::launch::async, [url = c.url + "/install/asks", key = c.key, app]() -> ChildAnswer {
        const auto r = app ? http::PostJson(url, "{\"titleId\":\"" + AppHex(app) + "\"}", key, 8000) : http::Get(url, key, 8000);
        return {app, r.status, r.body};
    });
}

void App::ChildActivate(int index) {
    const Tools& tt = TrT();
    if (index < 0 || index >= ChildCount()) return;
    if (index != m_child_focus) m_child_focus_at = m_time;
    m_child_focus = index;
    if (m_child_pick) {
        const auto id = m_child_games[size_t(index)].app;
        if (!m_child_marks.erase(id)) m_child_marks.insert(id);
        return;
    }
    if (!m_child_ask_tab) {
        if (m_queue && (m_queue->Busy() || m_queue->Undoing())) {
            Notice(tt.ch_busy); // NXDock closes when a game opens
            return;
        }
        // opened as from its page; with the page that was open kept when it does not open
        const auto page = m_console_app;
        m_console_app = m_child_games[size_t(index)].app;
        PlayConsoleGame(true);
        if (m_launch_at < 0) m_console_app = page;
        return;
    }
    const Game& g = m_games[size_t(m_child_wishes[size_t(index)])];
    const auto it = m_child_asks.find(g.title_id);
    const AskState state = it == m_child_asks.end() ? AskState::None : it->second;
    if (m_child_ask_old) Notice(tt.ch_ask_old);
    else if (state == AskState::Waiting) Notice(tt.ch_wait_note);
    else if (state == AskState::Accepted) Notice(tt.ch_yes_note);
    else if (state == AskState::Declined) Notice(tt.ch_no_note);
    else AskLibrary(g.title_id, g.name);
}

// ---- the PIN ----

void App::OpenChildPad(ChildPad pad) {
    m_child_pad = pad;
    m_child_pin.clear();
    m_child_key = 4; // the 5, in the middle
    m_child_pad_at = m_time;
    m_child_hold_at = -1;
    m_child_ok_at = m_child_check_at = -1;
}

void App::PressChildKey(int key) {
    m_child_key = key;
    if (m_child_ok_at > 0 || m_child_check_at > 0) return;
    if (key == kKeyClose || (key == kKeyBack && m_child_pin.empty())) {
        if (key == kKeyClose) {
            m_child_pad = ChildPad::None;
            m_child_pin.clear();
            m_child_first.clear();
            m_child_turn_on = false;
        }
        return;
    }
    if (key == kKeyBack) {
        m_child_pin.pop_back();
        return;
    }
    if (m_child_pad == ChildPad::Unlock && m_time < m_child_wait_until) return;
    if (m_child_pin.size() >= 4) return;
    m_child_pin += char('0' + (key == kKeyZero ? 0 : key + 1));
    m_child_dot_at = m_time;
    if (m_child_pin.size() == 4) m_child_check_at = m_time + 0.16; // the last dot is seen first
}

void App::CheckChildPin() {
    m_child_check_at = -1;
    const std::string pin = std::exchange(m_child_pin, {});
    const auto wrong = [this] {
        m_child_shake_at = m_time;
        TouchTick();
    };
    switch (m_child_pad) {
        case ChildPad::Unlock: {
            if (PinMatches(m_child, pin, Sha)) {
                if (m_child.fails) {
                    m_child.fails = 0;
                    SaveChild();
                }
                m_child_ok_at = m_time;
                return;
            }
            m_child.fails++;
            SaveChild();
            if (PinWaits(m_child.fails)) m_child_wait_until = m_time + kPinWait;
            wrong();
            return;
        }
        case ChildPad::New:
            m_child_first = pin;
            m_child_pad = ChildPad::Again;
            m_child_diff = false;
            return;
        case ChildPad::Again: {
            const bool same = pin == m_child_first;
            m_child_first.clear();
            if (!same) {
                // not the same twice: from the start, so nobody is left with a PIN they do not know
                m_child_pad = ChildPad::New;
                m_child_diff = true;
                wrong();
                return;
            }
            const ChildPrefs before = m_child;
            std::uint8_t random[16];
            randomGet(random, sizeof(random));
            SetPin(m_child, pin, random, Sha);
            if (m_child_turn_on) m_child.on = true;
            const bool on = m_child_turn_on;
            m_child_turn_on = false;
            m_child_pad = ChildPad::None;
            if (SaveChild()) NoticeOk(on ? TrT().ch_on_note : TrT().ch_pin_done);
            else m_child = before;
            return;
        }
        case ChildPad::None: return;
    }
}

// ---- the buttons ----

void App::UpdateChild(u64 down, u64 held) {
    if (m_child_pad != ChildPad::None) {
        if (m_child_ok_at > 0) {
            if (m_time - m_child_ok_at > (ui::Still() ? 0.15 : 0.5)) UnlockChild();
            return;
        }
        if (m_child_check_at > 0) {
            if (m_time >= m_child_check_at) CheckChildPin();
            return;
        }
        int col = m_child_key % 3, row = m_child_key / 3;
        if (Repeat(down, held, HidNpadButton_AnyLeft)) col = (col + 2) % 3;
        else if (Repeat(down, held, HidNpadButton_AnyRight)) col = (col + 1) % 3;
        else if (Repeat(down, held, HidNpadButton_AnyUp)) row = (row + 3) % 4;
        else if (Repeat(down, held, HidNpadButton_AnyDown)) row = (row + 1) % 4;
        m_child_key = row * 3 + col;
        if (down & HidNpadButton_A) PressChildKey(m_child_key);
        // B takes the last digit away; with none, it goes back
        if (down & HidNpadButton_B) {
            const int key = m_child_key;
            PressChildKey(m_child_pin.empty() ? kKeyClose : kKeyBack);
            m_child_key = key;
        }
        return;
    }
    if (m_child_pick) {
        if (down & HidNpadButton_B) {
            CloseChildPick();
            return;
        }
        if (down & HidNpadButton_X) {
            // all, or none
            if (AllChildMarked()) m_child_marks.clear();
            else for (const auto& g : m_child_games) m_child_marks.insert(g.app);
        }
    } else {
        // the padlock: − held, or a finger on it (ChildTouch)
        if (held & HidNpadButton_Minus) {
            if (down & HidNpadButton_Minus) m_child_hold_at = m_time;
        } else if (!m_child_hold_touch && m_child_hold_at > 0) {
            if (m_time - m_child_hold_at < kHold) Notice(TrT().ch_hold_note);
            m_child_hold_at = -1;
        }
        if (m_child_hold_at > 0 && m_time - m_child_hold_at >= kHold) {
            m_child_hold_touch = false;
            OpenChildPad(ChildPad::Unlock);
            return;
        }
        if (down & (HidNpadButton_L | HidNpadButton_ZL)) ChildTab(false);
        if (down & (HidNpadButton_R | HidNpadButton_ZR)) ChildTab(true);
    }
    const int n = ChildCount();
    const int before = m_child_focus;
    if (Repeat(down, held, HidNpadButton_AnyLeft) && m_child_focus > 0) m_child_focus--;
    if (Repeat(down, held, HidNpadButton_AnyRight) && m_child_focus < n - 1) m_child_focus++;
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_child_focus >= kCols) m_child_focus -= kCols;
    if (Repeat(down, held, HidNpadButton_AnyDown) && m_child_focus / kCols < (n - 1) / kCols) m_child_focus = std::min(n - 1, m_child_focus + kCols);
    if (m_child_focus != before) {
        // its row whole in sight
        m_child_focus_at = m_time;
        m_child_fling = 0;
        const float top = float(m_child_focus / kCols) * kPitchY;
        m_child_target = std::clamp(m_child_target, top + kPitchY - (kGridBottom - kGridY), top);
    }
    if ((down & HidNpadButton_A) && n > 0) ChildActivate(m_child_focus);
}

// ---- a finger ----

void App::ChildTouch(int count, float x, float y, u64& down) {
    if (count > 0) {
        if (!m_touching) {
            m_touching = true;
            m_child_drag = false;
            m_child_fling = 0;
            m_child_drag_from = m_child_scroll;
            m_drag_v = 0;
            m_touch_x0 = x;
            m_touch_y0 = m_touch_y_prev = y;
            m_touch_t_prev = m_touch_at = m_time;
            m_press_live = false;
            m_press_cover = -1;
            for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it) {
                if (!it->rect.Contains(x, y)) continue;
                m_press_rect = it->rect;
                m_press_kind = it->kind;
                m_press_live = it->kind != HitKind::ChildNothing;
                m_press_at = m_time;
                if (it->kind == HitKind::ChildLock) {
                    m_child_hold_at = m_time;
                    m_child_hold_touch = true;
                }
                break;
            }
        }
        const double dt = m_time - m_touch_t_prev;
        if (dt > 0.001) {
            m_drag_v = m_drag_v * 0.4f + float((y - m_touch_y_prev) / dt) * 0.6f;
            m_touch_y_prev = y;
            m_touch_t_prev = m_time;
        }
        m_touch_x = x;
        m_touch_y = y;
        const bool moved = std::hypot(x - m_touch_x0, y - m_touch_y0) > 14;
        if (moved && m_press_live) {
            m_press_live = false;
            m_release_at = m_time;
        }
        if (moved && m_child_hold_touch) {
            m_child_hold_touch = false; // slid off the padlock
            m_child_hold_at = -1;
        }
        if (moved && m_child_pad == ChildPad::None && m_touch_y0 > kBarH && m_touch_y0 < kGridBottom) m_child_drag = true;
        if (m_child_drag) m_child_scroll = m_child_target = std::clamp(m_child_drag_from + m_touch_y0 - y, 0.f, ChildMaxScroll());
        return;
    }
    if (!m_touching) return;
    m_touching = false;
    if (m_press_live) {
        m_press_live = false;
        m_release_at = m_time;
    }
    if (m_child_hold_touch) {
        m_child_hold_touch = false;
        m_child_hold_at = -1;
        Notice(TrT().ch_hold_note);
        return;
    }
    if (m_child_drag) {
        m_child_drag = false;
        if (!ui::Still() && std::fabs(m_drag_v) > 250) m_child_fling = std::clamp(-m_drag_v, -4200.f, 4200.f);
        return;
    }
    if (std::hypot(m_touch_x - m_touch_x0, m_touch_y - m_touch_y0) > 14) return;
    for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it) {
        if (!it->rect.Contains(m_touch_x, m_touch_y)) continue;
        switch (it->kind) {
            case HitKind::Button: down |= it->rect.button; break;
            case HitKind::ChildTab: ChildTab(it->index == 1); break;
            case HitKind::ChildGame: ChildActivate(it->index); break;
            case HitKind::ChildKey: PressChildKey(it->index); break;
            default: return; // the padlock is held, not tapped; the card of the PIN does nothing
        }
        TouchTick();
        return;
    }
}

// ---- drawing ----

void App::DrawChildBar(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const float cy = kBarH / 2 + 4;
    if (m_child_pick) {
        ui::Title(vg, kLeft, cy, 24, t.text, tt.ch_games_row);
        char text[96];
        std::snprintf(text, sizeof(text), tt.ch_games_fmt, int(m_child_marks.size()));
        ui::Text(vg, kWidth - kLeft, cy, 18, t.work, AllChildMarked() ? tt.ch_games_all : text, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        return;
    }
    // Play and Ask, the light sliding between them
    const char* names[] = {tt.ch_play, tt.ch_ask};
    const int tabs = m_child.ask ? 2 : 1;
    float w[2] = {}, x[2] = {};
    float at = kLeft;
    for (int i = 0; i < tabs; i++) {
        w[i] = ui::TextWidth(vg, 21, names[i]) + 78;
        x[i] = at;
        at += w[i] + 10;
    }
    const int on = m_child_ask_tab ? 1 : 0;
    const float k = ui::EaseOutBack(ui::Appear(m_child_tab_at, 0.32f));
    const int from = tabs == 2 && m_child_tab_at > 0 ? 1 - on : on;
    if (tabs == 2) ui::FillRound(vg, x[from] + (x[on] - x[from]) * k, cy - 24, w[from] + (w[on] - w[from]) * k, 48, 24, t.work);
    for (int i = 0; i < tabs; i++) {
        const NVGcolor c = tabs == 1 ? t.text : i == on ? t.on_work : t.muted;
        if (i == 0) PlayIcon(vg, x[i] + 30, cy, 8, c);
        else HandIcon(vg, x[i] + 30, cy, c);
        ui::Text(vg, x[i] + 52, cy + 1, 21, c, names[i]);
        AddHit(x[i], 4, w[i], kBarH - 4, HitKind::ChildTab, i, 24);
    }
    // the padlock, filling round while it is held; an orange dot when a question waits for a grown-up
    const float lx = kWidth - kLeft - 26;
    const float p = m_child_hold_at > 0 ? float(std::clamp((m_time - m_child_hold_at) / kHold, 0.0, 1.0)) : 0.f;
    nvgBeginPath(vg);
    nvgCircle(vg, lx, cy, 25);
    nvgFillColor(vg, t.panel2);
    nvgFill(vg);
    nvgStrokeColor(vg, t.line);
    nvgStrokeWidth(vg, 1.5f);
    nvgStroke(vg);
    LockIcon(vg, lx, cy + 1, 25 * (1 + 0.1f * p), p > 0 ? t.work : t.muted, 0);
    if (p > 0) {
        nvgBeginPath(vg);
        nvgArc(vg, lx, cy, 25, -NVG_PI / 2, -NVG_PI / 2 + 2 * NVG_PI * p, NVG_CW);
        nvgStrokeColor(vg, t.work);
        nvgStrokeWidth(vg, 4);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    }
    AddHit(lx - 36, 0, 72, kBarH, HitKind::ChildLock, 0, 36);
    float right = lx - 46;
    if (m_dialog.kind != DialogKind::None) {
        ui::Text(vg, right, cy, 16, t.orange, tt.ch_adult, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgBeginPath(vg);
        nvgCircle(vg, lx + 18, cy - 18, 6);
        nvgFillColor(vg, t.orange);
        nvgFill(vg);
    } else {
        ui::Battery(vg, t, right, cy, m_battery, m_charging);
    }
}

void App::DrawChildGrid(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const int n = ChildCount();
    const auto live = m_queue ? m_queue->GetLive() : InstallQueue::Live{};
    nvgSave(vg);
    nvgScissor(vg, 0, kBarH, kWidth, kGridBottom - kBarH + 8);
    const float y0 = kGridY - m_child_scroll;
    const int first = std::max(0, int((m_child_scroll - (kGridY - kBarH)) / kPitchY)) * kCols;
    // the focus goes last, over its neighbours
    for (int pass = 0; pass < 2; pass++) {
        for (int i = first; i < n; i++) {
            const float y = y0 + float(i / kCols) * kPitchY;
            if (y > kGridBottom) break;
            const bool focus = i == m_child_focus;
            if (focus != (pass == 1)) continue;
            const float x = kLeft + float(i % kCols) * (kCoverS + kGapX);
            // one after another, growing a little
            const float in = ui::EaseOutBack(ui::Appear(m_child_at + 0.03 * std::min(i - first, 7), 0.34f));
            unsigned long long app = 0;
            const std::string* name = nullptr;
            const Game* g = nullptr;
            if (m_child_ask_tab) {
                g = &m_games[size_t(m_child_wishes[size_t(i)])];
                app = g->title_id;
                name = &g->name;
            } else {
                app = m_child_games[size_t(i)].app;
                name = &m_child_games[size_t(i)].name;
                g = LibraryGame(app);
            }
            int image = g && !g->cover.empty() ? m_covers.Get(g->cover) : 0;
            if (!image && !m_child_ask_tab) image = m_covers.Get(IconOf(app));
            nvgSave(vg);
            const float grow = (0.92f + 0.08f * in) * (focus && ui::Lively() ? 1 + 0.045f * ui::EaseOutBack(ui::Appear(m_child_focus_at, 0.24f)) : 1.f);
            nvgTranslate(vg, x + kCoverS / 2, y + kCoverS / 2);
            nvgScale(vg, grow, grow);
            nvgTranslate(vg, -(x + kCoverS / 2), -(y + kCoverS / 2));
            nvgGlobalAlpha(vg, std::clamp(in, 0.f, 1.f));
            ui::Cover(vg, t, x, y, kCoverS, PlaceholderColor(*name), Initial(*name).c_str(), nullptr, false, false, 18, image);
            if (focus) ui::Focus(vg, t, x - 5, y - 5, kCoverS + 10, kCoverS + 10, 22, m_time);
            // what became of it: asked for, on its way (with how much of it is there), not now
            const char* tag = nullptr;
            NVGcolor tone = t.work;
            float frac = -1;
            if (m_child_pick) {
                ui::FillRound(vg, x + kCoverS - 50, y + 10, 40, 40, 11, nvgRGBAf(0, 0, 0, 0.55f));
                draw::TickBox(vg, t, x + kCoverS - 42, y + 30, m_child_marks.count(app) > 0, "childpick" + std::to_string(i));
            } else if (m_child_ask_tab) {
                const auto mark = QueueMarkOf(QueueJobs(), app, g->key);
                const auto it = m_child_asks.find(app);
                if (mark.state != QueueMark::State::None) {
                    tag = tt.ch_coming;
                    if (mark.state == QueueMark::State::Installing && live.running) frac = JobFraction(live);
                } else if (it != m_child_asks.end()) {
                    tag = it->second == AskState::Declined ? tt.ch_no : it->second == AskState::Accepted ? tt.ch_coming : tt.ch_asked;
                    if (it->second == AskState::Declined) tone = t.muted;
                }
            }
            if (tag) {
                const float tw = std::min(kCoverS - 20, ui::TextWidth(vg, 17, tag) + 30);
                ui::FillRound(vg, x + (kCoverS - tw) / 2, y + kCoverS - 46, tw, 34, 17, nvgRGBAf(0, 0, 0, 0.78f));
                ui::StrokeRound(vg, x + (kCoverS - tw) / 2, y + kCoverS - 46, tw, 34, 17, tone, 1.5f);
                ui::Text(vg, x + kCoverS / 2, y + kCoverS - 28, 17, nvgRGBf(0.94f, 0.96f, 0.98f), tag, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
                if (frac >= 0) ui::Progress(vg, t, x + 12, y + kCoverS - 9, kCoverS - 24, 5, frac, t.work, m_time);
            }
            const float nw = ui::TextWidth(vg, 18, name->c_str());
            const float ny = y + kCoverS + 27;
            if (nw <= kCoverS) {
                ui::Text(vg, x + kCoverS / 2, ny, 18, focus ? t.text : t.muted, name->c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            } else if (focus) {
                ui::Marquee(vg, x, ny, kCoverS, 18, t.text, name->c_str(), m_time);
            } else {
                nvgSave(vg);
                nvgIntersectScissor(vg, x, ny - 16, kCoverS, 32);
                ui::Text(vg, x, ny, 18, t.muted, name->c_str());
                nvgRestore(vg);
            }
            nvgRestore(vg);
            nvgGlobalAlpha(vg, 1);
            // only the part in sight can be tapped
            const float top = std::max(y, kBarH), bottom = std::min(y + kCoverS + 44, kGridBottom);
            if (bottom > top) AddHit(x, top, kCoverS, bottom - top, HitKind::ChildGame, i, 18);
        }
    }
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, kWidth - 34, kGridY, kGridBottom - kGridY, m_child_scroll, kGridBottom - kGridY,
                    float((n + kCols - 1) / kCols) * kPitchY, "child");
}

void App::DrawChild(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    DrawChildBar(vg);
    const bool linked = m_link.CurrentState() == Link::State::Connected;
    std::vector<ui::Hint> hints;
    if (m_child_ask_tab && (!linked || m_child_ask_old)) {
        ui::EmptyState(vg, t, kWidth / 2, 300, m_child_ask_old ? tt.ch_old_title : tt.ch_off_title, m_child_ask_old ? tt.ch_ask_old : tt.ch_off_hint, m_child_at);
    } else if (m_child_ask_tab ? m_catalog.GetState() == Catalog::State::Loading && m_child_wishes.empty() : !m_child_scanned) {
        ui::Spinner(vg, kWidth / 2, 340, 20, t.work, m_time);
    } else if (ChildCount() == 0) {
        ui::EmptyState(vg, t, kWidth / 2, 300, m_child_ask_tab ? tt.ch_none_ask : tt.ch_none_play,
                       m_child_ask_tab ? tt.ch_none_ask_hint : m_child.chosen && !m_child_pick ? tt.ch_none_play_hint : "", m_child_at);
    } else {
        DrawChildGrid(vg);
        hints.push_back({ui::glyph::A, m_child_pick ? tt.ch_mark : m_child_ask_tab ? tt.ch_ask : tt.ch_play, HidNpadButton_A});
    }
    if (m_child_pick) {
        hints.push_back({ui::glyph::X, tt.ch_mark_all, HidNpadButton_X});
        hints.push_back({ui::glyph::B, tt.ch_done, HidNpadButton_B});
    } else {
        static const std::string shoulders = std::string(ui::glyph::L) + " " + ui::glyph::R;
        if (m_child.ask) hints.push_back({shoulders.c_str(), m_child_ask_tab ? tt.ch_play : tt.ch_ask, m_child_ask_tab ? HidNpadButton_L : HidNpadButton_R});
        hints.push_back({ui::glyph::Minus, tt.ch_hold, 0}); // held: a tap of it does nothing
    }
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
    AddHints(m_hint_rects);
}

void App::DrawChildPad(NVGcontext* vg) {
    if (m_child_pad == ChildPad::None) return;
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const float in = ui::Appear(m_child_pad_at, 0.3f);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kWidth, kHeight);
    nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.62f * ui::EaseOut(in)));
    nvgFill(vg);
    AddHit(0, 0, kWidth, kHeight, HitKind::ChildNothing);
    const float w = 440, h = 620, x = (kWidth - w) / 2, y = (kHeight - h) / 2;
    const float pop = ui::EaseOutBack(in);
    const bool waits = m_child_pad == ChildPad::Unlock && m_time < m_child_wait_until;
    // a wrong PIN shakes its head
    const double since = m_time - m_child_shake_at;
    const float shake = since < 0.45 && !ui::Still() ? float(std::sin(since * 48) * 13 * (1 - since / 0.45)) : 0.f;
    nvgSave(vg);
    nvgTranslate(vg, kWidth / 2 + shake, kHeight / 2);
    nvgScale(vg, 0.9f + 0.1f * pop, 0.9f + 0.1f * pop);
    nvgTranslate(vg, -kWidth / 2, -kHeight / 2);
    nvgGlobalAlpha(vg, std::min(1.f, pop * 1.4f));
    draw::Popup(vg, t, x, y, w, h, 24);
    const bool ok = m_child_ok_at > 0;
    LockIcon(vg, kWidth / 2, y + 48, 38, ok ? t.ok : t.work, ok ? ui::EaseOutBack(ui::Appear(m_child_ok_at, 0.32f)) : 0.f);
    const char* title = m_child_pad == ChildPad::Unlock ? tt.ch_pin_enter : m_child_pad == ChildPad::New ? tt.ch_pin_new : tt.ch_pin_again;
    ui::Title(vg, kWidth / 2, y + 96, 23, t.text, title, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    // the four dots
    for (int i = 0; i < 4; i++) {
        const float cx = kWidth / 2 + (float(i) - 1.5f) * 38, cy = y + 134;
        const bool full = ok || i < int(m_child_pin.size());
        const float r = full && !ok && i == int(m_child_pin.size()) - 1 ? 10 * ui::EaseOutBack(ui::Appear(m_child_dot_at, 0.22f)) : 10;
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, 10);
        nvgStrokeColor(vg, ok ? t.ok : full ? t.work : t.muted);
        nvgStrokeWidth(vg, 2);
        nvgStroke(vg);
        if (!full) continue;
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, r);
        nvgFillColor(vg, ok ? t.ok : t.work);
        nvgFill(vg);
    }
    // what goes on: how long to wait, not the same twice, or a wrong one
    char text[160] = "";
    if (waits) std::snprintf(text, sizeof(text), tt.ch_pin_wait_fmt, int(std::ceil(m_child_wait_until - m_time)));
    else if (m_child_pad == ChildPad::New && m_child_diff && m_child_pin.empty()) std::snprintf(text, sizeof(text), "%s", tt.ch_pin_diff);
    else if (m_child_pad == ChildPad::Unlock && m_child_shake_at > m_child_pad_at && !ok && m_child_pin.empty()) std::snprintf(text, sizeof(text), "%s", tt.ch_pin_bad);
    if (text[0]) {
        const float tw = ui::TextWidth(vg, 16, text);
        ui::Text(vg, kWidth / 2, y + 168, tw > w - 40 ? 16 * (w - 40) / tw : 16.f, waits ? t.warn : t.err, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    }
    // the keys: 1 to 9, then one back, 0 and close
    const float kw = 116, kh = 82, gap = 12, kx = (kWidth - (3 * kw + 2 * gap)) / 2, ky = y + 190;
    for (int i = 0; i < kKeys; i++) {
        const float bx = kx + float(i % 3) * (kw + gap), by = ky + float(i / 3) * (kh + gap);
        const bool digit = i != kKeyBack && i != kKeyClose;
        const float cx = bx + kw / 2, cy = by + kh / 2;
        ui::FillRound(vg, bx, by, kw, kh, 18, t.panel2);
        ui::StrokeRound(vg, bx + .5f, by + .5f, kw - 1, kh - 1, 18, t.line, 1);
        const NVGcolor c = digit && waits ? t.muted : t.text;
        if (digit) {
            const char key[2] = {char('0' + (i == kKeyZero ? 0 : i + 1)), 0};
            ui::Text(vg, cx, cy + 1, 32, c, key, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        } else {
            nvgBeginPath(vg);
            if (i == kKeyBack) {
                nvgMoveTo(vg, cx + 13, cy);
                nvgLineTo(vg, cx - 13, cy);
                nvgMoveTo(vg, cx - 4, cy - 9);
                nvgLineTo(vg, cx - 13, cy);
                nvgLineTo(vg, cx - 4, cy + 9);
            } else {
                nvgMoveTo(vg, cx - 9, cy - 9);
                nvgLineTo(vg, cx + 9, cy + 9);
                nvgMoveTo(vg, cx + 9, cy - 9);
                nvgLineTo(vg, cx - 9, cy + 9);
            }
            nvgStrokeColor(vg, t.muted);
            nvgStrokeWidth(vg, 3);
            nvgLineCap(vg, NVG_ROUND);
            nvgLineJoin(vg, NVG_ROUND);
            nvgStroke(vg);
        }
        if (i == m_child_key && !ok) ui::Focus(vg, t, bx, by, kw, kh, 18, m_time);
        AddHit(bx - 5, by - 5, kw + 10, kh + 10, HitKind::ChildKey, i, 18);
    }
    nvgRestore(vg);
    nvgGlobalAlpha(vg, 1);
}

// ---- Settings › Parental controls ----

std::string App::ChildGamesText() const {
    if (!m_child.chosen) return TrT().ch_games_all;
    char text[96];
    std::snprintf(text, sizeof(text), TrT().ch_games_fmt, int(m_child.games.size()));
    return text;
}

void App::ReadHbl() {
    std::string ini;
    sdfile::Read(kOverridePath, ini);
    m_hbl = ReadAlbumHbl(ini);
}

void App::WriteHbl(bool opens) {
    const Tools& tt = TrT();
    std::string ini;
    // there and unreadable: never written over (sdfile::Write refuses it too)
    const bool there = sdfile::Exists(kOverridePath);
    if ((there && !sdfile::Read(kOverridePath, ini)) || !sdfile::Write(kOverridePath, SetAlbumHbl(ini, opens), !opens)) {
        NoticeError(tt.ch_hbl_failed);
        return;
    }
    ReadHbl();
    log_write("[NXDock] the Album %s\n", opens ? "opens the homebrew menu again" : "opens the photos");
    NoticeOk(opens ? tt.ch_hbl_undone : tt.ch_hbl_done);
}

void App::ActivateChildSetting(int row) {
    if (row != kRowChild && row != kRowChildHbl && !m_child.on) return;
    switch (row) {
        case kRowChild:
            if (m_child.on) {
                m_child.on = false;
                SaveChild();
            } else if (m_child.HasPin()) {
                m_child.on = true;
                if (SaveChild()) NoticeOk(TrT().ch_on_note);
                else m_child.on = false;
            } else {
                m_child_turn_on = true;
                m_child_diff = false;
                OpenChildPad(ChildPad::New);
            }
            break;
        case kRowChildPin:
            m_child_turn_on = false;
            m_child_diff = false;
            OpenChildPad(ChildPad::New);
            break;
        case kRowChildAsk:
            m_child.ask = !m_child.ask;
            SaveChild();
            break;
        case kRowChildGames:
            m_child_pick = true;
            m_child_ask_tab = false;
            m_child_marks = m_child.games;
            m_child_pick_all = !m_child.chosen;
            m_child_focus = 0;
            m_child_scroll = m_child_target = 0;
            m_child_at = m_time;
            m_child_list_at = -100;
            m_child_scanned = false;
            m_child_games.clear();
            break;
        case kRowChildHbl:
            ReadHbl();
            if (m_hbl.opens) OpenDialog(DialogKind::HideHbl);
            else if (!m_hbl.key.empty()) WriteHbl(true);
            break;
        case kRowChildLock:
            LockChild();
            break;
        default: break;
    }
}

bool App::AllChildMarked() const {
    return std::all_of(m_child_games.begin(), m_child_games.end(), [this](const ChildGame& g) { return m_child_marks.count(g.app) > 0; });
}

void App::CloseChildPick() {
    m_child_pick = false;
    if (!m_child_scanned || m_child_games.empty()) return; // nothing to choose from: as it was
    // all of them marked: every game, also the ones installed later
    m_child.chosen = !AllChildMarked();
    m_child.games = m_child.chosen ? m_child_marks : std::set<unsigned long long>{};
    m_child_games.clear();
    m_child_marks.clear();
    if (SaveChild()) NoticeOk(TrT().ch_games_row + std::string(" \xC2\xB7 ") + ChildGamesText());
}

// ---- what the library sends for what was asked for ----

void App::TakeApproved() {
    // one the grown-up accepted in the library: it was asked already, so it goes to the queue, always to
    // the SD card. What AddJobs asks about (a firmware too old, no emuMMC) still waits for a grown-up.
    if (m_child_approved.empty() || m_dialog.kind != DialogKind::None || m_wizard || TourActive()) return;
    std::vector<InstallJob> jobs;
    for (const auto& p : m_child_approved) {
        jobs.push_back(PushedJob(p));
        m_push->Answer(p.id, true);
        // seen by the child too when only some games are
        const auto game = QueueGameOf(p.title_id);
        if (m_child.chosen && game && m_child.games.insert(game).second) SaveChild();
    }
    m_child_approved.clear();
    AddJobs(std::move(jobs));
    m_child_read_at = -100;
}

} // namespace nxdock
