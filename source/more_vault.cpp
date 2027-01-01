// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The vault of saves (6A of the visual test of phases 9 to 15, and 9A of the test of the new tools):
// the kind of save on top (a user's, the console's, BCAT; ZL changes it, ZR the user), the games
// with a save on the left, the copies on the right: those of the library and, without a library,
// those of the SD card. X copies now (with a note that can stay empty), A restores a copy (always
// with its question, Cancel in focus), − has Copy all and Delete the save (a copy first). Copies can
// also be made by themselves every so many days, when NXDock opens.
#include "app.hpp"

#include "draw.hpp"
#include "errors.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"
#include "i18n_tools.hpp"

#include <algorithm>
#include <ctime>

namespace nxdock {
namespace {

constexpr float kLeftW = 430;

std::string When(long long when) {
    const time_t t = time_t(when);
    const struct tm* lt = localtime(&t);
    if (!lt) return "";
    char text[64];
    std::snprintf(text, sizeof(text), "%02d/%02d/%04d %02d:%02d", lt->tm_mday, lt->tm_mon + 1, lt->tm_year + 1900, lt->tm_hour, lt->tm_min);
    return text;
}

// The keyboard of the console for the note: true unless cancelled (an empty note is fine).
bool AskNote(const char* guide, std::string& out) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetStringLenMax(&kbd, 200);
    char text[256] = {};
    const Result rc = swkbdShow(&kbd, text, sizeof(text));
    swkbdClose(&kbd);
    if (R_FAILED(rc)) return false;
    out = text;
    return true;
}

} // namespace

void App::OpenVault() {
    if (!m_vault) m_vault = std::make_unique<Vault>();
    // the names Space has read already: the console is not asked for them again (#7)
    if (m_space) {
        std::map<unsigned long long, std::string> names;
        for (const auto& a : m_space->Snapshot().apps) {
            if (!a.name.empty()) names[a.app_id] = a.name;
        }
        m_vault->KnowNames(names);
    }
    m_vault_users = m_vault->Users(true);
    m_vault_user = std::clamp(m_vault_user, 0, std::max(0, int(m_vault_users.size()) - 1));
    m_vault_cache.clear();
    LoadVaultSaves();
    m_vault_focus = 0;
    m_vault_copy = 0;
    m_vault_side = 0;
    m_vault_menu = false;
    const Config c = m_link.CurrentConfig();
    if (c.Linked()) m_vault->StartList(c.url, c.key);
}

void App::LoadVaultSaves() {
    m_vault_marks.clear();
    if (!m_vault || (m_vault_kind == 0 && m_vault_users.empty())) {
        m_vault_saves.clear();
        return;
    }
    const int key = m_vault_kind == 0 ? m_vault_user : -m_vault_kind;
    auto it = m_vault_cache.find(key);
    if (it == m_vault_cache.end()) {
        it = m_vault_cache.emplace(key, m_vault->Saves(m_vault_users.empty() ? Vault::User{} : m_vault_users[size_t(m_vault_user)], m_vault_kind)).first;
    }
    m_vault_saves = it->second;
    AddSavesWithoutSave();
}

void App::SetVaultKind(int kind) {
    m_vault_kind = kind;
    m_vault_copy_marks.clear();
    LoadVaultSaves();
    m_vault_focus = m_vault_copy = m_vault_side = 0;
}

int App::VaultMarked() const {
    return int(std::count(m_vault_marks.begin(), m_vault_marks.end(), 1));
}

std::vector<LibrarySave> App::VaultCopies() {
    std::vector<LibrarySave> out;
    if (!m_vault || m_vault_focus >= int(m_vault_saves.size())) return out;
    const std::string tid = TitleHex(m_vault_saves[m_vault_focus].app_id);
    for (const auto& s : m_vault->Snapshot().library) {
        if (s.title_id == tid && Vault::KindOf(s) == m_vault_kind) out.push_back(s);
    }
    return out;
}

const std::vector<Vault::SdCopy>& App::SdCopiesInFocus(unsigned long long app_id) {
    if (app_id != m_sd_copies_app || m_vault_kind != m_sd_copies_kind || m_vault_finished != m_sd_copies_done || m_time - m_sd_copies_at > 2) {
        m_sd_copies = Vault::SdCopies(app_id, m_vault_kind);
        m_sd_copies_app = app_id;
        m_sd_copies_kind = m_vault_kind;
        m_sd_copies_done = m_vault_finished;
        m_sd_copies_at = m_time;
    }
    return m_sd_copies;
}

