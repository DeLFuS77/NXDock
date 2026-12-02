// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Cheats and mods (10A of the visual test of phases 9 to 15): a game is chosen from what is
// installed; its page has the cheats of the library for the version installed on the left and
// the mod packages of the SD card on the right, each with a switch.
#include "app.hpp"

#include "atmos.hpp"
#include "sdfile.hpp"

#include "draw.hpp"
#include "errors.hpp"
#include "space_margin.hpp"
#include "i18n_tools.hpp"
#include "http.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"

#include <yyjson.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>

namespace nxdock {
namespace {

std::string Hex(unsigned long long id) {
    char t[20];
    std::snprintf(t, sizeof(t), "%016llX", id);
    return t;
}

std::string CheatFile(unsigned long long id, const std::string& build) {
    return ContentsDir(id) + "/cheats/" + build + ".txt";
}

bool Exists(const std::string& p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

} // namespace

App::Cheats::~Cheats() {
    cancel = true;
    if (thread.joinable()) thread.join();
}

void App::OpenMods() {
    if (!m_space) m_space = std::make_unique<Space>();
    m_space->StartScan();
    m_mods_game = -1;
    m_mods_pick = 0;
    m_mods_from_detail = false;
    m_mods_has_cheats.clear();
    m_more = MoreScreen::Mods;
}

void App::OpenModsGame(unsigned long long app_id, const std::string& name) {
    m_mods_app = app_id;
    m_mods_name = name;
    m_mods_game = 1;
    m_mods_side = 0;
    m_mods_focus = 0;
    m_mods = ModPackages(ModsDir(), ModsStateDir(), app_id);
    FetchLibraryMods(app_id); // the mods kept in the library, brought here (P6 of 01/12)
    // the version installed: its update, or the game
    m_mods_version = 0;
    if (m_queue) {
        const auto installed = m_queue->Installed();
        const auto it = installed.find(app_id);
        if (it != installed.end()) m_mods_version = it->second.patch;
    }
    // the cheats of the library, on a thread; the request of the game before stops at once (the
    // screen waited for it, up to 10 seconds with a slow library)
    m_cheats.cancel = true;
    if (m_cheats.thread.joinable()) m_cheats.thread.join();
    m_cheats.cancel = false;
    {
        std::lock_guard lock(m_cheats.mutex);
        m_cheats.done = false;
        m_cheats.found = false;
        m_cheats.names.clear();
        m_cheats.build.clear();
        m_cheats.text.clear();
    }
    const Config c = m_link.CurrentConfig();
    if (!c.Linked()) {
        std::lock_guard lock(m_cheats.mutex);
        m_cheats.done = true;
        return;
    }
    const std::string url = c.url + "/install/cheats/" + Hex(app_id) + "?version=" + std::to_string(m_mods_version);
    const std::string key = c.key;
    m_cheats.thread = std::thread([this, url, key] {
        const auto r = http::GetLarge(url, key, 10000, 4 * 1024 * 1024, &m_cheats.cancel);
        std::lock_guard lock(m_cheats.mutex);
        m_cheats.done = true;
        if (r.status != 200) return;
        yyjson_doc* doc = yyjson_read(r.body.data(), r.body.size(), 0);
        if (!doc) return;
        yyjson_val* root = yyjson_doc_get_root(doc);
        const char* build = yyjson_get_str(yyjson_obj_get(root, "build_id"));
        const char* text = yyjson_get_str(yyjson_obj_get(root, "text"));
        size_t i, n;
        yyjson_val* v;
        yyjson_arr_foreach(yyjson_obj_get(root, "names"), i, n, v) {
            if (yyjson_get_str(v)) m_cheats.names.push_back(yyjson_get_str(v));
        }
        // the build ID becomes part of a path on the SD card: 16 hexadecimal digits or nothing
        const std::string checked = build ? CheatBuild(build) : std::string();
        if (!checked.empty() && text) {
            m_cheats.build = checked;
            m_cheats.text = text;
            m_cheats.found = true;
            m_cheats.fresh = true; // the names and their switches are read on the interface's thread
        }
        yyjson_doc_free(doc);
    });
}

void App::DrawMods(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    if (m_mods_game < 0) {
        // the games installed
        const auto v = m_space ? m_space->Snapshot() : Space::View{};
        ui::Text(vg, 48, 104, 22, t.text, m.cm_pick);
        std::vector<int> rows;
        for (int i = 0; i < int(v.apps.size()); i++) {
            if (!v.apps[size_t(i)].archived) rows.push_back(i);
        }
        if (!v.scanned) ui::Text(vg, 48, 140, 15, t.muted, m.scanning);
        else if (rows.empty()) ui::Text(vg, 48, 140, 15, t.muted, m.no_installed);
        m_mods_pick = std::clamp(m_mods_pick, 0, std::max(0, int(rows.size()) - 1));
        const int first = std::max(0, m_mods_pick - 8);
        if (!rows.empty()) {
            const float fy = m_glide_list.Step(130 + (m_mods_pick - first) * 52.f);
            ui::FillRound(vg, 40, fy, kWidth - 80, 46, ui::kRowR, t.panel2);
            ui::Focus(vg, t, 40, fy, kWidth - 80, 46, ui::kRowR, m_time);
        }
        ListArea(40, 130, kWidth - 80, 9 * 52.f, 52);
        ui::ScrollThumb(vg, t, kWidth - 28, 130, 9 * 52.f - 6, float(first), 9, float(rows.size()), "mods");
        for (int r = 0; r < 9 && first + r < int(rows.size()); r++) {
            const auto& a = v.apps[size_t(rows[size_t(first + r)])];
            const float y = 130 + r * 52;
            AddHit(40, y, kWidth - 80, 52, HitKind::PickRow, first + r); // the whole row: 48 px or more for a finger
            auto known = m_mods_has_cheats.find(a.app_id);
            if (known == m_mods_has_cheats.end()) known = m_mods_has_cheats.emplace(a.app_id, Exists(ContentsDir(a.app_id) + "/cheats")).first;
            const bool cheats = known->second;
            ui::Text(vg, 60, y + 23, 16, t.text, a.name.c_str());
            if (cheats) ui::Text(vg, kWidth - 60, y + 23, 14, t.work, m.t_mods, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
        std::vector<ui::Hint> hints = {{ui::glyph::A, s.select, HidNpadButton_A}, {ui::glyph::B, s.back, HidNpadButton_B}};
        ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
        return;
    }

    FollowCheats(); // the names and the switches of the cheats, once they arrive (4A of 01/12)
    ui::Text(vg, 48, 100, 22, t.text, m_mods_name.c_str());
    const float lx = 48, rx = 664, cw = 568;
    // the cheats
    char head[96];
    std::snprintf(head, sizeof(head), m.cm_cheats_head_fmt, VersionText(m_mods_version).c_str());
    draw::Section(vg, t, lx, 138, head);
    bool found, done;
    std::string build;
    int count;
    {
        std::lock_guard lock(m_cheats.mutex);
        found = m_cheats.found;
        done = m_cheats.done;
        build = m_cheats.build;
        count = int(m_cheats.names.size());
    }
    const bool linked = m_link.CurrentConfig().Linked();
    const Tools& tt = TrT();
    if (!found) {
        // not linked, still asking, or nothing for this version: as before, a line that says so
        const float y = 156;
        draw::Panel(vg, t, lx, y, cw, 64, 12);
        if (m_mods_side == 0) ui::Focus(vg, t, lx, y, cw, 64, 12, m_time);
        AddHit(lx, y, cw, 64, HitKind::ModRow, 0);
        ui::Text(vg, lx + 18, y + 22, 17, t.text, m.cm_cheats_lib);
        const char* sub = !linked ? m.need_link : !done ? m.cm_loading : m.cm_no_cheats;
        ui::Text(vg, lx + 18, y + 44, 13, t.muted, sub);
    } else {
        // each cheat with its switch (4A of 01/12); the file goes in with the first one turned on
        const bool file = Exists(CheatFile(m_mods_app, build));
        const int n = int(m_cheat_names.size());
        const float pitch = 60;
        const int visible = 6;
        m_cheat_focus = std::clamp(m_cheat_focus, 0, std::max(0, n - 1));
        const int first = std::clamp(m_cheat_focus - visible + 1, 0, std::max(0, n - visible));
        if (m_mods_side == 0) ListArea(lx, 156, cw, visible * pitch, pitch);
        ui::ScrollThumb(vg, t, lx + cw + 8, 156, visible * pitch - 6, float(first), float(visible), float(n), "cheats");
        for (int r = first; r < n && r < first + visible; r++) {
            const float y = 156 + (r - first) * pitch;
            const float in = ui::EaseOut(ui::Appear(m_more_at + 0.04 * (r - first), 0.3f));
            nvgSave(vg);
            nvgTranslate(vg, (1 - in) * 24, 0);
            nvgGlobalAlpha(vg, in);
            draw::Panel(vg, t, lx, y, cw, 52, 10);
            if (m_mods_side == 0 && r == m_cheat_focus) ui::Focus(vg, t, lx, y, cw, 52, 10, m_time);
            AddHit(lx, y, cw, 52, HitKind::ModRow, r);
            nvgSave(vg);
            nvgScissor(vg, lx + 16, y, cw - 110, 52);
            ui::Text(vg, lx + 18, y + 26, 16, t.text, m_cheat_names[size_t(r)].c_str());
            nvgRestore(vg);
            const bool on = file && r < int(m_cheat_on.size()) && m_cheat_on[size_t(r)];
            draw::Toggle(vg, t, lx + cw - 72, y + 26, on, "cheat:" + m_cheat_names[size_t(r)]);
            nvgRestore(vg);
        }
        (void)count;
        ui::Text(vg, lx, 156 + visible * pitch + 14, 13, t.muted, tt.ch_note);
    }
    // the mods
    draw::Section(vg, t, rx, 138, m.cm_mods_head);
    if (m_mods.empty()) draw::Box(vg, rx, 160, cw, 15, t.muted, m.cm_no_mods);
    for (int i = 0; i < int(m_mods.size()) && i < 6; i++) {
        const auto& p = m_mods[size_t(i)];
        const float y = 156 + i * 72;
        draw::Panel(vg, t, rx, y, cw, 64, 12);
        if (m_mods_side == 1 && m_mods_focus == i) ui::Focus(vg, t, rx, y, cw, 64, 12, m_time);
        AddHit(rx, y, cw, 64, HitKind::ModRow, 100 + i);
        nvgSave(vg);
        nvgScissor(vg, rx + 18, y, cw - 110, 64);
        ui::Text(vg, rx + 18, y + 22, 17, t.text, p.name.c_str());
        char sub[96];
        std::snprintf(sub, sizeof(sub), m.cm_mod_files_fmt, p.files, draw::Size(p.bytes).c_str());
        ui::Text(vg, rx + 18, y + 44, 13, t.muted, sub);
        nvgRestore(vg);
        draw::Toggle(vg, t, rx + cw - 72, y + 32, p.on, "mod:" + p.name);
    }
    if (AmsTooOldForFw23()) {
        // romfs mods do nothing with this Atmosphère on firmware 23 (5A of 01/12)
        char title[200];
        std::snprintf(title, sizeof(title), tt.am_old_title_fmt, AmsVersionText().c_str(), FirmwareString(m_sysinfo.firmware).c_str());
        draw::WarnLine(vg, t, lx, 560, kWidth - 96, title, tt.am_old_body, m_more_at);
    } else {
        draw::Box(vg, lx, 600, kWidth - 96, 14, t.muted, m.cm_note);
    }
    std::vector<ui::Hint> hints = {{ui::glyph::A, m.cm_toggle, HidNpadButton_A},
                                   {ui::glyph::Plus, tt.fm_actions, HidNpadButton_Plus},
                                   {ui::glyph::B, s.back, HidNpadButton_B}};
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::UpdateMods(u64 down, u64 held) {
    const More& m = TrM();
    if (m_mods_game < 0) {
        const auto v = m_space ? m_space->Snapshot() : Space::View{};
        std::vector<int> rows;
        for (int i = 0; i < int(v.apps.size()); i++) {
            if (!v.apps[size_t(i)].archived) rows.push_back(i);
        }
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_mods_pick > 0) m_mods_pick--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_mods_pick < int(rows.size()) - 1) m_mods_pick++;
        if (down & HidNpadButton_B) m_more = MoreScreen::Tiles;
        if ((down & HidNpadButton_A) && m_mods_pick < int(rows.size())) {
            const auto& a = v.apps[size_t(rows[size_t(m_mods_pick)])];
            OpenModsGame(a.app_id, a.name);
        }
        return;
    }
    if (down & HidNpadButton_B) {
        m_mods_game = -1;
        if (m_mods_from_detail) {
            m_mods_from_detail = false;
            m_more = MoreScreen::Tiles;
            m_tab = Tab::Library; // the page of the game is still open there
        }
        return;
    }
    if (Repeat(down, held, HidNpadButton_AnyLeft)) m_mods_side = 0;
    if (Repeat(down, held, HidNpadButton_AnyRight) && !m_mods.empty()) m_mods_side = 1;
    if (m_mods_side == 1) {
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_mods_focus > 0) m_mods_focus--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_mods_focus < std::min(6, int(m_mods.size())) - 1) m_mods_focus++;
    } else {
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_cheat_focus > 0) m_cheat_focus--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_cheat_focus < int(m_cheat_names.size()) - 1) m_cheat_focus++;
    }
    if (!(down & HidNpadButton_A)) return;
    const auto fail = [&](const char* title, const char* todo, const std::string& what) {
        ErrorText e{title, what, todo, {}};
        OpenDialog(DialogKind::VaultError);
        m_dialog.single = true;
        m_dialog.from = PackError(e);
        m_dialog.text = m.t_mods;
    };
    if (m_mods_side == 0) {
        // the cheat in focus on or off (4A of 01/12)
        if (m_cheat_names.empty()) return;
        const int r = std::clamp(m_cheat_focus, 0, int(m_cheat_names.size()) - 1);
        std::vector<bool> on = m_cheat_on;
        on.resize(m_cheat_names.size(), false);
        std::string build;
        {
            std::lock_guard lock(m_cheats.mutex);
            build = m_cheats.build;
        }
        const bool file = Exists(CheatFile(m_mods_app, build));
        on[size_t(r)] = !(file && m_cheat_on.size() > size_t(r) && m_cheat_on[size_t(r)]);
        if (!SetCheats(on)) {
            fail(m.cm_failed_t, m.cm_failed_d, CheatFile(m_mods_app, build));
            return;
        }
        char text[200];
        std::snprintf(text, sizeof(text), on[size_t(r)] ? TrT().ch_on_fmt : TrT().ch_off_fmt, m_cheat_names[size_t(r)].c_str());
        NoticeOk(text);
        return;
    }
    if (m_mods_focus >= int(m_mods.size())) return;
    if (m_mod_work.running) return; // one at a time
    const ModPackage p = m_mods[size_t(m_mods_focus)];
    if (!p.on) {
        // the files of the package must fit, with the room every work leaves free: a large mod
        // filled the card before it failed, and every other work failed meanwhile
        long long free_bytes = -1, total_bytes = -1;
        SdChecker::Space(free_bytes, total_bytes);
        if (free_bytes >= 0 && p.bytes + RoomMargin(total_bytes) > (unsigned long long)free_bytes) {
            fail(TrM().e_space_t, TrM().e_space_d, p.name + " \xC2\xB7 " + draw::Size(p.bytes));
            return;
        }
    }
    // on a thread: the screen keeps drawing and HOME answers while a large mod is written
    if (m_mod_work.thread.joinable()) m_mod_work.thread.join();
    m_mod_work.install = !p.on;
    m_mod_work.ok = false;
    m_mod_work.conflict.clear();
    m_mod_work.name = p.name;
    m_mod_work.app = m_mods_app;
    m_mod_work.done = false;
    m_mod_work.running = true;
    NoticeBusy(p.name);
    m_mod_work.thread = std::thread([this, p, app = m_mods_app] {
        if (m_mod_work.install) {
            std::string conflict;
            m_mod_work.ok = InstallMod(p, app, ContentsDir(app), ModsStateDir(), conflict);
            // what was written goes again
            if (!m_mod_work.ok && conflict.empty()) RemoveMod(p, app, ContentsDir(app), ModsStateDir());
            m_mod_work.conflict = conflict;
        } else {
            m_mod_work.ok = RemoveMod(p, app, ContentsDir(app), ModsStateDir());
        }
        m_mod_work.done = true;
    });
}

