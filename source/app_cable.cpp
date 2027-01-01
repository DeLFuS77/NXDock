// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The library over the USB cable (option A of the visual test of 31/12): the card of the screen
// without network and the row of the pairing screen that choose it, the drawing that says to plug
// the console in, the pill of a cable that is out, and the port, which is one: it is lent to MTP
// and NS-USBloader while they are open, asked first when the library is using it.
#include "app_shared.hpp"

#include "cable_http.hpp"
#include "log.hpp"

#include <cmath>

namespace nxdock {
using namespace appui;
namespace {

constexpr double kOutAfter = 1.2; // a cable out for less is not said
constexpr double kBackFor = 2.4;  // how long it says that it is back

// A point of the cable of the drawing: two curves, from the console to the computer.
struct Point { float x, y; };
Point OnWire(float y, float k) {
    const Point p[7] = {{100, y + 20}, {100, y + 74}, {292, 196}, {344, 154}, {396, 112}, {372, 121}, {390, 121}};
    constexpr float kFirst = 0.88f; // the first one is most of it
    const Point* c = k < kFirst ? p : p + 3;
    const float t = k < kFirst ? k / kFirst : (k - kFirst) / (1 - kFirst), u = 1 - t;
    const float a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
    return {a * c[0].x + b * c[1].x + d * c[2].x + e * c[3].x, a * c[0].y + b * c[1].y + d * c[2].y + e * c[3].y};
}

// A step that ticks itself: a ring that spins while it is waited for, grey before.
void Step(NVGcontext* vg, const Theme& t, float x, float cy, float w, const char* text, bool now, bool done, const char* key, double time) {
    const float cx = x + 14, k = ui::Spring(key, done);
    if (k < 0.98f) {
        if (now) {
            ui::Spinner(vg, cx, cy, 12, t.work, time);
        } else {
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, 13);
            nvgStrokeColor(vg, t.line);
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
    }
    if (k > 0.02f) {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, 14 * k);
        nvgFillColor(vg, t.ok);
        nvgFill(vg);
        ui::CheckMark(vg, cx, cy, 14 * k, t.panel, 2.8f);
    }
    // a long language gets a little smaller, never cut
    const float tw = ui::TextWidth(vg, 18, text), room = w - 42;
    ui::Text(vg, x + 42, cy, tw > room ? 18 * room / tw : 18, now || done ? t.text : t.muted, text);
}

} // namespace