std::vector<App::VaultRow> App::VaultRows() {
    std::vector<VaultRow> rows;
    for (const auto& l : VaultCopies()) {
        VaultRow r;
        r.lib = l;
        rows.push_back(r);
    }
    if (m_vault_focus < int(m_vault_saves.size())) {
        for (const auto& c : SdCopiesInFocus(m_vault_saves[size_t(m_vault_focus)].app_id)) {
            // a user's copies of this user only
            if (m_vault_kind == 0 && !m_vault_users.empty() && !c.who.empty() && c.who != m_vault_users[size_t(m_vault_user)].name) continue;
            VaultRow r;
            r.sd = true;
            r.copy = c;
            rows.push_back(r);
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const VaultRow& a, const VaultRow& b) { return a.When() > b.When(); });
    return rows;
}

void App::FollowVault() {
    if (!m_vault) return;
    const auto v = m_vault->Snapshot();
    if (v.finished == m_vault_finished) return;
    m_vault_finished = v.finished;
    const More& m = TrM();
    const Tools& tt = TrT();
    char text[200];
    if (v.last_copies) {
        // Delete copies (#7): what went, and why some did not
        m_vault_copy_marks.clear();
        m_vault_leaving.clear();
        if (v.copies_failed && !v.copies_old) {
            std::snprintf(text, sizeof(text), tt.sv_dc_failed_fmt, v.copies_failed);
            Notice(text);
        } else if (v.copies_old) {
            Notice(tt.sv_dc_old);
        } else if (v.copies_pinned) {
            Notice(tt.sv_dc_pinned);
        } else if (v.copies_gone == 1) {
            NoticeOk(tt.sv_dc_done_one);
        } else {
            std::snprintf(text, sizeof(text), tt.sv_dc_done_fmt, v.copies_gone);
            NoticeOk(text);
        }
    } else if (m_vault_auto_running) {
        // the automatic copies: only a notice
        m_vault_auto_running = false;
        std::snprintf(text, sizeof(text), tt.sv_auto_done_fmt, v.copied);
        if (v.copied) NoticeOk(text);
    } else if (v.error.empty()) {
        if (v.copied) {
            std::snprintf(text, sizeof(text), tt.sv_all_done_fmt, v.copied);
            NoticeOk(text);
        } else {
            NoticeOk(v.last_delete ? tt.sv_deleted : v.last_restore ? m.restored : m.copied);
        }
    } else {
        // the card of the error, as in the queue
        OpenDialog(DialogKind::VaultError);
        m_dialog.single = true;
        m_dialog.from = v.error;
    }
    // the saves read are forgotten; after a delete or a restore the list on screen is read again
    m_vault_cache.clear();
    if ((v.last_delete || v.last_restore) && m_tab == Tab::More && m_more == MoreScreen::Saves) {
        const int focus = m_vault_focus;
        LoadVaultSaves();
        m_vault_focus = std::clamp(focus, 0, std::max(0, int(m_vault_saves.size()) - 1));
    }
    // the copies of the library again
    const Config c = m_link.CurrentConfig();
    if (c.Linked()) m_vault->StartList(c.url, c.key);
}

// Copies of every save of the users by themselves, every so many days, when NXDock opens (9A).
void App::FollowSaveAuto() {
    if (m_save_auto_started || !m_ui.wizard_done || m_wizard || m_time < 10) return;
    m_save_auto_started = true;
    const long long now = std::time(nullptr);
    if (m_ui.save_auto_days <= 0 || now - m_ui.save_auto_last < (long long)m_ui.save_auto_days * 86400) return;
    if (!m_vault) m_vault = std::make_unique<Vault>();
    if (m_vault->Busy()) return;
    std::vector<Vault::Item> items;
    const auto installed = m_queue ? m_queue->Installed() : std::map<u64, InstalledState>{};
    for (const auto& u : m_vault->Users()) {
        for (const auto& sv : m_vault->Saves(u, 0)) {
            Vault::Item it;
            it.user = u;
            it.app_id = sv.app_id;
            const auto f = installed.find(sv.app_id);
            if (f != installed.end()) it.version = f->second.Version();
            items.push_back(it);
        }
    }
    // cut by closing NXDock the last time: the ones copied then are not copied again
    std::vector<std::string> keys;
    for (const auto& it : items) keys.push_back(SaveKey(it.user.uid, it.app_id));
    items.erase(items.begin(), items.begin() + std::ptrdiff_t(SavesFrom(keys, m_ui.save_auto_from)));
    const Config c = m_link.CurrentConfig();
    if (!items.empty() && m_vault->StartBackupAll(c.Linked() ? c.url : std::string{}, c.key, std::move(items), TrT().sv_auto_note, true)) {
        m_vault_auto_running = true;
        m_save_auto_before = m_ui.save_auto_last;
        m_ui.save_auto_last = now;
        m_ui.save_auto_from.clear();
        m_ui.Save();
    }
}