void App::FollowModWork() {
    if (!m_mod_work.running || !m_mod_work.done) return;
    if (m_mod_work.thread.joinable()) m_mod_work.thread.join();
    m_mod_work.running = false;
    const More& m = TrM();
    const auto fail = [&](const char* title, const char* todo, const std::string& what) {
        ErrorText e{title, what, todo, {}};
        OpenDialog(DialogKind::VaultError);
        m_dialog.single = true;
        m_dialog.from = PackError(e);
        m_dialog.text = m.t_mods;
    };
    if (!m_mod_work.ok) {
        if (!m_mod_work.conflict.empty()) fail(m.cm_conflict_t, m.cm_conflict_d, m_mod_work.conflict);
        else fail(m.cm_failed_t, m.cm_failed_d, m_mod_work.name);
    } else {
        NoticeOk(m_mod_work.install ? m.cm_put : m.cm_removed);
    }
    if (m_mods_app == m_mod_work.app) {
        m_mods = ModPackages(ModsDir(), ModsStateDir(), m_mods_app);
        AfterModsChanged();
    }
}


// The names of the cheats of the library for this build, and which are on: from toggles.txt when
// the file of cheats is there, all off when it is not (4A of 01/12).
void App::FollowCheats() {
    std::string text, build;
    {
        std::lock_guard lock(m_cheats.mutex);
        if (!m_cheats.fresh) return;
        m_cheats.fresh = false;
        text = m_cheats.text;
        build = m_cheats.build;
    }
    m_cheat_names = atmos::CheatNames(text);
    std::string toggles;
    const bool file = Exists(CheatFile(m_mods_app, build));
    const bool has_toggles = sdfile::Read(ContentsDir(m_mods_app) + "/cheats/toggles.txt", toggles);
    // without toggles.txt Atmosphère turns every cheat on (its default)
    m_cheat_on = file ? atmos::ReadToggles(has_toggles ? toggles : std::string{}, m_cheat_names, true)
                      : std::vector<bool>(m_cheat_names.size(), false);
    m_cheat_focus = 0;
}