// The console, the cable and the computer, in 540 x 190: the plug moves under the console until it
// is plugged in, lights go along the cable while the computer is looked for, and its library shows
// once it answers. Over the network (`wire` off) the lights go through the air.
void DrawConsoleAndComputer(NVGcontext* vg, const Theme& t, float x, float y, bool plugged, bool found, double time, bool wire_there) {
    nvgSave(vg);
    nvgTranslate(vg, x, y);
    const float in = ui::Spring("cable-in", plugged), lit = std::clamp(ui::Spring("cable-found", found), 0.f, 1.f);
    const auto box = [&](float bx, float by, float w, float h, float r, NVGcolor fill, NVGcolor edge) {
        ui::FillRound(vg, bx, by, w, h, r, fill);
        ui::StrokeRound(vg, bx, by, w, h, r, edge, 2.6f);
    };
    // the console
    for (const float bx : {16.f, 160.f}) {
        const bool left = bx < 100;
        nvgBeginPath(vg);
        nvgRoundedRectVarying(vg, bx, 34, 24, 78, left ? 18 : 0, left ? 0 : 18, left ? 0 : 18, left ? 18 : 0);
        nvgFillColor(vg, t.panel2);
        nvgFill(vg);
        nvgStrokeColor(vg, t.muted);
        nvgStrokeWidth(vg, 2.6f);
        nvgStroke(vg);
    }
    box(40, 34, 120, 78, 3, t.panel2, t.muted);
    ui::FillRound(vg, 49, 43, 102, 60, 3, t.bg);
    nvgBeginPath(vg);
    nvgCircle(vg, 28, 56, 5.5f);
    nvgCircle(vg, 172, 84, 5.5f);
    nvgFillColor(vg, t.muted);
    nvgFill(vg);
    // the computer, with some covers once its library answers
    const NVGcolor pc = nvgLerpRGBA(t.muted, t.work, lit);
    box(400, 30, 118, 80, 7, t.panel2, pc);
    ui::FillRound(vg, 409, 39, 100, 62, 3, t.bg);
    const unsigned covers[] = {0x1D6F8F, 0x6A4AE0, 0xB86A10, 0x187A41, 0xA33A6B, 0x3B5AA8};
    for (int i = 0; i < 6; i++) {
        const float a = std::clamp(lit * 2.2f - float(i) * 0.2f, 0.f, 1.f);
        if (a > 0) ui::FillRound(vg, 416.f + float(i % 3) * 30, 45.f + float(i / 3) * 27, 25, 23, 4, nvgRGBAf(float(covers[i] >> 16) / 255, float(covers[i] >> 8 & 0xFF) / 255, float(covers[i] & 0xFF) / 255, a));
    }
    nvgBeginPath(vg);
    nvgMoveTo(vg, 388, 116);
    nvgLineTo(vg, 530, 116);
    nvgLineTo(vg, 523, 127);
    nvgLineTo(vg, 395, 127);
    nvgClosePath(vg);
    nvgFillColor(vg, pc);
    nvgFill(vg);
    if (!wire_there) {
        for (int i = 0; i < 9; i++) {
            // an arc of dots, each lit in turn while the library is asked
            const float k = (float(i) + 0.5f) / 9, turn = float(std::fmod(time / 1.3, 1.0)) * 1.4f - 0.2f;
            const float glow = plugged && !ui::Still() ? std::max(0.f, 1 - std::abs(k - turn) * 5) : 0.f;
            nvgBeginPath(vg);
            nvgCircle(vg, 206 + 172 * k, 74 - 34 * std::sin(k * NVG_PI), 4 + 2.2f * glow);
            nvgFillColor(vg, nvgLerpRGBA(nvgTransRGBAf(t.muted, 0.55f), t.work, plugged ? std::max(glow, ui::Still() ? 1.f : 0.25f) : 0.f));
            nvgFill(vg);
        }
        nvgRestore(vg);
        return;
    }
    // the cable: it waits under the console, going up and down a little
    const float bob = plugged || ui::Still() ? 0.f : float(std::sin(time * 2.4)) * 5;
    const float py = 112 + 34 * (1 - in) + bob * (1 - std::clamp(in, 0.f, 1.f));
    const NVGcolor wire = nvgLerpRGBA(t.muted, t.work, std::clamp(in, 0.f, 1.f));
    nvgBeginPath(vg);
    nvgMoveTo(vg, 100, py + 20);
    nvgBezierTo(vg, 100, py + 74, 292, 196, 344, 154);
    nvgBezierTo(vg, 396, 112, 372, 121, 390, 121);
    nvgStrokeColor(vg, wire);
    nvgStrokeWidth(vg, 5);
    nvgLineCap(vg, NVG_ROUND);
    nvgStroke(vg);
    if (plugged && !ui::Still()) {
        for (int i = 0; i < 4; i++) {
            const float k = float(std::fmod(time / 1.9 + i / 4.0, 1.0));
            const Point at = OnWire(py, found ? k : 1 - k);
            nvgBeginPath(vg);
            nvgCircle(vg, at.x, at.y, 4.2f);
            nvgFillColor(vg, nvgTransRGBAf(t.text, std::sin(k * NVG_PI) * 0.9f));
            nvgFill(vg);
        }
    }
    ui::FillRound(vg, 94, py - 7, 12, 9, 2, t.text);
    ui::FillRound(vg, 90, py + 1, 20, 20, 5, wire);
    nvgRestore(vg);
}

std::string LibraryPlace(const std::string& url) {
    if (cable::Over(url)) return TrM().cb_name;
    const size_t scheme = url.find("://");
    return url.substr(scheme == std::string::npos ? 0 : scheme + 3);
}

bool App::NoNetwork() const {
    return m_wifi == -1 && !m_link.OverCable();
}

const char* App::CableUser() const {
    return m_more == MoreScreen::Mtp ? "MTP" : m_more == MoreScreen::Usb ? "NS-USBloader" : nullptr;
}

bool App::CableInstalls() const {
    // what waits or installs from the library over the cable
    return m_queue && m_queue->AnyJob([](const InstallJob& j) {
        return (j.state == InstallJob::State::Waiting || j.state == InstallJob::State::Running) &&
               j.origin == InstallJob::Origin::Library && cable::Over(j.url);
    });
}

