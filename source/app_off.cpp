// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2027 DeLFuS77
//
// The library put down (the visual test of 01/01/2027, #25): B in the Library asks whether to leave
// NXDock or only to disconnect, and with "Connect when opening" off NXDock starts this way. It
// stays paired: a button connects to it again, over the cable or over the network.
#include "app_shared.hpp"

#include <cmath>

namespace nxdock {
using namespace appui;

bool App::LinkOff(Link::State state) const {
    if (NoNetwork()) return false; // only the cable can work: its screen says so
    return state == Link::State::Off ||
           (m_connect_at >= 0 && (state == Link::State::Reconnecting || state == Link::State::Searching));
}

void App::PutDownLibrary(bool cable) {
    m_speed.Cancel();
    m_speed_kept = false;
    m_detail = false;
    m_off_at = m_time;
    m_connect_at = m_wake_at = -1;
    m_off_back = false;
    m_link.Pause(cable);
}

void App::UpdateOff(u64 down, const Link::View& v) {
    const bool connecting = v.state != Link::State::Off;
    if (down & HidNpadButton_B) {
        if (connecting) PutDownLibrary(v.cable); // not any more
        else if (m_tab == Tab::Library && !m_wizard) LeaveNxdock();
        return;
    }
    if (!(down & (HidNpadButton_A | HidNpadButton_X)) || (connecting && !(down & HidNpadButton_X))) return;
    // from the screens that come after, B comes back here
    m_off_back = true;
    m_off_cable = v.cable;
    m_pair_focus = 0;
    m_pair_moved = false;
    if (down & HidNpadButton_X) {
        m_connect_at = -1;
        m_link.Search();
    } else if (!v.cable || TakeCable()) {
        m_connect_at = m_time;
        m_link.Connect();
    }
}

void App::DrawOff(NVGcontext* vg, const Link::View& v) {
    const Theme& t = m_theme;
    const More& m = TrM();
    const auto& s = Tr();
    const bool connecting = v.state != Link::State::Off;
    // each thing comes up in turn, and a long language gets a little smaller, never cut
    const auto in = [&](int step) { return ui::EaseOutBack(ui::Appear(m_off_at + 0.06 + 0.07 * step, 0.4f)); };
    const auto part = [&](int step, const auto& draw) {
        const float k = in(step);
        nvgSave(vg);
        nvgGlobalAlpha(vg, std::clamp(k, 0.f, 1.f));
        nvgTranslate(vg, 0, 26 * (1 - k));
        draw();
        nvgRestore(vg);
        nvgGlobalAlpha(vg, 1);
    };
    const auto middle = [&](float y, float size, float room, NVGcolor c, const char* text) {
        const float w = ui::TextWidth(vg, size, text);
        ui::Text(vg, kWidth / 2, y, w > room ? size * room / w : size, c, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    };
    const auto labelled = [&](float y, float size, float room, NVGcolor c, const char* glyph, u64 mask, const char* text) {
        const float gs = size * 1.35f, w = ui::TextWidth(vg, size, text), fit = std::min(1.f, (room - gs - 14) / w);
        const float all = gs + 14 + w * fit, x = (kWidth - all) / 2;
        ui::Symbol(vg, t, x + gs / 2, y, gs, glyph, c, mask);
        ui::Text(vg, x + gs + 14, y, size * fit, c, text);
    };
    // the cable is drawn as it is: in only once it is
    const bool there = connecting && (!v.cable || m_cable.Now() >= cable::Line::Plugged);
    part(0, [&] { DrawConsoleAndComputer(vg, t, 370, 108, there, false, m_time, v.cable); });
    const std::string name = v.app_name.empty() ? std::string(s.library) : v.app_name;
    const std::string where = LibraryPlace(m_link.CurrentConfig().url) + " · " + m.of_off;
    part(1, [&] { middle(334, 26, 900, t.text, name.c_str()); });
    part(2, [&] { middle(367, 17, 900, connecting ? t.work : t.muted, connecting ? s.reconnecting : where.c_str()); });

    const float w = 460, x = (kWidth - w) / 2, y = 404, h = 104, oy = 530, oh = 60;
    part(3, [&] {
        ui::FillRound(vg, x, y, w, h, 18, connecting ? t.panel2 : t.work);
        if (connecting) {
            ui::Spinner(vg, kWidth / 2, y + h / 2, 16, t.work, m_time);
        } else {
            ui::Focus(vg, t, x, y, w, h, 18, m_time);
            labelled(y + h / 2, 23, w - 40, t.on_work, ui::glyph::A, HidNpadButton_A, m.of_connect);
        }
    });
    part(4, [&] {
        draw::Panel(vg, t, x, oy, w, oh, 14);
        labelled(oy + oh / 2, 18, w - 40, t.text, ui::glyph::X, HidNpadButton_X, m.of_other);
    });
    if (!connecting) AddHit(x, y, w, h, HitKind::LinkOn, 0, 18);
    AddHit(x, oy, w, oh, HitKind::LinkOther, 0, 14);

    std::vector<ui::Hint> hints;
    if (!connecting) hints.push_back({ui::glyph::A, m.of_connect, HidNpadButton_A});
    hints.push_back({ui::glyph::X, m.of_other, HidNpadButton_X});
    if (connecting) hints.push_back({ui::glyph::B, s.cancel, HidNpadButton_B});
    else if (m_tab == Tab::Library && !m_wizard) hints.push_back({ui::glyph::B, m.quit_go, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

} // namespace nxdock