bool App::SetCheats(const std::vector<bool>& on) {
    std::string build, text;
    {
        std::lock_guard lock(m_cheats.mutex);
        if (!m_cheats.found) return false;
        build = m_cheats.build;
        text = m_cheats.text;
    }
    const std::string path = CheatFile(m_mods_app, build);
    const bool any = std::find(on.begin(), on.end(), true) != on.end();
    // the file of cheats goes in with the first one on
    if (any && !Exists(path) && !sdfile::Write(path, text, false)) return false;
    std::vector<std::pair<std::string, bool>> list;
    std::string kept; // the names on, for the library (P2)
    for (size_t i = 0; i < m_cheat_names.size(); i++) {
        const bool v = i < on.size() && on[i];
        list.push_back({m_cheat_names[i], v});
        if (v) kept += (kept.empty() ? "" : "\n") + m_cheat_names[i];
    }
    // the entries of other cheats (the user's own, other versions) stay; a copy of the file as it
    // was is kept the first time
    const std::string toggles = ContentsDir(m_mods_app) + "/cheats/toggles.txt";
    std::string old;
    sdfile::Read(toggles, old);
    if (!sdfile::Write(toggles, atmos::MergeToggles(old, list), true)) return false;
    m_cheat_on = on;
    m_cheat_on.resize(m_cheat_names.size(), false);
    SharePref(m_mods_app, "cheats", kept);
    return true;
}

void App::AfterModsChanged() {
    // Atmosphère makes romfs_metadata.bin again from what is there; one left from before can
    // keep files that are gone
    std::remove((ContentsDir(m_mods_app) + "/romfs_metadata.bin").c_str());
    struct stat st{};
    const bool bin = stat((ContentsDir(m_mods_app) + "/romfs.bin").c_str(), &st) == 0;
    const bool dir = stat((ContentsDir(m_mods_app) + "/romfs").c_str(), &st) == 0;
    if (bin && dir) Notice(TrT().ch_romfs_both);
}

} // namespace nxdock