void App::FollowCable() {
    // put down, the port is free for MTP and NS-USBloader
    const bool over = m_link.OverCable() && !LibraryDown();
    // what installs over it goes on when another library is chosen meanwhile
    const bool want = !CableUser() && (over || CableInstalls());
    const bool failed = m_cable.Now() == cable::Line::Failed;
    if (m_cable.Started() && (!want || (failed && m_time >= m_cable_retry_at))) m_cable.Stop();
    if (want && !m_cable.Started()) {
        m_cable.Start();
        m_cable_retry_at = m_time + 5;
    }
    const cable::Line line = m_cable.Now();
    // the port that is tried again keeps saying that it could not be made
    if (failed || line == cable::Line::Failed) m_cable_failed = true;
    else if (line >= cable::Line::Plugged || !want || m_time > m_cable_retry_at - 4) m_cable_failed = false;

    const bool ready = line == cable::Line::Ready;
    if (!over || m_link.CurrentState() != Link::State::Connected) {
        m_cable_out_at = -1;
    } else if (!ready) {
        if (m_cable_out_at < 0) m_cable_out_at = m_time;
    } else if (m_cable_out_at >= 0) {
        // back: the same library, or that of another computer (it asks to be paired)
        if (CableOut()) m_cable_back_at = m_time;
        m_cable_out_at = -1;
        m_link.CableBack();
        LibraryBack();
    }
}

void App::LibraryBack() {
    m_covers.Again();
    if (!m_shop_active && (m_catalog.GetState() == Catalog::State::Failed || m_catalog.Stale())) {
        const Config c = m_link.CurrentConfig();
        m_catalog.Load(c.url, c.key);
    }
}

bool App::CableOut() const {
    return m_cable_out_at >= 0 && m_time - m_cable_out_at > kOutAfter;
}

bool App::TakeCable() {
    if (!CableUser()) return true;
    // MTP or NS-USBloader is open in More: it lets go of the port, unless something arrives
    if (!MtpSnapshot().file.empty() || m_usb_active) {
        Notice(TrM().cb_busy);
        return false;
    }
    LeaveMoreScreen();
    return true;
}

void App::ChooseCable() {
    if (!TakeCable()) return;
    m_pair_focus = 0;
    m_pair_moved = false;
    m_wake_at = -1;
    m_link.UseCable();
}

void App::LeaveCable() {
    m_pair_focus = 0;
    m_pair_moved = false;
    m_link.UseNetwork();
    m_wake_mac = m_link.CurrentConfig().wake; // of the computer of the other library
}

bool App::CableAsks(MoreScreen screen) {
    if ((screen != MoreScreen::Mtp && screen != MoreScreen::Usb) || CableUser()) return false;
    if (CableInstalls()) {
        Notice(TrM().cb_busy);
        return true;
    }
    if (m_cable_lent || !m_link.OverCable() || m_link.CurrentState() != Link::State::Connected) {
        m_cable_lent = false;
        return false;
    }
    OpenDialog(DialogKind::CableLend);
    m_cable_for = screen;
    return true;
}

std::array<const char*, 2> App::PairKeys(const Link::View& v) const {
    using State = Link::State;
    const auto& s = Tr();
    const bool over = v.state == State::Expired || v.state == State::Refused;
    if (LinkOff(v.state)) return {TrM().of_connect, TrM().of_other};
    if (NoNetwork() && v.state != State::Waiting) return {TrM().cb_go_key, s.search_again};
    if (v.cable) return {over || v.state == State::Failed ? s.new_code : s.choose, TrM().cb_network};
    return {s.choose, over || v.state == State::Waiting ? s.new_code : s.search_again};
}

void App::DrawCableCard(NVGcontext* vg, float y) {
    const Theme& t = m_theme;
    const float w = 660, h = 112, x = (kWidth - w) / 2;
    draw::Panel(vg, t, x, y, w, h, 18);
    ui::Focus(vg, t, x, y, w, h, 18, m_time);
    AddHit(x, y, w, h, HitKind::CableCard, 0, 18);
    NVGcolor back = t.work;
    back.a = 0.15f;
    ui::FillRound(vg, x + 28, y + 24, 64, 64, 18, back);
    ui::UsbMark(vg, x + 60, y + 56, 38, t.work);
    const float tx = x + 118, room = w - 118 - 24;
    const auto line = [&](float cy, float size, NVGcolor c, const char* text) {
        const float tw = ui::TextWidth(vg, size, text);
        ui::Text(vg, tx, cy, tw > room ? size * room / tw : size, c, text);
    };
    line(y + 42, 21, t.text, TrM().cb_go);
    line(y + 72, 16, t.muted, TrM().cb_go_sub);
}

