// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Waking the computer of the library (option A of the visual test of 13/12): when the library it
// is paired with does not answer and the app told its MAC address, the card of the error offers
// "Wake the PC" (Y, or a touch). NXDock sends the magic packet, asks the library again every few
// seconds for a minute, and says so when it answers; if it never does, it says what to check.
#include "app_shared.hpp"

#include "log.hpp"
#include "wake.hpp"

#include <cmath>

namespace nxdock {
namespace {

constexpr double kWakeWait = 60, kWakeEvery = 5;

} // namespace

bool App::WakeForLink(Link::State state) const {
    if (m_wake_mac.empty() || m_wifi == -1 || m_link.OverCable()) return false;
    return state == Link::State::Offline ||
           (m_wake_at >= 0 && (state == Link::State::Reconnecting || state == Link::State::Searching));
}

bool App::WakeForLibrary() {
    if (m_wake_mac.empty() || m_shop_active || !m_games.empty() || m_link.OverCable()) return false;
    const Catalog::State state = m_catalog.GetState();
    return (state == Catalog::State::Failed && m_catalog.Unreachable()) || (m_wake_at >= 0 && state == Catalog::State::Loading);
}

void App::StartWake() {
    if (m_wake_at >= 0 || m_wake_mac.empty()) return;
    m_wake_at = m_time;
    m_wake_retry_at = m_time + kWakeEvery;
    m_wake_failed = false;
    log_write("[NXDock] waking the computer of the library\n");
    // four datagrams, at once; sent again each time the library is asked again (StepWake), for a
    // card that misses the first
    wake::Send(m_wake_mac);
}

void App::StepWake() {
    if (m_wake_at < 0) return;
    const Link::State link = m_link.CurrentState();
    const Catalog::State cat = m_catalog.GetState();
    if (link == Link::State::Connected && (cat == Catalog::State::Ready || !m_games.empty())) {
        m_wake_at = -1;
        NoticeOk(TrM().wk_done);
        return;
    }
    if (m_time - m_wake_at >= kWakeWait) {
        m_wake_at = -1;
        m_wake_failed = true;
        return;
    }
    if (m_time < m_wake_retry_at) return;
    m_wake_retry_at = m_time + kWakeEvery;
    wake::Send(m_wake_mac);
    if (link == Link::State::Offline) {
        m_link.Reconnect();
    } else if (link == Link::State::Connected && cat == Catalog::State::Failed) {
        const Config c = m_link.CurrentConfig();
        m_catalog.Load(c.url, c.key);
    }
}

bool App::UpdateWake(u64 down, bool library) {
    if (down & HidNpadButton_Y) StartWake();
    if (down & HidNpadButton_X) {
        m_wake_at = -1;
        m_wake_failed = false;
        if (library) {
            const Config c = m_link.CurrentConfig();
            m_catalog.Load(c.url, c.key);
        } else {
            m_link.Search();
        }
    }
    if ((down & HidNpadButton_B) && m_tab == Tab::Library && !m_wizard) LeaveNxdock();
    return true;
}

void App::DrawWake(NVGcontext* vg, bool library) {
    const Theme& t = m_theme;
    const More& m = TrM();
    const auto& s = Tr();
    const bool waking = m_wake_at >= 0;
    const float cw = 660, cx = kWidth / 2, x = cx - cw / 2, y = 150, ch = 360;
    ui::FillRound(vg, x, y, cw, ch, 18, t.panel);
    ui::StrokeRound(vg, x + .5f, y + .5f, cw - 1, ch - 1, 18, t.line, 1);

    // the computer, asleep (grey, z) or being called (waves out of it)
    const float px = cx - 42, py = y + 36, pw = 84, ph = 58;
    if (waking && !ui::Still()) {
        for (int i = 0; i < 3; i++) {
            const float k = float(std::fmod((m_time - m_wake_at) / 1.6 + i / 3.0, 1.0));
            nvgBeginPath(vg);
            nvgCircle(vg, cx, py + ph / 2, 36 + 32 * k); // stops short of the title
            nvgStrokeColor(vg, nvgTransRGBAf(t.work, 0.7f * (1 - k)));
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
        }
    }
    const NVGcolor pc = waking ? t.work : t.muted;
    ui::FillRound(vg, px, py, pw, ph, 8, t.panel2);
    ui::StrokeRound(vg, px, py, pw, ph, 8, pc, 3);
    ui::FillRound(vg, cx - 14, py + ph + 4, 28, 8, 3, pc);
    if (!waking) ui::Text(vg, px + pw + 8, py - 2, 20, t.muted, "z", NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);

    ui::Text(vg, cx, y + 140, 24, t.text, m.le_reach_t, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgSave(vg);
    nvgFontFace(vg, "ui");
    nvgFontSize(vg, 16);
    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
    nvgTextLineHeight(vg, 1.3f);
    nvgFillColor(vg, m_wake_failed && !waking ? t.warn : t.muted);
    nvgTextBox(vg, x + 40, y + 164, cw - 80, m_wake_failed && !waking ? m.wk_failed : m.wk_hint, nullptr);
    nvgRestore(vg);

    // the two buttons, 56 px high for a finger
    const float bh = 56, by = y + ch - 40 - bh, bw1 = 260, bw2 = 220, gap = 16;
    const float bx1 = cx - (bw1 + gap + bw2) / 2, bx2 = bx1 + bw1 + gap;
    ui::FillRound(vg, bx1, by, bw1, bh, bh / 2, waking ? t.panel2 : t.work);
    AddHit(bx1, by, bw1, bh, HitKind::WakeButton);
    if (waking) {
        const int secs = int(m_time - m_wake_at);
        char line[96];
        std::snprintf(line, sizeof(line), m.wk_waiting_fmt, secs);
        ui::Spinner(vg, bx1 + 30, by + bh / 2, 8, t.work, m_time);
        ui::Text(vg, bx1 + 50, by + bh / 2, 17, t.text, line, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        ui::Progress(vg, t, x + 150, by + bh + 14, cw - 300, 5, float((m_time - m_wake_at) / kWakeWait), t.work, m_time);
    } else {
        ui::Symbol(vg, t, bx1 + 32, by + bh / 2, 22, ui::glyph::Y, t.on_work, HidNpadButton_Y);
        ui::Text(vg, bx1 + 54, by + bh / 2, 18, t.on_work, m.wk_go, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    }
    ui::FillRound(vg, bx2, by, bw2, bh, bh / 2, t.panel2);
    ui::StrokeRound(vg, bx2 + .5f, by + .5f, bw2 - 1, bh - 1, bh / 2, t.line, 1);
    AddHit(bx2, by, bw2, bh, HitKind::WakeRetry);
    const char* retry = library ? s.retry : s.search_again;
    ui::Symbol(vg, t, bx2 + 30, by + bh / 2, 22, ui::glyph::X, t.text, HidNpadButton_X);
    ui::Text(vg, bx2 + 50, by + bh / 2, 17, t.text, retry, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);

    if (m_tab == Tab::Library && !m_wizard) {
        ui::HintBar(vg, t, nullptr,
                    {{ui::glyph::Y, m.wk_go, HidNpadButton_Y}, {ui::glyph::X, retry, HidNpadButton_X}, {ui::glyph::B, m.quit_go, HidNpadButton_B}},
                    m_hint_rects);
    } else {
        ui::HintBar(vg, t, nullptr, {{ui::glyph::Y, m.wk_go, HidNpadButton_Y}, {ui::glyph::X, retry, HidNpadButton_X}}, m_hint_rects);
        HomeToLeave(vg); // as on the screen without network (#19)
    }
}

} // namespace nxdock