void App::DrawVault(NVGcontext* vg) {
    if (m_vault && m_vault->Snapshot().listed != m_vault_listed_seen) AddSavesWithoutSave(); // 2A of 01/12
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    const Tools& tt = TrT();
    FollowVault();
    const auto v = m_vault ? m_vault->Snapshot() : Vault::View{};
    const bool linked = m_link.CurrentConfig().Linked();

    // the kind of save, on top of the games (9A)
    {
        const char* kinds[3] = {tt.sv_user, tt.sv_device, tt.sv_bcat};
        float x = 30;
        for (int k = 0; k < 3; k++) {
            std::string label = kinds[k];
            if (k == 0 && !m_vault_users.empty()) label += " · " + m_vault_users[size_t(m_vault_user)].name;
            const float w = ui::TextWidth(vg, 14, label.c_str()) + 26;
            const bool on = k == m_vault_kind;
            if (on) ui::FillRound(vg, x, 86, w, 28, 14, t.work);
            else ui::StrokeRound(vg, x, 86, w, 28, 14, t.line, 1.f);
            ui::Text(vg, x + w / 2, 100, 14, on ? t.on_work : t.muted, label.c_str(), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            AddHit(x, 76, w, 48, HitKind::VaultKind, k);
            x += w + 8;
        }
    }

    // the games with a save
    nvgBeginPath(vg);
    nvgRect(vg, kLeftW, 73, 1, 664 - 73);
    nvgFillColor(vg, t.line);
    nvgFill(vg);
    if (m_vault_saves.empty()) {
        draw::Box(vg, 30, 134, kLeftW - 60, 15, t.muted, m_vault_kind == 0 ? m.no_saves : tt.sv_none_kind);
    }
    const int rows = 8;
    const float top = 128;
    m_vault_focus = std::clamp(m_vault_focus, 0, std::max(0, int(m_vault_saves.size()) - 1));
    const int first = std::max(0, m_vault_focus - rows + 1);
    if (!m_vault_saves.empty()) {
        const float fy = m_glide_list.Step(top + (m_vault_focus - first) * 64.f);
        ui::FillRound(vg, 14, fy, kLeftW - 28, 58, ui::kRowR, t.panel2);
        if (m_vault_side == 0) ui::Focus(vg, t, 14, fy, kLeftW - 28, 58, ui::kRowR, m_time);
    }
    ListArea(14, top, kLeftW - 28, rows * 64.f, 64);
    ui::ScrollThumb(vg, t, kLeftW - 7, top, rows * 64.f - 6, float(first), float(rows), float(m_vault_saves.size()), "vault");
    for (int r = 0; r < rows && first + r < int(m_vault_saves.size()); r++) {
        const int i = first + r;
        const auto& sv = m_vault_saves[i];
        const float y = top + r * 64;
        AddHit(14, y, kLeftW - 28, 58, HitKind::VaultGame, i);
        // the box of Y (#7): a game with a save on the console can be marked
        if (!sv.none) {
            const bool on = size_t(i) < m_vault_marks.size() && m_vault_marks[size_t(i)];
            draw::TickBox(vg, t, kLeftW - 58, y + 29, on, "vault:" + std::to_string(sv.app_id));
            AddHit(kLeftW - 66, y, 44, 58, HitKind::VaultMark, i);
        }
        // the cover of the library when the game is there
        int image = 0;
        std::string key = sv.name;
        for (const auto& g : m_games) {
            if ((g.title_id & ~0xFFFull) == (sv.app_id & ~0xFFFull)) {
                image = m_covers.Get(g.cover);
                key = g.key;
                break;
            }
        }
        ui::Cover(vg, t, 26, y + 5, 48, PlaceholderColor(key), Initial(sv.name).c_str(), nullptr, false, false, 8, image);
        nvgSave(vg);
        nvgScissor(vg, 88, y, kLeftW - 220, 58);
        ui::Text(vg, 88, y + 22, 16, t.text, sv.name.c_str());
        ui::Text(vg, 88, y + 42, 13, t.muted, sv.none ? TrT().sv_none : draw::Size(sv.size).c_str());
        nvgRestore(vg);
        int copies = 0;
        const std::string tid = TitleHex(sv.app_id);
        for (const auto& c : v.library) copies += c.title_id == tid && Vault::KindOf(c) == m_vault_kind;
        char count[32];
        if (copies) std::snprintf(count, sizeof(count), m.copies_fmt, copies);
        ui::Text(vg, kLeftW - 70, y + 29, 14, t.muted, copies ? count : "—", NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    }

    // the copies: of the library, and of the SD card
    const float rx = kLeftW + 30, rw = kWidth - rx - 40;
    draw::Section(vg, t, rx, 100, linked ? m.copies_lib : tt.sv_copies);
    const auto copies = VaultRows();
    if (!linked) {
        draw::Box(vg, rx, 124, rw, 15, t.muted, tt.sv_sd_note);
    } else if (copies.empty() && !m_vault_saves.empty()) {
        draw::Box(vg, rx, 124, rw, 15, t.muted, m.no_copies);
    }
    const float cy0 = linked ? 118 : 160;
    m_vault_copy = std::clamp(m_vault_copy, 0, std::max(0, int(copies.size()) - 1));
    const int shown = linked ? 6 : 5;
    for (int i = 0; i < int(copies.size()) && i < shown; i++) {
        const auto& c = copies[size_t(i)];
        const float y = cy0 + i * 66;
        const std::string key = VaultRowKey(c);
        // a copy being deleted slides out and fades (#7)
        const float out = m_vault_leaving.count(key) ? ui::EaseOut(ui::Appear(m_vault_leave_at, 0.35f)) : 0.f;
        nvgSave(vg);
        nvgTranslate(vg, out * 30, 0);
        nvgGlobalAlpha(vg, 1 - out * 0.85f);
        draw::Panel(vg, t, rx, y, rw, 58, 10);
        AddHit(rx, y, rw, 58, HitKind::VaultCopy, i);
        if (!m_vault_copy_marks.empty()) {
            // marking with Y: the box of each copy, where the clock was
            draw::TickBox(vg, t, rx + 14, y + 29, m_vault_copy_marks.count(key) > 0, "vcopy:" + key);
            AddHit(rx, y, 50, 58, HitKind::VaultCopyMark, i);
        } else {
            // a little clock
            nvgBeginPath(vg);
            nvgCircle(vg, rx + 26, y + 29, 9);
            nvgStrokeColor(vg, t.work);
            nvgStrokeWidth(vg, 2);
            nvgStroke(vg);
            ui::FillRound(vg, rx + 25, y + 22, 2, 8, 1, t.work);
            ui::FillRound(vg, rx + 25, y + 28, 6, 2, 1, t.work);
        }
        const std::string note = c.sd ? c.copy.note : c.lib.note;
        const std::string console = c.sd ? std::string{} : c.lib.console;
        nvgSave(vg);
        nvgScissor(vg, rx + 48, y, rw - 330, 58);
        ui::Text(vg, rx + 48, y + 21, 16, note.empty() ? t.muted : t.text, note.empty() ? m.no_note : note.c_str());
        const std::string sub = When(c.When()) + (console.empty() ? "" : " · " + console);
        ui::Text(vg, rx + 48, y + 41, 13, t.muted, sub.c_str());
        nvgRestore(vg);
        // where it is kept
        const char* where = c.sd ? tt.sv_sd : tt.sv_lib;
        const float pw = ui::TextWidth(vg, 12, where) + 16;
        ui::StrokeRound(vg, rx + rw - 250 - pw, y + 20, pw, 18, 9, c.sd ? t.cyan : t.muted, 1.f);
        ui::Text(vg, rx + rw - 250 - pw / 2, y + 29, 12, c.sd ? t.cyan : t.muted, where, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        ui::Text(vg, rx + rw - 120, y + 29, 14, t.muted, VersionText(c.sd ? c.copy.version : c.lib.version).c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        ui::Text(vg, rx + rw - 18, y + 29, 14, t.muted, draw::Size(c.sd ? c.copy.size : c.lib.size).c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        nvgRestore(vg);
    }
    if (m_vault_side == 1 && !copies.empty()) ui::Focus(vg, t, rx, m_glide_side.Step(cy0 + m_vault_copy * 66.f), rw, 58, 10, m_time);
    draw::Box(vg, rx, 520, rw, 14, t.muted, m.restore_note);

    // the work going on
    if (v.stage != Vault::Stage::Idle) {
        const char* what = v.stage == Vault::Stage::Sending     ? m.st_sending
                           : v.stage == Vault::Stage::Receiving ? m.st_receiving
                           : v.stage == Vault::Stage::Restoring ? m.st_restoring
                           : v.stage == Vault::Stage::Deleting  ? tt.sv_dc_deleting
                                                                : m.st_copying;
        draw::Panel(vg, t, rx, 566, rw, 74, 12);
        ui::Text(vg, rx + 20, 590, 15, t.text, what);
        const float frac = v.total ? float(double(v.done) / double(v.total)) : 0.f;
        ui::Progress(vg, t, rx + 20, 612, rw - 40, 10, frac, t.work, m_time);
    }

    std::vector<ui::Hint> hints;
    if (!m_vault_saves.empty()) hints.push_back({ui::glyph::X, m.copy_now, HidNpadButton_X});
    if (!copies.empty()) hints.push_back({ui::glyph::A, m.restore, HidNpadButton_A});
    if (m_vault_side == 1 ? !copies.empty() : (!m_vault_saves.empty() && !m_vault_saves[size_t(m_vault_focus)].none)) {
        hints.push_back({ui::glyph::Y, m.mark, HidNpadButton_Y}); // a game on the left, a copy on the right (#7)
    }
    if (!m_vault_saves.empty()) hints.push_back({ui::glyph::Plus, tt.sv_more, HidNpadButton_Plus});
    hints.push_back({ui::glyph::ZL, tt.sv_kind, HidNpadButton_ZL});
    if (m_vault_users.size() > 1 && m_vault_kind == 0) hints.push_back({ui::glyph::ZR, m.user_word, HidNpadButton_ZR});
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
    if (m_vault_menu) DrawVaultMenu(vg);
}

// The menu of +: Copy all (or the games marked), Delete the save.
void App::DrawVaultMenu(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const int n = VaultMenuRows();
    const float w = 460, row = 50, x = kLeftW - 40, y = 160;
    const float h = 50 + n * row + 12;
    AddHit(0, 73, kWidth, kHeight - 73 - 56, HitKind::FilesMenuBack);
    const float pop = ui::EaseOutBack(ui::Appear(m_list_at, 0.28f));
    nvgSave(vg);
    nvgGlobalAlpha(vg, std::min(1.f, pop * 1.4f));
    draw::Popup(vg, t, x, y, w, h, 16);
    AddHit(x, y, w, h, HitKind::Button);
    const std::string game = m_vault_focus < int(m_vault_saves.size()) ? m_vault_saves[size_t(m_vault_focus)].name : "";
    nvgSave(vg);
    nvgScissor(vg, x + 18, y + 8, w - 36, 36);
    ui::Text(vg, x + 22, y + 28, 15, t.muted, game.c_str());
    nvgRestore(vg);
    // with games marked with Y, only those (#7); each game gets its own copy either way
    const int marked = VaultMarked();
    char count[48] = {}, all[160];
    if (marked) {
        std::snprintf(all, sizeof(all), tt.sv_copy_marked_fmt, marked);
    } else {
        std::snprintf(all, sizeof(all), "%s", tt.sv_copy_all);
        std::snprintf(count, sizeof(count), tt.sv_games_fmt, int(m_vault_saves.size()));
    }
    // with a copy in focus, deleting it, or the copies marked (#7)
    char copies[96];
    const int cmarked = int(m_vault_copy_marks.size());
    if (cmarked > 1) std::snprintf(copies, sizeof(copies), tt.sv_dc_many_fmt, cmarked);
    else std::snprintf(copies, sizeof(copies), "%s", tt.sv_dc_one);
    const char* labels[3] = {all, tt.sv_delete, copies};
    const char* rights[3] = {count, "", ""};
    for (int i = 0; i < n; i++) {
        const float ry = y + 50 + i * row;
        if (i == m_vault_menu_focus) {
            ui::FillRound(vg, x + 8, ry, w - 16, row - 4, 10, t.panel2);
            ui::Focus(vg, t, x + 8, ry, w - 16, row - 4, 10, m_time);
        }
        AddHit(x + 8, ry, w - 16, row, HitKind::VaultMenuRow, i);
        ui::Text(vg, x + 24, ry + (row - 4) / 2, 17, i >= 1 ? t.warn : t.text, labels[i]);
        if (rights[i][0]) ui::Text(vg, x + w - 24, ry + (row - 4) / 2, 14, t.muted, rights[i], NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
    }
    nvgRestore(vg);
    std::vector<ui::HitRect> rects;
    ui::HintBar(vg, t, nullptr, {{ui::glyph::A, Tr().choose, HidNpadButton_A}, {ui::glyph::B, Tr().close, HidNpadButton_B}}, rects);
    AddHints(rects);
}

int App::VaultMenuRows() {
    return m_vault_side == 1 && !VaultRows().empty() ? 3 : 2;
}

void App::VaultMenuDo(int row) {
    m_vault_menu = false;
    if (!m_vault || m_vault_saves.empty()) return;
    if (m_vault->Busy()) {
        Notice(TrM().st_copying);
        return;
    }
    const Config c = m_link.CurrentConfig();
    const std::string url = c.Linked() ? c.url : std::string{};
    const Vault::User user = m_vault_users.empty() ? Vault::User{} : m_vault_users[size_t(m_vault_user)];
    const auto installed = m_queue ? m_queue->Installed() : std::map<u64, InstalledState>{};
    const auto version = [&](unsigned long long app) {
        const auto it = installed.find(app);
        return it != installed.end() ? unsigned(it->second.Version()) : 0u;
    };
    if (row == 0) {
        // every save of this kind (and user), or only those marked with Y, one after the other:
        // a copy of its own for each game, restored by itself
        const bool marked = VaultMarked() > 0;
        std::vector<Vault::Item> items;
        for (size_t i = 0; i < m_vault_saves.size(); i++) {
            const auto& sv = m_vault_saves[i];
            if (sv.none || (marked && !(i < m_vault_marks.size() && m_vault_marks[i]))) continue;
            items.push_back({user, m_vault_kind, sv.app_id, version(sv.app_id)});
        }
        if (m_vault->StartBackupAll(url, c.key, std::move(items), marked ? TrT().sv_marked_note : TrT().sv_all_note, false)) {
            std::fill(m_vault_marks.begin(), m_vault_marks.end(), 0);
        }
        return;
    }
    if (row == 2) {
        // deleting copies (#7): the ones marked, or the one in focus; always after a question,
        // Cancel in focus
        const auto rows = VaultRows();
        m_vault_dc_keys.clear();
        for (const auto& r : rows) {
            if (m_vault_copy_marks.count(VaultRowKey(r))) m_vault_dc_keys.push_back(VaultRowKey(r));
        }
        if (m_vault_dc_keys.empty() && m_vault_copy < int(rows.size())) m_vault_dc_keys.push_back(VaultRowKey(rows[size_t(m_vault_copy)]));
        if (m_vault_dc_keys.empty()) return;
        const std::string game = m_vault_saves[size_t(m_vault_focus)].name;
        m_tool = ToolDialog{};
        char text[300];
        if (m_vault_dc_keys.size() > 1) std::snprintf(text, sizeof(text), TrT().sv_dc_many_title_fmt, int(m_vault_dc_keys.size()), game.c_str());
        else std::snprintf(text, sizeof(text), TrT().sv_dc_title_fmt, game.c_str());
        m_tool.title = text;
        m_tool.body = TrT().sv_dc_body;
        m_tool.primary = TrT().sv_dc_go;
        OpenDialog(DialogKind::CopiesDelete);
        return;
    }
    // deleting: always after a question, Cancel in focus; a copy first
    const auto& sv = m_vault_saves[size_t(m_vault_focus)];
    m_tool = ToolDialog{};
    char text[300];
    std::snprintf(text, sizeof(text), TrT().sv_del_title_fmt, sv.name.c_str());
    m_tool.title = text;
    m_tool.body = TrT().sv_del_body;
    m_tool.primary = TrT().sv_del_go;
    OpenDialog(DialogKind::SaveDelete);
    m_dialog.ids = {sv.app_id, version(sv.app_id)};
}

void App::ConfirmSaveDelete() {
    if (!m_vault || m_dialog.ids.size() < 2) return;
    const Config c = m_link.CurrentConfig();
    const Vault::User user = m_vault_users.empty() ? Vault::User{} : m_vault_users[size_t(m_vault_user)];
    m_vault->StartDelete(c.Linked() ? c.url : std::string{}, c.key, user, m_vault_kind, m_dialog.ids[0], unsigned(m_dialog.ids[1]),
                         TrT().sv_del_note);
}

void App::ConfirmCopiesDelete() {
    if (!m_vault || m_vault_dc_keys.empty()) return;
    const Config c = m_link.CurrentConfig();
    std::vector<Vault::CopyRef> refs;
    std::set<std::string> keys(m_vault_dc_keys.begin(), m_vault_dc_keys.end());
    for (const auto& r : VaultRows()) {
        if (!keys.count(VaultRowKey(r))) continue;
        Vault::CopyRef ref;
        ref.sd = r.sd;
        if (r.sd) {
            ref.path = r.copy.path;
        } else {
            ref.title_id = r.lib.title_id;
            ref.id = r.lib.id;
        }
        refs.push_back(std::move(ref));
    }
    if (!m_vault->StartDeleteCopies(c.Linked() ? c.url : std::string{}, c.key, std::move(refs))) {
        Notice(TrM().st_copying);
        return;
    }
    m_vault_leaving = keys;
    m_vault_leave_at = m_time;
}

void App::UpdateVault(u64 down, u64 held) {
    const More& m = TrM();
    if (m_vault_menu) {
        const int n = VaultMenuRows();
        if (Repeat(down, held, HidNpadButton_AnyUp)) m_vault_menu_focus = (m_vault_menu_focus + n - 1) % n;
        if (Repeat(down, held, HidNpadButton_AnyDown)) m_vault_menu_focus = (m_vault_menu_focus + 1) % n;
        if (down & (HidNpadButton_B | HidNpadButton_Plus | HidNpadButton_Minus)) m_vault_menu = false;
        else if (down & HidNpadButton_A) VaultMenuDo(m_vault_menu_focus);
        return;
    }
    if (down & HidNpadButton_B) {
        if (m_vault_side == 1) {
            m_vault_side = 0;
        } else {
            m_more = MoreScreen::Tiles;
        }
        return;
    }
    if (Repeat(down, held, HidNpadButton_AnyLeft)) m_vault_side = 0;
    if (Repeat(down, held, HidNpadButton_AnyRight)) m_vault_side = 1;
    if (m_vault_side == 0) {
        const int before = m_vault_focus;
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_vault_focus > 0) m_vault_focus--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_vault_focus < int(m_vault_saves.size()) - 1) m_vault_focus++;
        if (before != m_vault_focus) {
            m_vault_copy = 0;
            m_vault_copy_marks.clear(); // the marks are of the copies of one game
        }
        // A on a game goes to its copies, where A restores the one chosen (#7)
        if ((down & HidNpadButton_A) && !VaultRows().empty()) {
            m_vault_side = 1;
            m_vault_copy = 0;
            return;
        }
    } else {
        const int n = int(VaultRows().size());
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_vault_copy > 0) m_vault_copy--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_vault_copy < std::min(n, 6) - 1) m_vault_copy++;
    }
    if (down & HidNpadButton_ZL) {
        // the kind of save: a user's, the console's, BCAT; from the lists read already (#7)
        SetVaultKind((m_vault_kind + 1) % 3);
        return;
    }
    if ((down & HidNpadButton_ZR) && m_vault_users.size() > 1 && m_vault_kind == 0) {
        m_vault_user = (m_vault_user + 1) % int(m_vault_users.size());
        m_vault_copy_marks.clear();
        LoadVaultSaves();
        m_vault_focus = m_vault_copy = 0;
    }
    const Config c = m_link.CurrentConfig();
    if (m_vault_saves.empty() || !m_vault) return;
    if (down & (HidNpadButton_Plus | HidNpadButton_Minus)) { // + (1A); - as before
        m_vault_menu = true;
        // on a copy, + opens on deleting it (#7): the question still has Cancel in focus
        m_vault_menu_focus = VaultMenuRows() == 3 ? 2 : 0;
        m_list_at = m_time;
        return;
    }
    if (m_vault->Busy() && (down & (HidNpadButton_X | HidNpadButton_A))) {
        Notice(m.st_copying);
        return;
    }
    const auto& save = m_vault_saves[size_t(m_vault_focus)];
    if ((down & HidNpadButton_Y) && m_vault_side == 1) {
        // a copy marked for Delete copies of + (#7)
        const auto rows = VaultRows();
        if (m_vault_copy < int(rows.size())) {
            const std::string key = VaultRowKey(rows[size_t(m_vault_copy)]);
            if (!m_vault_copy_marks.erase(key)) m_vault_copy_marks.insert(key);
        }
        return;
    }
    if ((down & HidNpadButton_Y) && !save.none) {
        // marked for Copy marked of + (#7)
        m_vault_marks.resize(m_vault_saves.size(), 0);
        m_vault_marks[size_t(m_vault_focus)] ^= 1;
    }
    const Vault::User user = m_vault_users.empty() ? Vault::User{} : m_vault_users[size_t(m_vault_user)];
    if ((down & HidNpadButton_X) && !save.none) {
        std::string note;
        if (!AskNote(m.note_guide, note)) return;
        unsigned version = 0;
        if (m_queue) {
            const auto installed = m_queue->Installed();
            const auto it = installed.find(save.app_id);
            if (it != installed.end()) version = it->second.Version();
        }
        // to the library when linked, else to the SD card (9A)
        m_vault->StartBackup(c.Linked() ? c.url : std::string{}, c.key, user, save.app_id, version, note, m_vault_kind);
    }
    if ((down & HidNpadButton_A) && m_vault_side == 1) {
        const auto rows = VaultRows();
        if (m_vault_copy >= int(rows.size())) return;
        const auto& r = rows[size_t(m_vault_copy)];
        // always with its question, Cancel in focus; a copy of the SD card says its path
        OpenDialog(DialogKind::VaultRestore);
        if (r.sd) {
            m_dialog.save.note = r.copy.note;
            m_dialog.save.when = r.copy.when;
            m_dialog.save.version = r.copy.version;
            m_dialog.text = r.copy.path;
        } else {
            m_dialog.save = r.lib;
        }
        m_dialog.game = m_vault_focus;
    }
}


void App::AddSavesWithoutSave() {
    if (!m_vault || !m_queue) return;
    std::erase_if(m_vault_saves, [](const Vault::Save& s) { return s.none; });
    const auto v = m_vault->Snapshot();
    m_vault_listed_seen = v.listed;
    const Vault::User user = m_vault_users.empty() ? Vault::User{} : m_vault_users[size_t(m_vault_user)];
    std::vector<Vault::Save> extra;
    // the folders of copies on the SD card in one listing, and the names of Space once (#7)
    const auto sd_titles = Vault::SdTitles();
    const auto space_apps = m_space ? m_space->Snapshot().apps : std::vector<InstalledApp>{};
    for (const auto& [app, state] : m_queue->Installed()) {
        if (!state.base) continue;
        if (std::any_of(m_vault_saves.begin(), m_vault_saves.end(), [app = app](const Vault::Save& s) { return s.app_id == app; })) continue;
        // a copy of the library, or of the SD card (of this user), for this game and kind
        const std::string tid = TitleHex(app);
        bool copy = std::any_of(v.library.begin(), v.library.end(), [&](const LibrarySave& l) { return l.title_id == tid && Vault::KindOf(l) == m_vault_kind; });
        if (!copy && sd_titles.count(app)) {
            for (const auto& c : Vault::SdCopies(app, m_vault_kind)) {
                if (m_vault_kind == 0 && !c.who.empty() && c.who != user.name) continue;
                copy = true;
                break;
            }
        }
        if (!copy) continue;
        Vault::Save s;
        s.app_id = app;
        s.none = true;
        for (const auto& a : space_apps) {
            if (a.app_id == app) s.name = a.name;
        }
        if (s.name.empty()) {
            for (const auto& g : m_games) {
                if ((g.title_id & ~0xFFFull) == app) s.name = g.name;
            }
        }
        if (s.name.empty()) s.name = tid;
        extra.push_back(s);
    }
    std::sort(extra.begin(), extra.end(), [](const Vault::Save& a, const Vault::Save& b) { return a.name < b.name; });
    m_vault_saves.insert(m_vault_saves.end(), extra.begin(), extra.end());
    // the rows without a save come last: the marks of those before stay where they were
    if (!m_vault_marks.empty()) m_vault_marks.resize(m_vault_saves.size(), 0);
}

} // namespace nxdock
