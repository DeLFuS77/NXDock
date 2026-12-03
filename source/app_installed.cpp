// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Installed: what this session installed (and undoing it) and the history.
#include "app_shared.hpp"

#include <string_view>

namespace nxdock {

using namespace appui;

namespace {

// What a list of the session frees, on each storage: "7.0 GB on the SD card · 4.2 GB in the internal memory".
std::string FreedText(const std::vector<SessionItem>& items) {
    const auto& s = Tr();
    u64 sd = 0, nand = 0;
    for (const auto& i : items) {
        (i.nand ? nand : sd) += i.size;
    }
    std::string out;
    char part[96];
    if (sd) {
        std::snprintf(part, sizeof(part), s.freed_sd, SizeText(sd).c_str());
        out = part;
    }
    if (nand) {
        std::snprintf(part, sizeof(part), s.freed_nand, SizeText(nand).c_str());
        out += (out.empty() ? "" : " · ") + std::string(part);
    }
    return out;
}

// A round mark before a result: a tick, an orange "!" when installed with a warning (#10), a
// cross, or nothing.
void ResultMark(NVGcontext* vg, const Theme& t, float cx, float cy, HistoryEntry::Result r, bool warned = false) {
    if (r == HistoryEntry::Result::Installed && warned) {
        WarnMark(vg, t, cx, cy);
    } else if (r == HistoryEntry::Result::Installed) {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, 9);
        nvgFillColor(vg, t.ok);
        nvgFill(vg);
        ui::CheckMark(vg, cx, cy, 10, t.panel, 2.2f);
    } else if (r == HistoryEntry::Result::Failed) {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, 9);
        nvgFillColor(vg, t.err);
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx - 3.5f, cy - 3.5f);
        nvgLineTo(vg, cx + 3.5f, cy + 3.5f);
        nvgMoveTo(vg, cx + 3.5f, cy - 3.5f);
        nvgLineTo(vg, cx - 3.5f, cy + 3.5f);
        nvgStrokeColor(vg, t.panel);
        nvgStrokeWidth(vg, 2.2f);
        nvgStroke(vg);
    } else {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, 8);
        nvgStrokeColor(vg, t.muted);
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
    }
}

// The glyphs of ZL and ZR side by side, for the hint that switches views.
const char* ViewGlyphs() {
    static const std::string glyphs = std::string(ui::glyph::ZL) + " " + ui::glyph::ZR;
    return glyphs.c_str();
}

} // namespace

