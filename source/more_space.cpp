// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Space and dumps (8A of the visual test of phases 9 to 15): the SD card and the internal memory
// as bars, and six actions, each with what it frees. Archive, move and dump choose from a list
// of what is installed; every action asks first, the internal memory always.
#include "app.hpp"

#include "console_order.hpp"

#include "draw.hpp"
#include "history.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"
#include "i18n_tools.hpp"
#include "sdcheck_nx.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>

namespace nxdock {
namespace {

std::string Clean(std::string s) {
    for (auto& c : s) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = ' ';
    }
    return s;
}

void Bar(NVGcontext* vg, const Theme& t, float x, float y, float w, long long free_b, long long total_b) {
    ui::FillRound(vg, x, y, w, 18, 9, t.panel2);
    if (total_b > 0 && free_b >= 0) {
        const float used = float(double(total_b - free_b) / double(total_b));
        NVGcolor c = t.muted;
        c.a = 0.45f;
        ui::FillRound(vg, x, y, std::max(18.f, w * used), 18, 9, c);
    }
    ui::StrokeRound(vg, x + .5f, y + .5f, w - 1, 17, 9, t.line, 1);
}

} // namespace

namespace {

std::string FirstLetter(const std::string& name) {
    for (unsigned char c : name) {
        if (std::isalpha(c)) return std::string(1, char(std::toupper(c)));
        if (std::isdigit(c)) return "#";
        if (c >= 0x80) return std::string(1, char(c)); // a name in another script: its own group
    }
    return "#";
}

} // namespace

namespace {

// Names compared as a person reads them: without case.
bool NameBefore(const std::string& a, const std::string& b) {
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; i++) {
        const int x = std::tolower((unsigned char)a[i]), y = std::tolower((unsigned char)b[i]);
        if (x != y) return x < y;
    }
    return a.size() < b.size();
}

} // namespace

void App::SortPickRows(const Space::View& v) {
    if (m_pick_rows.empty()) return;
    std::vector<size_t> order(m_pick_rows.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    const auto name = [&](size_t i) -> const std::string& { return v.apps[size_t(m_pick_rows[i].first)].name; };
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (name(a) != name(b)) return NameBefore(name(a), name(b));
        return m_pick_rows[a].second < m_pick_rows[b].second;
    });
    bool same = true;
    for (size_t i = 0; i < order.size(); i++) same &= order[i] == i;
    if (same) return;
    const auto focused = m_pick_rows[size_t(std::clamp(m_pick_focus, 0, int(m_pick_rows.size()) - 1))];
    std::vector<std::pair<int, int>> rows;
    std::vector<char> marks;
    for (size_t i : order) {
        rows.push_back(m_pick_rows[i]);
        marks.push_back(m_pick_marks[i]);
    }
    m_pick_rows = std::move(rows);
    m_pick_marks = std::move(marks);
    for (size_t i = 0; i < m_pick_rows.size(); i++) {
        if (m_pick_rows[i] == focused) m_pick_focus = int(i);
    }
}

int App::ListJump(const std::vector<std::string>& names, int focus, int dir) {
    if (names.empty()) return focus;
    focus = std::clamp(focus, 0, int(names.size()) - 1);
    const std::string here = FirstLetter(names[size_t(focus)]);
    int i = focus;
    if (dir > 0) {
        while (i < int(names.size()) - 1 && FirstLetter(names[size_t(i)]) == here) i++;
    } else {
        // to the start of this letter, or of the one before when at its start already
        while (i > 0 && FirstLetter(names[size_t(i - 1)]) == here) i--;
        if (i == focus && i > 0) {
            const std::string before = FirstLetter(names[size_t(i - 1)]);
            i--;
            while (i > 0 && FirstLetter(names[size_t(i - 1)]) == before) i--;
        }
    }
    m_list_letter = FirstLetter(names[size_t(i)]);
    m_list_letter_at = m_time;
    return i;
}