void App::DrawCablePair(NVGcontext* vg, const Link::View& v, float x, float top, float w) {
    using State = Link::State;
    const Theme& t = m_theme;
    const More& m = TrM();
    const cable::Line line = m_cable.Now();
    const bool plugged = line >= cable::Line::Plugged, found = line == cable::Line::Ready;
    ui::Text(vg, x + 26, top + 36, 22, t.text, m.cb_accept_t);
    DrawConsoleAndComputer(vg, t, x + 26, top + 48, plugged, found, m_time, true);
    const float sy = top + 278, sw = w - 60;
    if (const char* user = CableUser()) {
        char text[300];
        std::snprintf(text, sizeof(text), m.cb_lent, user);
        TextBox(vg, x + 30, sy - 8, sw, 17, t.warn, text);
        return;
    }
    if (m_cable_failed) {
        CompactError(vg, t, x + 26, sy - 14, w - 52, m.usb_failed, t.warn, "");
        return;
    }
    Step(vg, t, x + 30, sy, sw, m.cb_step_plug, !plugged, plugged, "cable-step1", m_time);
    Step(vg, t, x + 30, sy + 40, sw, m.cb_step_app, plugged && !found, found, "cable-step2", m_time);
    if (v.state == State::Waiting) {
        // the code comes up from below
        if (m_cable_code != v.code) {
            m_cable_code = v.code;
            m_cable_code_at = m_time;
        }
        const float in = ui::EaseOutBack(ui::Appear(m_cable_code_at, 0.45f));
        nvgSave(vg);
        nvgGlobalAlpha(vg, std::clamp(in, 0.f, 1.f));
        DrawPairCode(vg, v, x, w, top + 354 + 18 * (1 - in));
        nvgGlobalAlpha(vg, 1);
        nvgRestore(vg);
        char text[300];
        std::snprintf(text, sizeof(text), m.cb_accept_fmt, v.seconds_left / 60, v.seconds_left % 60);
        ui::Spinner(vg, x + 40, top + 440, 8, t.work, m_time);
        const float tw = ui::TextWidth(vg, 16, text), room = w - 64 - 22;
        ui::Text(vg, x + 60, top + 440, tw > room ? 16 * room / tw : 16, t.work, text);
    } else if (v.state == State::Asking) {
        ui::Spinner(vg, x + w / 2, top + 386, 12, t.work, m_time);
    } else if (!v.error.empty()) {
        CompactError(vg, t, x + 26, top + 350, w - 52, v.error, v.state == State::Failed ? t.err : t.warn, m.pr_todo_code);
    }
}

void App::DrawCablePill(NVGcontext* vg) {
    if (m_tab != Tab::Library || m_wizard || m_shop_active || !m_link.OverCable() || m_link.CurrentState() != Link::State::Connected) return;
    const Theme& t = m_theme;
    const More& m = TrM();
    const bool out = CableOut(), back = !out && m_time - m_cable_back_at < kBackFor;
    // the library stays in sight, dimmed
    if (const float dim = std::clamp(ui::Spring("cable-dim", out), 0.f, 1.f); dim > 0.01f && !m_detail) {
        NVGcolor c = t.bg;
        c.a = 0.5f * dim;
        nvgBeginPath(vg);
        nvgRect(vg, 0, 73, kWidth, 664 - 73);
        nvgFillColor(vg, c);
        nvgFill(vg);
    }
    if (out) {
        if (const char* user = CableUser()) {
            char text[300];
            std::snprintf(text, sizeof(text), m.cb_lent, user);
            m_cable_says = text;
        } else {
            // a computer without the app open is not a cable that is out
            m_cable_says = m_cable_failed ? m.usb_failed : m_cable.Now() == cable::Line::Plugged ? m.cb_step_app : m.cb_loose;
        }
        m_cable_says_ok = false;
    } else if (back) {
        m_cable_says = m.cb_back;
        m_cable_says_ok = true;
    }
    const float k = ui::Spring("cable-pill", out || back);
    if (k < 0.01f) return;
    const NVGcolor tone = m_cable_says_ok ? t.ok : t.warn;
    const float room = kWidth - 80, h = 58;
    const float size = std::min(17.f, 17 * (room - 88) / std::max(1.f, ui::TextWidth(vg, 17, m_cable_says.c_str())));
    const float w = ui::TextWidth(vg, size, m_cable_says.c_str()) + 88;
    // a short notice is drawn lower: the pill goes above it
    // and a long one more to the left, not over the button of the game
    const float middle = (kWidth - w) / 2, x = m_detail ? middle : std::max(40.f, std::min(middle, 868 - w)), y = (m_time < m_notice_until && !m_notice.empty() ? 526.f : 584.f) + 40 * (1 - k);
    nvgGlobalAlpha(vg, std::clamp(k, 0.f, 1.f));
    draw::Popup(vg, t, x, y, w, h, h / 2);
    ui::StrokeRound(vg, x + .5f, y + .5f, w - 1, h - 1, h / 2, tone, 1.5f);
    ui::UsbMark(vg, x + 36, y + h / 2, 30, tone);
    ui::Text(vg, x + 62, y + h / 2, size, t.text, m_cable_says.c_str());
    nvgGlobalAlpha(vg, 1);
}

} // namespace nxdock