void App::DrawInstalled(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    if (m_history_version != m_queue->Version()) {
        m_history = History(HistoryPath()).Load();
        m_history_version = m_queue->Version();
    }
    const int session = int(m_queue->Session().size());
    ReadConsole();
    const auto console = m_space ? m_space->Snapshot() : Space::View{};
    const auto listed = ConsoleApps(console); // its count: the games, without the shortcuts of homebrew
    const char* names[] = {TrM().ic_console, s.this_session, s.history};
    const int counts[] = {int(listed.apps.size()), session, int(m_history.size())};
    float x = 48;
    char chips[3][64];
    float chip_x[3], chip_w[3];
    for (int i = 0; i < 3; i++) {
        std::snprintf(chips[i], sizeof(chips[i]), "%s · %d", names[i], counts[i]);
        chip_x[i] = x;
        chip_w[i] = ui::Chip(vg, t, x, 92, chips[i], false);
        AddHit(x - 4, 82, chip_w[i] + 8, 54, HitKind::InstalledView, i, 27);
        x += chip_w[i] + 10;
    }
    // the pill of the view shown glides to it, as the filters of the Library (3A of the polish)
    const int on = std::clamp(m_installed_view, 0, 2);
    const float px = m_inst_chip_x.Step(chip_x[on]), pw = m_inst_chip_w.Step(chip_w[on]);
    ui::FillRound(vg, px, 92, pw, 34, 17, t.work);
    nvgSave(vg);
    nvgIntersectScissor(vg, px, 92, pw, 34);
    ui::Text(vg, chip_x[on] + chip_w[on] / 2, 109, 16, t.on_work, chips[on], NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
    // the new view comes in from the side it is on, 30 px, fading in, as a tab does
    if (m_installed_view != m_inst_view_shown) {
        if (m_inst_view_shown >= 0) {
            m_inst_view_dir = (m_installed_view - m_inst_view_shown + 3) % 3 == 1 ? 1.f : -1.f;
            m_inst_view_at = m_time;
            m_console_list_at = m_time; // the rows of the console come in one after another
        }
        m_inst_view_shown = m_installed_view;
        m_glide_inst_focus = {};
        m_glide_inst_scroll = {};
    }
    const float e = ui::EaseOut(ui::Appear(m_inst_view_at, 0.26f));
    m_view_alpha = e;
    nvgSave(vg);
    nvgGlobalAlpha(vg, e);
    if (e < 1) nvgTranslate(vg, 30 * m_inst_view_dir * (1 - e) * (1 - e), 0);
    if (m_installed_view == 0) {
        DrawConsole(vg, console);
    } else if (m_installed_view == 1) {
        DrawSession(vg);
    } else {
        DrawHistory(vg);
    }
    nvgRestore(vg);
    m_view_alpha = 1;
}

void App::DrawSession(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const auto items = m_queue->Session();
    if (items.empty()) {
        ui::EmptyState(vg, t, kWidth / 2, 300, s.session_empty, s.session_empty_hint, std::max(m_tab_at, m_inst_view_at));
        ui::HintBar(vg, t, nullptr, {{ViewGlyphs(), s.view_switch, HidNpadButton_ZR}, {ui::glyph::B, s.back, HidNpadButton_B}}, m_hint_rects);
        return;
    }
    m_installed_focus = std::clamp(m_installed_focus, 0, int(items.size()) - 1);
    const float top = 148, pitch = 72;
    const int visible = 5;
    ListArea(48, top, kWidth - 96, visible * pitch, pitch);
    const int first = std::clamp(m_installed_focus - visible + 1, 0, std::max(0, int(items.size()) - visible));
    // the list scrolls smoothly and the focus glides from row to row (2A of the polish)
    const float scroll = m_glide_inst_scroll.Step(first * pitch);
    nvgSave(vg);
    nvgScissor(vg, 0, top - 10, kWidth, visible * pitch + 4);
    const float fy = top + m_glide_inst_focus.Step(m_installed_focus * pitch) - scroll;
    ui::FillRound(vg, 48, fy, kWidth - 96, pitch - 6, ui::kRowR, t.panel2);
    ui::Focus(vg, t, 48, fy, kWidth - 96, pitch - 6, ui::kRowR, m_time);
    const int from = std::max(0, int(scroll / pitch));
    for (int r = from; r < int(items.size()) && r <= from + visible; r++) {
        const SessionItem& i = items[r];
        const float y = top + r * pitch - scroll;
        const float hy = std::max(y, top), hb = std::min(y + pitch - 6, top + visible * pitch);
        if (hb > hy) AddHit(48, hy, kWidth - 96, hb - hy, HitKind::InstalledRow, r, ui::kRowR);
        const bool gone = i.state == SessionItem::State::Removed;
        nvgGlobalAlpha(vg, (gone ? 0.5f : 1.f) * m_view_alpha);
        ui::Cover(vg, t, 62, y + 5, 56, PlaceholderColor(i.color_key), Initial(i.game).c_str(), nullptr, false, false, 9, m_covers.Get(i.cover));
        CoverLoading(vg, 62, y + 5, 56, i.cover);
        nvgSave(vg);
        nvgScissor(vg, 134, y, 540, pitch);
        ui::Text(vg, 134, y + 23, 18, t.text, i.game.c_str());
        if (i.state == SessionItem::State::Failed && !i.error.empty()) {
            ui::Text(vg, 134, y + 47, 14, t.err, ErrorTitle(i.error).c_str()); // why it could not be removed
        } else if (i.state == SessionItem::State::Installed && !i.notice.empty()) {
            ui::Text(vg, 134, y + 47, 14, t.orange, ErrorTitle(i.notice).c_str()); // installed with a warning (#10)
        } else {
            ui::Text(vg, 134, y + 47, 14, t.muted, (i.label + " · " + AsciiUpper(i.format)).c_str());
        }
        nvgRestore(vg);
        ui::Text(vg, 690, y + 33, 16, t.muted, WhereText(i.nand));
        ui::Text(vg, 930, y + 33, 16, t.muted, SizeText(i.size).c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        const std::string when = WhenText(i.when);
        const size_t space = when.rfind(' ');
        ui::Text(vg, 960, y + 33, 16, t.muted, space == std::string::npos ? when.c_str() : when.substr(space + 1).c_str());
        const float ry = y + 33;
        switch (i.state) {
            case SessionItem::State::Installed: {
                const float w = ui::TextWidth(vg, 15, s.res_installed);
                const bool warned = !i.notice.empty();
                ui::Text(vg, 1218, ry, 15, warned ? t.orange : t.ok, s.res_installed, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                ResultMark(vg, t, 1218 - w - 14, ry, HistoryEntry::Result::Installed, warned);
                break;
            }
            case SessionItem::State::Removing: {
                const float w = ui::TextWidth(vg, 15, s.removing);
                ui::Text(vg, 1218, ry, 15, t.work, s.removing, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                ui::Spinner(vg, 1218 - w - 16, ry, 8, t.work, m_time);
                break;
            }
            case SessionItem::State::Removed:
                ui::Text(vg, 1218, ry, 15, t.muted, s.removed, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                break;
            case SessionItem::State::Failed:
                ui::Text(vg, 1218, ry, 15, t.err, s.remove_failed, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                break;
        }
        nvgGlobalAlpha(vg, m_view_alpha);
    }
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, kWidth - 38, top, visible * pitch - 6, scroll, visible * pitch, float(items.size()) * pitch, "session");

    // Undo all, below the list
    std::vector<SessionItem> left;
    for (const auto& i : items) {
        if (Undoable(i)) left.push_back(i);
    }
    const float by = 520, bh = 72;
    Panel(vg, t, 48, by, kWidth - 96, bh, 14);
    if (!left.empty()) {
        char text[256];
        std::snprintf(text, sizeof(text), s.undo_bar, FreedText(left).c_str());
        const float bw = ui::TextWidth(vg, 18, s.undo_all) + 76, bx = kWidth - 48 - 16 - bw;
        nvgSave(vg);
        nvgScissor(vg, 70, by, bx - 90, bh);
        ui::Text(vg, 70, by + bh / 2, 16, t.muted, text);
        nvgRestore(vg);
        ui::FillRound(vg, bx, by + 12, bw, bh - 24, 12, t.work);
        ui::Text(vg, bx + 22, by + bh / 2 + 1, 24, t.on_work, ui::glyph::Y, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        ui::Text(vg, bx + 54, by + bh / 2, 18, t.on_work, s.undo_all);
        m_hint_rects.push_back({bx, by + 4, bw, bh - 8, HidNpadButton_Y});
    } else {
        ui::Text(vg, 70, by + bh / 2, 16, t.muted, m_queue->Undoing() ? s.removing : s.session_empty_hint);
    }

    std::vector<ui::Hint> hints;
    if (Undoable(items[m_installed_focus])) {
        hints.push_back({ui::glyph::X, s.remove_this, HidNpadButton_X});
    }
    hints.push_back({ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus}); // Undo all among them, as its button (Y)
    hints.push_back({ViewGlyphs(), s.view_switch, HidNpadButton_ZR});
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::DrawHistory(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    if (m_history.empty()) {
        ui::EmptyState(vg, t, kWidth / 2, 300, s.history_empty, s.history_empty_hint, std::max(m_tab_at, m_inst_view_at));
        ui::HintBar(vg, t, nullptr, {{ViewGlyphs(), s.view_switch, HidNpadButton_ZR}, {ui::glyph::B, s.back, HidNpadButton_B}}, m_hint_rects);
        return;
    }
    // the summary: how many installed, how much, how fast
    int installed = 0;
    u64 bytes = 0;
    double seconds = 0, best = 0;
    for (const auto& e : m_history) {
        if (e.result != HistoryEntry::Result::Installed) continue;
        installed++;
        bytes += e.size;
        seconds += e.seconds;
        best = std::max(best, e.Speed());
    }
    char part[96];
    float sx = 50;
    const auto summary = [&](const char* value, const char* rest, bool value_first) {
        if (value_first) {
            sx = ui::Text(vg, sx, 152, 16, t.text, value) + 6;
            sx = ui::Text(vg, sx, 152, 16, t.muted, rest) + 26;
        } else {
            sx = ui::Text(vg, sx, 152, 16, t.muted, rest) + 6;
            sx = ui::Text(vg, sx, 152, 16, t.text, value) + 26;
        }
    };
    std::snprintf(part, sizeof(part), s.hist_installed, installed);
    ui::Text(vg, sx, 152, 16, t.text, part);
    sx += ui::TextWidth(vg, 16, part) + 26;
    std::snprintf(part, sizeof(part), s.hist_total, SizeText(bytes).c_str());
    ui::Text(vg, sx, 152, 16, t.text, part);
    sx += ui::TextWidth(vg, 16, part) + 26;
    if (seconds > 0.5) {
        summary(SpeedText(double(bytes) / seconds / (1024.0 * 1024.0)).c_str(), s.hist_avg, false);
        summary(SpeedText(best).c_str(), s.hist_best, false);
    }

    // the columns
    const float top = 178;
    const float c_date = 62, c_cover = 186, c_name = 242, c_where = 662, c_size = 830, c_time = 912, c_speed = 1026, c_result = 1050;
    ui::Text(vg, c_date, top, 13, t.muted, s.col_date);
    ui::Text(vg, c_name, top, 13, t.muted, s.col_game);
    ui::Text(vg, c_where, top, 13, t.muted, s.col_where);
    ui::Text(vg, c_size, top, 13, t.muted, s.col_size, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    ui::Text(vg, c_time, top, 13, t.muted, s.col_time, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    ui::Text(vg, c_speed, top, 13, t.muted, s.col_speed, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    ui::Text(vg, c_result, top, 13, t.muted, s.col_result);

    m_installed_focus = std::clamp(m_installed_focus, 0, int(m_history.size()) - 1);
    const float list_top = 196, pitch = 64;
    const int visible = 7;
    ListArea(48, list_top, kWidth - 96, visible * pitch, pitch);
    const int first = std::clamp(m_installed_focus - visible + 1, 0, std::max(0, int(m_history.size()) - visible));
    // the list scrolls smoothly and the focus glides from row to row (2A of the polish)
    const float scroll = m_glide_inst_scroll.Step(first * pitch);
    const float fy = list_top + m_glide_inst_focus.Step(m_installed_focus * pitch) - scroll;
    HistoryCovers();
    nvgSave(vg);
    nvgScissor(vg, 0, list_top - 10, kWidth, visible * pitch + 4);
    ui::FillRound(vg, 48, fy, kWidth - 96, pitch - 6, ui::kRowR, t.panel2);
    ui::Focus(vg, t, 48, fy, kWidth - 96, pitch - 6, ui::kRowR, m_time);
    const int from = std::max(0, int(scroll / pitch));
    for (int r = from; r < int(m_history.size()) && r <= from + visible; r++) {
        const HistoryEntry& e = m_history[r];
        const float y = list_top + r * pitch - scroll, cy = y + pitch / 2 - 3;
        if (r > from && r != m_installed_focus && r - 1 != m_installed_focus) {
            nvgBeginPath(vg);
            nvgRect(vg, 58, y - 3, kWidth - 116, 1);
            nvgFillColor(vg, t.line);
            nvgFill(vg);
        }
        const float hy = std::max(y, list_top), hb = std::min(y + pitch - 6, list_top + visible * pitch);
        if (hb > hy) AddHit(48, hy, kWidth - 96, hb - hy, HitKind::InstalledRow, r, ui::kRowR);
        ui::Text(vg, c_date, cy, 15, t.muted, WhenText(e.when).c_str());
        // its cover when the cache already holds it (nothing is fetched for the history), else its initial
        const int image = size_t(r) < m_history_cover.size() ? m_covers.Peek(m_history_cover[size_t(r)]) : 0;
        ui::Cover(vg, t, c_cover, cy - 22, 44, PlaceholderColor(e.game), Initial(e.game).c_str(), nullptr, false, false, 8, image);
        nvgSave(vg);
        nvgScissor(vg, c_name, y, c_where - c_name - 16, pitch);
        ui::Text(vg, c_name, cy - 10, 16, t.text, e.game.c_str());
        // installed with a warning keeps it where a failure keeps why (#10)
        const bool warned = e.result == HistoryEntry::Result::Installed && !e.error.empty();
        if (e.result == HistoryEntry::Result::Failed && !e.error.empty()) {
            ui::Text(vg, c_name, cy + 12, 13, t.err, ErrorTitle(e.error).c_str());
        } else if (warned) {
            ui::Text(vg, c_name, cy + 12, 13, t.orange, ErrorTitle(e.error).c_str());
        } else {
            ui::Text(vg, c_name, cy + 12, 13, t.muted, (e.label + " · " + AsciiUpper(e.format)).c_str());
        }
        nvgRestore(vg);
        ui::Text(vg, c_where, cy, 15, t.muted, e.nand ? s.internal_short : "SD");
        ui::Text(vg, c_size, cy, 15, t.muted, SizeText(e.size).c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        const bool done = e.result == HistoryEntry::Result::Installed;
        ui::Text(vg, c_time, cy, 15, t.muted, e.seconds > 0 && e.result != HistoryEntry::Result::Removed ? ShortDuration(e.seconds).c_str() : "—",
                 NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        ui::Text(vg, c_speed, cy, 15, t.muted, done ? SpeedText(e.Speed()).c_str() : "—", NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        ResultMark(vg, t, c_result + 9, cy, e.result, warned);
        nvgSave(vg);
        nvgScissor(vg, c_result + 24, y, 1232 - c_result - 24, pitch);
        ui::Text(vg, c_result + 26, cy, 15, warned ? t.orange : ResultColor(t, e.result), ResultText(e.result));
        nvgRestore(vg);
    }
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, kWidth - 38, list_top, visible * pitch - 6, scroll, visible * pitch, float(m_history.size()) * pitch, "history");
    ui::HintBar(vg, t, nullptr,
                {{ui::glyph::A, s.details, HidNpadButton_A}, {ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus},
                 {ViewGlyphs(), s.view_switch, HidNpadButton_ZR}, {ui::glyph::B, s.back, HidNpadButton_B}},
                m_hint_rects);
}

void App::HistoryCovers() {
    // the cover of each game of the history, by its name in the library: worked out again only when
    // the history or the games change; the images themselves are only looked up in the cache
    if (m_history_cover_epoch == m_games_epoch && m_history_cover_version == m_history_version && m_history_cover.size() == m_history.size()) {
        return;
    }
    m_history_cover_epoch = m_games_epoch;
    m_history_cover_version = m_history_version;
    std::map<std::string_view, const std::string*> by_name;
    for (const auto& h : m_history) by_name.emplace(h.game, nullptr);
    for (const auto& g : m_games) {
        const auto it = by_name.find(g.name);
        if (it != by_name.end() && !it->second && !g.cover.empty()) it->second = &g.cover;
    }
    m_history_cover.assign(m_history.size(), {});
    for (size_t i = 0; i < m_history.size(); i++) {
        const auto it = by_name.find(m_history[i].game);
        if (it != by_name.end() && it->second) m_history_cover[i] = *it->second;
    }
}

void App::AskUndo(std::vector<int> jobs) {
    if (m_queue->Busy() || m_queue->Undoing()) {
        Notice(Tr().undo_wait_queue);
        return;
    }
    OpenDialog(DialogKind::Undo);
    m_dialog.undo = std::move(jobs);
}

void App::UpdateInstalled(u64 down, u64 held) {
    if (down & (HidNpadButton_ZL | HidNpadButton_ZR)) {
        m_installed_view = (m_installed_view + ((down & HidNpadButton_ZR) ? 1 : 2)) % 3;
        m_installed_focus = 0;
        m_console_app = 0;
        return;
    }
    if (m_installed_view == 0) {
        UpdateConsole(down, held);
        return;
    }
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_installed_focus > 0) m_installed_focus--;
    if (Repeat(down, held, HidNpadButton_AnyDown)) m_installed_focus++; // clamped when drawn
    if (m_installed_view == 1) {
        const auto items = m_queue->Session();
        if (items.empty()) {
            return;
        }
        m_installed_focus = std::clamp(m_installed_focus, 0, int(items.size()) - 1);
        const SessionItem& item = items[m_installed_focus];
        if ((down & HidNpadButton_X) && Undoable(item)) {
            AskUndo({item.job});
        }
        if ((down & HidNpadButton_Y) && std::any_of(items.begin(), items.end(), Undoable)) {
            AskUndo({});
        }
    } else {
        if (m_history.empty()) {
            return;
        }
        m_installed_focus = std::clamp(m_installed_focus, 0, int(m_history.size()) - 1);
        if (down & HidNpadButton_A) {
            OpenDialog(DialogKind::HistoryInfo);
            m_dialog.entry = m_installed_focus;
            m_dialog.single = true;
        }
    }
}

bool CanUndo(const SessionItem& item) { return Undoable(item); }

} // namespace nxdock