void App::DrawListLetter(NVGcontext* vg, float cx, float cy) {
    const double age = m_time - m_list_letter_at;
    if (age > 0.7 || m_list_letter.empty()) return;
    const Theme& t = m_theme;
    const float a = float(age < 0.5 ? 1.0 : 1.0 - (age - 0.5) / 0.2);
    const float k = ui::Still() ? 1.f : ui::EaseOutBack(std::min(1.f, float(age / 0.18)));
    nvgSave(vg);
    nvgGlobalAlpha(vg, a);
    const float s = 120 * k;
    ui::FillRound(vg, cx - s / 2, cy - s / 2, s, s, 24 * k, t.work);
    ui::Text(vg, cx, cy + 2, 72 * k, t.on_work, m_list_letter.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgRestore(vg);
}

unsigned long long App::QueueNeedsOnSd() {
    if (!m_queue) return 0;
    unsigned long long need = 0;
    // drawn on every frame of Space: the copy of the queue seen this frame (SeeQueue)
    for (const auto& j : QueueJobs()) {
        if (!j.nand && (j.state == InstallJob::State::Waiting || j.state == InstallJob::State::Running)) need += j.size + 64ull * 1024 * 1024;
    }
    return need;
}

void App::OpenSpace() {
    if (!m_space) m_space = std::make_unique<Space>();
    m_space->StartScan();
    m_space_mode = 0;
    m_more = MoreScreen::Space;
}

void App::OpenPicker(int kind) {
    const auto v = m_space->Snapshot();
    m_pick_kind = kind;
    m_pick_rows.clear();
    for (int i = 0; i < int(v.apps.size()); i++) {
        const auto& a = v.apps[size_t(i)];
        if (a.archived) continue;
        if (!m_ui.show_shortcuts && IsShortcut(a)) continue; // games only, as In the console
        if (kind == 2) {
            for (int c = 0; c < int(a.contents.size()); c++) m_pick_rows.push_back({i, c});
        } else {
            m_pick_rows.push_back({i, -1});
        }
    }
    m_pick_marks.assign(m_pick_rows.size(), 0);
    if (kind == 2) {
        // what the library has, to say it beside each content, and the titles whose only ticket is
        // personal: their dump starts only on this console (C of the visual test of 13/12)
        m_lib_have.clear();
        if (!m_shop_active) // with a shop open, the games are the shop's
            for (const auto& g : m_games)
                for (const auto& f : g.files) m_lib_have.insert({f.title_id, f.version});
        m_personal_titles.clear();
        std::vector<TicketId> tickets;
        ListTickets(tickets);
        std::set<u64> common;
        for (const auto& t : tickets) (t.personal ? m_personal_titles : common).insert(TitleOfRights(t.rights));
        for (const u64 id : common) m_personal_titles.erase(id);
    }
    m_pick_focus = m_pick_first = 0;
    m_list_at = m_time;
    m_glide_list = {};
    m_plan_head.clear();
    m_space_mode = 1;
}

void App::OpenPlanner() {
    const More& m = TrM();
    const auto v = m_space->Snapshot();
    const unsigned long long need = QueueNeedsOnSd();
    const long long free_b = v.storage.sd_free;
    if (free_b < 0 || need <= u64(free_b)) {
        Notice(m.a_plan_fits);
        return;
    }
    const unsigned long long missing = need - u64(free_b);
    OpenPicker(0);
    const auto plan = PlanArchive(v.apps, missing, false);
    for (size_t r = 0; r < m_pick_rows.size(); r++) {
        if (std::find(plan.begin(), plan.end(), m_pick_rows[r].first) != plan.end()) m_pick_marks[r] = 1;
    }
    char head[200];
    std::snprintf(head, sizeof(head), m.plan_head_fmt, draw::Size(need).c_str(), draw::Size(missing).c_str());
    m_plan_head = head;
}

void App::FollowSpace() {
    if (!m_space) return;
    const auto& v = SpaceNow();
    if (v.finished == m_space_finished) return;
    m_space_finished = v.finished;
    if (v.last == Space::Task::Scan) return;
    const More& m = TrM();
    if (!v.error.empty()) {
        if (v.last == Space::Task::Remove) {
            if (m_queue) m_queue->ReadInstalledAgain(); // part of it may be gone
            m_console_done.clear();
            m_console_done_ids.clear();
            m_console_rm_stop = false;
            m_console_done_text.clear();
            m_console_removing.clear();
        }
        OpenDialog(DialogKind::VaultError);
        m_dialog.single = true;
        m_dialog.from = v.error;
        m_dialog.text = m.t_space;
        return;
    }
    switch (v.last) {
        case Space::Task::Clean: NoticeOk(m.done_clean); break;
        case Space::Task::Archive: NoticeOk(m.done_archive); break;
        case Space::Task::Move: NoticeOk(m.done_move); break;
        case Space::Task::Dump: NoticeOk(m.done_dump); break;
        case Space::Task::Home: {
            // how many came back on the HOME menu (1A); one the console turned down is offered again
            char text[200];
            std::snprintf(text, sizeof(text), m.hb_done_fmt, v.home_done, v.home_total);
            if (v.home_done == v.home_total) NoticeOk(text);
            else Notice(text);
            m_console_hidden = false;
            break;
        }
        case Space::Task::Tickets: {
            // how many went, and where their copies are (6A); the list is read again
            char text[300];
            std::snprintf(text, sizeof(text), m.tk_done_fmt, v.tickets_done);
            std::string said = text;
            if (v.tickets_kept) {
                std::snprintf(text, sizeof(text), m.tk_kept_fmt, v.tickets_kept);
                said += std::string(" \xC2\xB7 ") + text;
            }
            if (v.tickets_kept) Notice(said);
            else NoticeOk(said);
            if (m_space_mode == 4) {
                OpenTickets();
                return;
            }
            break;
        }
        case Space::Task::Remove: {
            const bool stopped = v.remove_cancelled && m_console_done_ids.size() == m_console_done.size();
            if (stopped) {
                // Cancel: how many went, which were not touched (still marked); in the history only
                // those that went
                std::vector<HistoryEntry> went;
                std::string names;
                int left = 0;
                for (size_t i = 0; i < m_console_done.size(); i++) {
                    const auto app = m_console_done_ids[i];
                    if (std::find(v.removed_done.begin(), v.removed_done.end(), app) != v.removed_done.end()) {
                        went.push_back(m_console_done[i]);
                        continue;
                    }
                    m_console_picked.insert(app);
                    if (left < 3) names += (left ? m.ic_list_sep : "") + m_console_done[i].game;
                    left++;
                }
                if (left > 3) {
                    char more[64];
                    std::snprintf(more, sizeof(more), Tr().more_count, left - 3);
                    names += std::string(" ") + more;
                }
                m_console_done = std::move(went);
                char text[600];
                std::snprintf(text, sizeof(text), m.ic_rm_stopped_fmt, int(v.removed_done.size()), int(m_console_done_ids.size()), left, names.c_str());
                OpenDialog(DialogKind::RemoveStopped);
                m_dialog.single = true;
                m_dialog.text = text;
            } else {
                NoticeOk(m_console_done_text.empty() ? std::string(m.ic_done_remove) : m_console_done_text);
            }
            m_console_rm_stop = false;
            m_console_done_ids.clear();
            // a line "Removed" for each in the history
            if (!m_console_done.empty()) {
                History h(HistoryPath());
                for (const auto& e : m_console_done) h.Append(e);
                m_history_version = ~0u;
            }
            m_console_done.clear();
            m_console_done_text.clear();
            m_console_removing.clear();
            if (m_queue) m_queue->ReadInstalledAgain(); // the Library knows it is not there any more
            break;
        }
        default: break;
    }
    m_space_mode = 0;
    m_sd_checked = -100;
}

void App::DrawSpace(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    FollowSpace();
    const auto& v = SpaceNow();
    if (m_space_mode == 1) {
        DrawPicker(vg, v);
        return;
    }
    if (m_space_mode == 2 && m_sdcheck) {
        DrawSdCheck(vg);
        return;
    }
    if (m_space_mode == 3 && m_compress) {
        DrawCompress(vg);
        return;
    }
    if (m_space_mode == 4) {
        DrawTickets(vg);
        return;
    }
    const float lx = 48, rx = 664, cw = 568;
    char line[200];
    std::snprintf(line, sizeof(line), m.sp_sd_fmt, v.storage.sd_free >= 0 ? draw::Size(u64(v.storage.sd_free)).c_str() : m.pc_unknown,
                  v.storage.sd_total >= 0 ? draw::Size(u64(v.storage.sd_total)).c_str() : m.pc_unknown);
    draw::Section(vg, t, lx, 100, line);
    Bar(vg, t, lx, 114, cw, v.storage.sd_free, v.storage.sd_total);
    std::snprintf(line, sizeof(line), m.sp_nand_fmt, v.storage.nand_free >= 0 ? draw::Size(u64(v.storage.nand_free)).c_str() : m.pc_unknown,
                  v.storage.nand_total >= 0 ? draw::Size(u64(v.storage.nand_total)).c_str() : m.pc_unknown);
    draw::Section(vg, t, lx, 154, line);
    Bar(vg, t, lx, 168, cw, v.storage.nand_free, v.storage.nand_total);

    // the six actions, each with what it frees or needs
    const unsigned long long need = QueueNeedsOnSd();
    std::string sub[9], right[9];
    char text[200];
    // what deleted games left, and the installs left half done
    std::snprintf(text, sizeof(text), m.cl_sub_fmt, v.leftovers.contents + v.leftovers.addons + v.leftovers.tickets, v.leftovers.placeholders);
    sub[0] = v.scanned ? text : m.scanning;
    right[0] = v.scanned ? draw::Size(v.leftovers.bytes) : "";
    sub[1] = m.a_archive_sub;
    right[1] = m.choose_word;
    sub[2] = m.a_move_sub;
    right[2] = m.choose_word;
    if (v.storage.sd_free >= 0 && need > u64(v.storage.sd_free)) {
        std::snprintf(text, sizeof(text), m.a_plan_sub_fmt, draw::Size(need).c_str(), draw::Size(need - u64(v.storage.sd_free)).c_str());
        sub[3] = text;
    } else {
        sub[3] = m.a_plan_fits;
    }
    right[3] = "";
    sub[4] = v.card ? m.a_card_sub : m.a_card_none;
    sub[5] = m.a_dump_sub;
    right[5] = m.choose_word;
    const auto sd = m_sdcheck ? m_sdcheck->Snapshot() : SdChecker::View{};
    if (sd.running) {
        std::snprintf(text, sizeof(text), m.sd_running_fmt, sd.bytes ? int(100.0 * double(sd.bytes_done) / double(sd.bytes)) : 0);
        sub[6] = text;
    } else {
        sub[6] = m.sd_action_sub;
    }
    sub[7] = m.cz_action_sub;
    // the tickets (6A): how many, and how many without their game
    if (v.scanned && v.tickets_all >= 0) {
        std::snprintf(text, sizeof(text), m.tk_sub_fmt, v.tickets_all, v.leftovers.tickets);
        sub[8] = text;
    } else {
        sub[8] = v.scanned ? "" : m.scanning;
    }
    const char* titles[9] = {m.a_clean, m.a_archive, m.a_move, m.a_plan, m.a_card, m.a_dump, m.sd_action, m.cz_action, m.tk_tile};
    // Space: six actions, three on each side; the dumps (their own tile): two, on the left
    const std::vector<int> shown = m_space_dumps ? std::vector<int>{4, 5} : std::vector<int>{0, 1, 2, 3, 6, 7, 8};
    if (std::find(shown.begin(), shown.end(), m_space_focus) == shown.end()) m_space_focus = shown.front();
    for (int k = 0; k < int(shown.size()); k++) {
        const int i = shown[size_t(k)];
        const bool left = m_space_dumps || k < 3;
        const float x = left ? lx : rx, y = left ? 222 + (k % 3) * 78 : 100 + (k - 3) * 78;
        draw::Panel(vg, t, x, y, cw, 66, 12);
        if (i == m_space_focus) ui::Focus(vg, t, x, y, cw, 66, 12, m_time);
        AddHit(x, y, cw, 66, HitKind::SpaceAction, i);
        const bool off = (i == 4 && !v.card) || (i == 0 && v.scanned && !v.leftovers.Any());
        nvgGlobalAlpha(vg, off ? 0.5f : 1.f);
        DrawTileIcon(vg, i == 0 ? 6 : i == 1 ? 4 : i == 2 ? 5 : i == 3 ? 5 : i == 4 ? 0 : i == 5 ? 1 : i == 6 ? 0 : i == 8 ? 6 : 5, x + 18, y + 33);
        ui::Text(vg, x + 70, y + 24, 17, t.text, titles[i]);
        nvgSave(vg);
        nvgScissor(vg, x + 70, y + 34, cw - 190, 30);
        // tickets without their game in orange (6A)
        ui::Text(vg, x + 70, y + 46, 14, i == 8 && v.leftovers.tickets > 0 ? t.orange : t.muted, sub[i].c_str());
        nvgRestore(vg);
        ui::Text(vg, x + cw - 18, y + 33, 15, t.muted, right[i].c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgGlobalAlpha(vg, 1.f);
    }
    if (m_space_dumps) draw::Box(vg, rx, 108, cw, 15, t.muted, m.dumps_note);

    // the console being read: how far (a long while with many games)
    if ((v.task == Space::Task::Scan && v.total) || v.names_total) {
        const bool names = v.task != Space::Task::Scan;
        draw::Panel(vg, t, lx, 572, kWidth - 96, 70, 12);
        std::snprintf(text, sizeof(text), names ? m.sp_names_fmt : m.sp_reading_fmt, names ? v.names_done : int(v.done),
                      names ? v.names_total : int(v.total));
        ui::Spinner(vg, lx + 30, 596, 9, t.work, m_time);
        ui::Text(vg, lx + 50, 596, 15, t.muted, text);
        const float frac = names ? float(v.names_done) / float(std::max(1, v.names_total)) : float(double(v.done) / double(v.total));
        ui::Progress(vg, t, lx + 22, 620, kWidth - 140, 10, frac, t.work, m_time);
    }
    // the work going on
    if (v.task != Space::Task::None && v.task != Space::Task::Scan) {
        const char* what = v.task == Space::Task::Clean     ? m.st_cleaning
                           : v.task == Space::Task::Archive ? m.st_archiving
                           : v.task == Space::Task::Move    ? m.st_moving
                           : v.task == Space::Task::Tickets ? m.tk_deleting
                           : v.task == Space::Task::Home    ? m.hb_back
                                                            : m.st_dumping;
        draw::Panel(vg, t, lx, 548, kWidth - 96, 104, 12);
        ui::Text(vg, lx + 22, 570, 17, t.text, what);
        if (!v.current.empty()) ui::Text(vg, lx + 22, 594, 14, t.muted, v.current.c_str());
        const float frac = v.total ? float(double(v.done) / double(v.total)) : 0.f;
        ui::Progress(vg, t, lx + 22, 612, kWidth - 140, 12, frac, t.work, m_time);
        if (v.total) {
            std::snprintf(text, sizeof(text), "%s / %s", draw::Size(v.done).c_str(), draw::Size(v.total).c_str());
            ui::Text(vg, kWidth - 70, 640, 14, t.muted, text, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
    }
    std::vector<ui::Hint> hints = {{ui::glyph::A, m.open, HidNpadButton_A}};
    if (v.task == Space::Task::Dump) hints.push_back({ui::glyph::X, s.cancel, HidNpadButton_X});
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::DrawPicker(NVGcontext* vg, const Space::View& v) {
    SortPickRows(v);
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    const char* title = m_pick_kind == 0 ? m.a_archive : m_pick_kind == 1 ? m.a_move : m.a_dump;
    ui::Text(vg, 48, 104, 22, t.text, title);
    if (!m_plan_head.empty()) ui::Text(vg, 48, 134, 15, t.warn, m_plan_head.c_str());
    if (m_pick_rows.empty()) ui::Text(vg, 48, 170, 15, t.muted, m.no_installed);
    const float top = 156, pitch = 52;
    const int rows = 8;
    m_pick_focus = std::clamp(m_pick_focus, 0, std::max(0, int(m_pick_rows.size()) - 1));
    if (m_pick_focus < m_pick_first) m_pick_first = m_pick_focus;
    if (m_pick_focus >= m_pick_first + rows) m_pick_first = m_pick_focus - rows + 1;
    unsigned long long marked = 0;
    if (!m_pick_rows.empty()) {
        const float fy = m_glide_list.Step(top + (m_pick_focus - m_pick_first) * pitch);
        ui::FillRound(vg, 40, fy, kWidth - 80, 46, ui::kRowR, t.panel2);
        ui::Focus(vg, t, 40, fy, kWidth - 80, 46, ui::kRowR, m_time);
    }
    ListArea(40, top, kWidth - 80, rows * pitch, pitch);
    ui::ScrollThumb(vg, t, kWidth - 28, top, rows * pitch - 6, float(m_pick_first), float(rows), float(m_pick_rows.size()), "pick");
    for (int r = 0; r < rows && m_pick_first + r < int(m_pick_rows.size()); r++) {
        const int i = m_pick_first + r;
        const auto& a = v.apps[size_t(m_pick_rows[size_t(i)].first)];
        const float y = top + r * pitch, cy = y + 23;
        AddHit(40, y, kWidth - 80, pitch, HitKind::PickRow, i); // the whole row: 48 px or more for a finger
        float x = 56;
        if (m_pick_kind == 0) {
            draw::TickBox(vg, t, x, cy, m_pick_marks[size_t(i)], "pick:" + std::to_string(a.app_id));
            x += 40;
        }
        std::string name = a.name, where, size;
        if (m_pick_kind == 2) {
            const auto& c = a.contents[size_t(m_pick_rows[size_t(i)].second)];
            name += c.type == NcmContentMetaType_Patch          ? std::string(" · ") + VersionText(c.version)
                    : c.type == NcmContentMetaType_AddOnContent ? std::string(" · ") + s.dlc_prefix + std::to_string(c.id & 0xFFF)
                                                                : std::string(" · ") + m.game_word;
            where = c.nand ? s.internal_short : "microSD";
            size = draw::Size(c.bytes);
        } else {
            where = a.nand_bytes && a.sd_bytes ? std::string("microSD + ") + s.internal_short : a.nand_bytes ? s.internal_short : "microSD";
            size = draw::Size(a.Bytes());
        }
        // a personal ticket (C of 13/12): a tag in orange right after the name, it is not an error
        const bool personal = m_pick_kind == 2 && m_personal_titles.count(a.contents[size_t(m_pick_rows[size_t(i)].second)].id);
        const float tag_w = personal ? ui::TextWidth(vg, 13, m.dm_personal_tag) + 16 : 0;
        const float name_room = kWidth - x - (m_pick_kind == 0 ? 500 : 480) - (personal ? tag_w + 12 : 0);
        nvgSave(vg);
        nvgScissor(vg, x, y, name_room, 46);
        const float name_w = ui::Text(vg, x, cy, 16, t.text, name.c_str());
        nvgRestore(vg);
        if (personal) {
            const float tx = x + std::min(name_w, name_room) + 12;
            ui::StrokeRound(vg, tx, cy - 11, tag_w, 22, 6, t.warn, 1.2f);
            ui::Text(vg, tx + 8, cy, 13, t.warn, m.dm_personal_tag, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        }
        if (m_pick_kind == 0) {
            // when it was last played: the planner archives the least used first
            char idle[64];
            if (a.idle_minutes < 0) std::snprintf(idle, sizeof(idle), "%s", m.idle_never);
            else if (a.idle_minutes < 60 * 24) std::snprintf(idle, sizeof(idle), "%s", m.idle_today);
            else std::snprintf(idle, sizeof(idle), m.idle_days_fmt, int(a.idle_minutes / (60 * 24)));
            ui::Text(vg, kWidth - 350, cy, 14, t.muted, idle, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
        if (m_pick_kind == 2) {
            const auto& c = a.contents[size_t(m_pick_rows[size_t(i)].second)];
            // the library has it in this version (it can be dumped all the same)
            if (m_lib_have.count({c.id, c.version})) {
                const float w = ui::TextWidth(vg, 14, m.dm_in_library);
                ui::CheckMark(vg, kWidth - 330 - w - 14, cy, 12, t.ok, 2.2f);
                ui::Text(vg, kWidth - 330, cy, 14, t.ok, m.dm_in_library, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            }
        }
        ui::Text(vg, kWidth - 200, cy, 15, t.muted, where.c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        ui::Text(vg, kWidth - 60, cy, 15, t.muted, size.c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    }
    for (size_t i = 0; i < m_pick_rows.size(); i++) {
        if (m_pick_marks[i]) marked += v.apps[size_t(m_pick_rows[i].first)].sd_bytes + v.apps[size_t(m_pick_rows[i].first)].nand_bytes;
    }
    std::vector<ui::Hint> hints;
    if (m_pick_kind == 0) {
        hints.push_back({ui::glyph::Y, m.mark, HidNpadButton_Y});
        hints.push_back({ui::glyph::X, m.archive_go, HidNpadButton_X});
        hints.push_back({ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus}); // marking all, as everywhere (1A)
    } else {
        hints.push_back({ui::glyph::A, m_pick_kind == 1 ? m.move_go : m.dump_go, HidNpadButton_A});
    }
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    char left[96];
    std::snprintf(left, sizeof(left), "%s", m_pick_kind == 0 ? draw::Size(marked).c_str() : "");
    DrawListLetter(vg, kWidth / 2, 360);
    ui::HintBar(vg, t, m_pick_kind == 0 ? left : nullptr, hints, m_hint_rects);
}

void App::UpdateSpace(u64 down, u64 held) {
    const More& m = TrM();
    if (!m_space) return;
    const auto v = m_space->Snapshot();
    if (m_space_mode == 1) {
        SortPickRows(v);
        const u64 ld = ListDown(down), lh = ListHeld(held);
        if (Repeat(ld, lh, HidNpadButton_AnyUp) && m_pick_focus > 0) m_pick_focus--;
        if (Repeat(ld, lh, HidNpadButton_AnyDown) && m_pick_focus < int(m_pick_rows.size()) - 1) m_pick_focus++;
        // by first letter, for long lists
        const bool left = Repeat(ld, lh, HidNpadButton_AnyLeft), right = Repeat(ld, lh, HidNpadButton_AnyRight);
        if (left || right) {
            std::vector<std::string> names;
            for (const auto& r : m_pick_rows) names.push_back(v.apps[size_t(r.first)].name);
            m_pick_focus = ListJump(names, m_pick_focus, right ? 1 : -1);
        }
        if (down & HidNpadButton_B) {
            m_space_mode = 0;
            // what the list of dumps kept goes with it (memory is short on the console)
            std::set<std::pair<u64, u32>>().swap(m_lib_have);
            std::set<u64>().swap(m_personal_titles);
            return;
        }
        if (m_pick_rows.empty() || m_space->Busy()) return;
        const auto row = m_pick_rows[size_t(m_pick_focus)];
        const auto& a = v.apps[size_t(row.first)];
        if (m_pick_kind == 0) {
            if (down & (HidNpadButton_Y | HidNpadButton_A)) m_pick_marks[size_t(m_pick_focus)] = !m_pick_marks[size_t(m_pick_focus)];
            if (down & HidNpadButton_X) {
                OpenDialog(DialogKind::SpaceArchive);
                unsigned long long bytes = 0;
                for (size_t i = 0; i < m_pick_rows.size(); i++) {
                    if (!m_pick_marks[i]) continue;
                    const auto& p = v.apps[size_t(m_pick_rows[i].first)];
                    m_dialog.ids.push_back(p.app_id);
                    bytes += p.Bytes();
                }
                if (m_dialog.ids.empty()) {
                    m_dialog.kind = DialogKind::None;
                    Notice(Tr().nothing_picked);
                    return;
                }
                m_dialog.text = draw::Size(bytes);
            }
            return;
        }
        if (!(down & HidNpadButton_A)) return;
        m_dialog = Dialog{};
        m_dialog.text = a.name;
        if (m_pick_kind == 1) {
            m_dialog.kind = DialogKind::SpaceMove;
            m_dialog.ids = {a.app_id};
            // where most of it is decides the way; the internal memory always asks (this window)
            m_dialog.to_nand = a.sd_bytes >= a.nand_bytes;
            m_dialog.size = a.Bytes();
        } else {
            const auto& c = a.contents[size_t(row.second)];
            m_dialog.kind = DialogKind::SpaceDump;
            m_dialog.ids = {c.id, c.version, c.type, c.nand ? 1ull : 0ull};
            m_dialog.personal = m_personal_titles.count(c.id) > 0;
            char tid[24];
            std::snprintf(tid, sizeof(tid), "%016llX", c.id);
            m_dialog.from = Clean(a.name) + " [" + tid + "][v" + std::to_string(c.version) + "].nsp";
        }
        return;
    }
    // the actions: three on the left, three on the right
    if (m_space_mode == 2 && m_sdcheck) {
        UpdateSdCheck(down, held);
        return;
    }
    if (m_space_mode == 3 && m_compress) {
        UpdateCompress(down, held);
        return;
    }
    if (m_space_mode == 4) {
        UpdateTickets(down, held);
        return;
    }
    // the actions: Space has three on the left (0, 1, 2) and four on the right (3, 6, 7 and the
    // tickets, 8); the dumps two, one under the other (4, 5)
    {
        static constexpr int kLeft[] = {0, 1, 2}, kRight[] = {3, 6, 7, 8}, kDumps[] = {4, 5};
        const bool right_col = !m_space_dumps && std::find(std::begin(kRight), std::end(kRight), m_space_focus) != std::end(kRight);
        const int* col = m_space_dumps ? kDumps : right_col ? kRight : kLeft;
        const int rows = m_space_dumps ? 2 : right_col ? 4 : 3;
        if (std::find(col, col + rows, m_space_focus) == col + rows) m_space_focus = col[0]; // one this screen does not show
        int row = 0;
        for (int k = 0; k < rows; k++) {
            if (col[k] == m_space_focus) row = k;
        }
        if (Repeat(down, held, HidNpadButton_AnyUp) && row > 0) m_space_focus = col[row - 1];
        if (Repeat(down, held, HidNpadButton_AnyDown) && row < rows - 1) m_space_focus = col[row + 1];
        if (!m_space_dumps && Repeat(down, held, HidNpadButton_AnyLeft) && right_col) m_space_focus = kLeft[std::min(row, 2)];
        if (!m_space_dumps && Repeat(down, held, HidNpadButton_AnyRight) && !right_col) m_space_focus = kRight[row];
    }
    if (down & HidNpadButton_B) {
        m_more = MoreScreen::Tiles;
        return;
    }
    if ((down & HidNpadButton_X) && v.task == Space::Task::Dump) {
        m_space->Cancel();
        return;
    }
    if ((down & HidNpadButton_A) && m_space_focus == 6) {
        OpenSdCheck();
        return;
    }
    if ((down & HidNpadButton_A) && m_space_focus == 7) {
        OpenCompress(); // it opens at once; the list comes when the scan ends
        return;
    }
    if ((down & HidNpadButton_A) && m_space_focus == 8) {
        OpenTickets();
        return;
    }
    if ((down & HidNpadButton_A) && !v.scanned) {
        Notice(m.scanning); // never silent: the console is still being read
        return;
    }
    if (!(down & HidNpadButton_A) || !v.scanned) return;
    if (m_space->Busy()) {
        Notice(m.st_dumping);
        return;
    }
    const Config c = m_link.CurrentConfig();
    switch (m_space_focus) {
        case 0:
            if (!v.leftovers.Any()) return;
            OpenDialog(DialogKind::SpaceClean);
            break;
        case 1: OpenPicker(0); break;
        case 2: OpenPicker(1); break;
        case 3: OpenPlanner(); break;
        case 4:
            // to the library, the SD card or a USB disk (11A of 01/12): no library needed
            if (!v.card) return;
            OpenDialog(DialogKind::SpaceCard);
            break;
        case 5:
            OpenPicker(2);
            break;
    }
}

// The questions of this screen (drawn by DrawDialog, confirmed by ConfirmDialog).
void App::SpaceDialogText(std::string& title, std::string& body, std::string& primary) {
    const More& m = TrM();
    const auto& s = Tr();
    const auto v = m_space ? m_space->Snapshot() : Space::View{};
    char text[600];
    switch (m_dialog.kind) {
        case DialogKind::SpaceClean:
            title = m.clean_title;
            std::snprintf(text, sizeof(text), m.cl_body_fmt, draw::Size(v.leftovers.bytes).c_str(), v.leftovers.contents, v.leftovers.placeholders,
                          v.leftovers.addons, v.leftovers.tickets);
            body = text;
            if (v.leftovers.tickets > 0) {
                // the personal tickets go too now (6A); every ticket is saved to the SD card first
                std::snprintf(text, sizeof(text), m.cl_tickets_fmt, v.leftovers.tickets - v.leftovers.personal, v.leftovers.personal);
                body += std::string("\n\n") + text;
            }
            primary = m.clean_go;
            break;
        case DialogKind::SpaceArchive:
            std::snprintf(text, sizeof(text), m.archive_title_fmt, int(m_dialog.ids.size()));
            title = text;
            std::snprintf(text, sizeof(text), m.archive_body_fmt, m_dialog.text.c_str());
            body = text;
            primary = m.archive_go;
            break;
        case DialogKind::SpaceMove:
            std::snprintf(text, sizeof(text), m.move_title_fmt, m_dialog.text.c_str());
            title = text;
            std::snprintf(text, sizeof(text), m.move_body_fmt, m_dialog.to_nand ? s.sd_card : s.internal,
                          m_dialog.to_nand ? s.internal : s.sd_card, draw::Size(m_dialog.size).c_str());
            body = text;
            if (m_dialog.to_nand) body += std::string("\n\n") + s.nand_body;
            primary = m.move_go;
            break;
        case DialogKind::SpaceCard:
            title = m.card_title;
            body = m.card_body;
            primary = m.dump_go;
            break;
        case DialogKind::SpaceDump:
            std::snprintf(text, sizeof(text), m.dump_title_fmt, m_dialog.text.c_str());
            title = text;
            body = m.dump_body;
            primary = m.dump_go;
            break;
        default: break;
    }
}

Space::DumpTo App::DumpTarget() {
    // the place chosen in the question (11A of 01/12); the library when none is chosen
    const auto dests = DumpDests();
    Space::DumpTo to;
    if (dests.empty()) return to;
    const auto& d = dests[size_t(std::clamp(m_dump_dest, 0, int(dests.size()) - 1))];
    if (d.library) to.compress = m_dump_nsz;
    else {
        to.folder = d.folder;
        to.fat32 = d.fat32;
    }
    return to;
}

void App::ConfirmSpaceDialog() {
    if (!m_space) return;
    const Config c = m_link.CurrentConfig();
    // cleaning, archiving or moving while the queue installs, undoes or Compress games writes a game
    // again could take the placeholders and the contents of that work: they wait until it ends
    if ((m_dialog.kind == DialogKind::SpaceClean || m_dialog.kind == DialogKind::SpaceArchive || m_dialog.kind == DialogKind::SpaceMove) &&
        ((m_queue && (m_queue->Busy() || m_queue->Undoing())) || CompressAtWork())) {
        Notice(TrM().cz_busy);
        return;
    }
    switch (m_dialog.kind) {
        case DialogKind::SpaceClean: m_space->StartClean(); break;
        case DialogKind::SpaceArchive:
            m_space->StartArchive(m_dialog.ids);
            m_space_mode = 0;
            break;
        case DialogKind::SpaceMove:
            m_space->StartMove(m_dialog.ids[0], m_dialog.to_nand);
            m_space_mode = 0;
            break;
        case DialogKind::SpaceCard: {
            const time_t now = time(nullptr);
            const struct tm* lt = localtime(&now);
            char name[64];
            std::snprintf(name, sizeof(name), "Game card %04d-%02d-%02d %02d%02d.nsp", lt ? lt->tm_year + 1900 : 2026, lt ? lt->tm_mon + 1 : 1,
                          lt ? lt->tm_mday : 1, lt ? lt->tm_hour : 0, lt ? lt->tm_min : 0);
            m_space->StartCardDump(c.url, c.key, name, DumpTarget());
            break;
        }
        case DialogKind::SpaceDump:
            m_space->StartDump(c.url, c.key, m_dialog.ids[0], unsigned(m_dialog.ids[1]), (unsigned char)m_dialog.ids[2], m_dialog.ids[3] != 0,
                               m_dialog.from, DumpTarget());
            m_space_mode = 0;
            break;
        default: break;
    }
}

// ---- the tickets of the console (6A) ----

namespace {

// A small outlined tag after a text, as on the page of a game; where the next one goes.
float TicketTag(NVGcontext* vg, float x, float cy, const char* text, NVGcolor color) {
    const float w = ui::TextWidth(vg, 12, text) + 14;
    ui::StrokeRound(vg, x, cy - 9, w, 18, 9, color, 1.f);
    ui::Text(vg, x + w / 2, cy, 12, color, text, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    return x + w + 8;
}

} // namespace

void App::OpenTickets() {
    // read now: es answers at once; the names from what the console has and the library
    std::vector<TicketId> ids;
    m_tickets_ok = ListTickets(ids);
    const auto v = m_space ? m_space->Snapshot() : Space::View{};
    std::set<unsigned long long> installed;
    std::map<unsigned long long, std::string> names;
    for (const auto& a : v.apps) {
        names[a.app_id] = a.name;
        for (const auto& c : a.contents) installed.insert(c.id);
    }
    const auto records = AppRecords();
    std::vector<TicketRow> rows;
    for (const auto& id : ids) {
        TicketRow r;
        r.id = id;
        r.title = TitleOfRights(id.rights);
        const unsigned long long app = AppOfTitle(r.title);
        // as Clean leftovers tells them: neither installed nor in the records of the console
        r.orphan = !installed.count(r.title) && !records.count(app);
        const auto it = names.find(app);
        char hex[20];
        std::snprintf(hex, sizeof(hex), "%016llX", app);
        if (it != names.end() && it->second != hex) r.name = it->second;
        else if (const Game* g = LibraryGame(app)) r.name = g->name;
        rows.push_back(r);
    }
    // those without their game first, then by name
    std::stable_sort(rows.begin(), rows.end(), [](const TicketRow& a, const TicketRow& b) {
        if (a.orphan != b.orphan) return a.orphan;
        if (a.name.empty() != b.name.empty()) return b.name.empty();
        return NameBefore(a.name, b.name);
    });
    m_tickets = std::move(rows);
    m_ticket_marks.assign(m_tickets.size(), 0);
    m_ticket_focus = std::clamp(m_ticket_focus, 0, std::max(0, int(m_tickets.size()) - 1));
    m_ticket_first = 0;
    m_list_at = m_time; // its rows come in
    m_space_mode = 4;
}

void App::DrawTickets(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    const auto v = m_space ? m_space->Snapshot() : Space::View{};
    // it slides in from the right
    const float slide = ui::EaseOut(ui::Appear(m_list_at, 0.35f));
    nvgSave(vg);
    nvgTranslate(vg, (1 - slide) * 80, 0);
    nvgGlobalAlpha(vg, slide);
    const float tx = ui::Text(vg, 48, 104, 22, t.text, m.tk_tile) + 14;
    ui::Text(vg, tx, 105, 15, t.muted, m.t_space);
    nvgRestore(vg);
    int orphans = 0, marked = 0;
    for (size_t i = 0; i < m_tickets.size(); i++) {
        orphans += m_tickets[i].orphan;
        marked += m_ticket_marks[i] != 0;
    }
    char text[200];
    std::snprintf(text, sizeof(text), m.tk_sub_fmt, int(m_tickets.size()), orphans);
    ui::Text(vg, kWidth - 48, 104, 15, orphans ? t.orange : t.muted, text, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    if (m_tickets.empty()) {
        ui::Text(vg, kWidth / 2, 340, 18, m_tickets_ok ? t.muted : t.err, m_tickets_ok ? m.tk_none : m.tk_failed, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    }
    const float top = 136, pitch = 62;
    const int rows = 8;
    m_ticket_focus = std::clamp(m_ticket_focus, 0, std::max(0, int(m_tickets.size()) - 1));
    if (m_ticket_focus < m_ticket_first) m_ticket_first = m_ticket_focus;
    if (m_ticket_focus >= m_ticket_first + rows) m_ticket_first = m_ticket_focus - rows + 1;
    ListArea(48, top, kWidth - 96, rows * pitch, pitch);
    ui::ScrollThumb(vg, t, kWidth - 38, top, rows * pitch - 6, float(m_ticket_first), float(rows), float(m_tickets.size()), "tickets");
    for (int r = 0; r < rows && m_ticket_first + r < int(m_tickets.size()); r++) {
        const int i = m_ticket_first + r;
        const TicketRow& row = m_tickets[size_t(i)];
        const float y = top + r * pitch, cy = y + 28, x = 48, w = kWidth - 96;
        // the rows come in one after another
        const float in = ui::EaseOut(ui::Appear(m_list_at + 0.04 * r, 0.3f));
        nvgSave(vg);
        nvgTranslate(vg, -(1 - in) * 24, 0);
        nvgGlobalAlpha(vg, in);
        if (i == m_ticket_focus) {
            ui::FillRound(vg, x, y, w, 56, 12, t.panel2);
            ui::Focus(vg, t, x, y, w, 56, 12, m_time);
        } else {
            NVGcolor bg = row.orphan ? t.orange : t.panel;
            if (row.orphan) bg.a = t.dark ? 0.08f : 0.10f;
            ui::FillRound(vg, x, y, w, 56, 12, bg);
        }
        if (row.orphan) ui::FillRound(vg, x, y + 10, 4, 36, 2, t.orange);
        AddHit(x, y, w, 56, HitKind::TicketRow, i);
        draw::TickBox(vg, t, x + 18, cy, m_ticket_marks[size_t(i)] != 0, "ticket:" + TicketFileName(row.id.rights, row.id.personal ? "p" : "c"));
        nvgSave(vg);
        nvgScissor(vg, x + 54, y, w - 54 - 230, 56);
        float nx = ui::Text(vg, x + 54, cy, 17, row.name.empty() ? t.muted : t.text, row.name.empty() ? m.tk_no_name : row.name.c_str()) + 12;
        nx = TicketTag(vg, nx, cy, row.id.personal ? m.tk_personal : m.tk_common, row.id.personal ? t.violet : t.work);
        if (row.orphan) TicketTag(vg, nx, cy, m.tk_no_game, t.orange);
        nvgRestore(vg);
        std::snprintf(text, sizeof(text), "%016llX", row.title);
        ui::Text(vg, x + w - 16, cy, 14, t.muted, text, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgRestore(vg);
    }
    char left[96] = "";
    if (v.task == Space::Task::Tickets) std::snprintf(left, sizeof(left), "%s", m.tk_deleting);
    else if (marked) std::snprintf(left, sizeof(left), m.tk_marked_fmt, marked);
    std::vector<ui::Hint> hints;
    if (!m_tickets.empty()) hints.push_back({ui::glyph::Y, m.mark, HidNpadButton_Y});
    hints.push_back({ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus});
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    ui::HintBar(vg, t, left[0] ? left : nullptr, hints, m_hint_rects);
}

void App::UpdateTickets(u64 down, u64 held) {
    if (down & HidNpadButton_B) {
        m_space_mode = 0;
        return;
    }
    const int n = int(m_tickets.size());
    if (n == 0) return;
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_ticket_focus > 0) m_ticket_focus--;
    if (Repeat(down, held, HidNpadButton_AnyDown) && m_ticket_focus < n - 1) m_ticket_focus++;
    m_ticket_focus = std::clamp(m_ticket_focus, 0, n - 1);
    if (down & (HidNpadButton_Y | HidNpadButton_A)) m_ticket_marks[size_t(m_ticket_focus)] = !m_ticket_marks[size_t(m_ticket_focus)];
}

// Puts the games the HOME menu does not show back in its list (1A): it asks first.
void App::AskHomeBack() {
    if (!m_space || m_space->Busy() || (m_queue && (m_queue->Busy() || m_queue->Undoing()))) {
        Notice(TrM().cz_busy);
        return;
    }
    const auto v = m_space->Snapshot();
    if (std::none_of(v.apps.begin(), v.apps.end(), NotOnHome)) return;
    OpenDialog(DialogKind::HomeBack);
}

void App::AskDeleteTickets() {
    m_ticket_delete.clear();
    for (size_t i = 0; i < m_tickets.size(); i++) {
        if (m_ticket_marks[i]) m_ticket_delete.push_back(m_tickets[i].id);
    }
    if (m_ticket_delete.empty()) {
        Notice(Tr().nothing_picked);
        return;
    }
    if (!m_space || m_space->Busy() || (m_queue && (m_queue->Busy() || m_queue->Undoing()))) {
        Notice(TrM().cz_busy);
        return;
    }
    // it asks first; each .tik is saved to the SD card before it goes
    OpenDialog(DialogKind::TicketsDelete);
}

} // namespace nxdock
