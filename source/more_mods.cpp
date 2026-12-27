// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Cheats and mods (10A of the visual test of phases 9 to 15): a game is chosen from what is
// installed; its page has the cheats of the library for the version installed on the left and
// the mod packages of the SD card on the right, each with a switch.
#include "app_shared.hpp"

#include "atmos.hpp"
#include <cstring>
#include "sdfile.hpp"

#include "draw.hpp"
#include "mod_name.hpp"
#include "errors.hpp"
#include "space_margin.hpp"
#include "i18n_tools.hpp"
#include "http.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"

#include "log.hpp"

#include <yyjson.h>
#include <sys/stat.h>


#include <algorithm>
#include <cmath>
#include <cstdio>

namespace nxdock {
using appui::GameVersion;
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

// An arrow that points down, drawn (the console font may not have one), centred at (cx, cy).
void DownArrow(NVGcontext* vg, float cx, float cy, float s, NVGcolor c, float width) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, cx, cy - s);
    nvgLineTo(vg, cx, cy + s * 0.9f);
    nvgMoveTo(vg, cx - s * 0.8f, cy + s * 0.1f);
    nvgLineTo(vg, cx, cy + s * 0.9f);
    nvgLineTo(vg, cx + s * 0.8f, cy + s * 0.1f);
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, width);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStroke(vg);
}

// A cloud, for a mod still in the library (#17), centred at (cx, cy).
void Cloud(NVGcontext* vg, float cx, float cy, NVGcolor c) {
    nvgBeginPath(vg);
    nvgCircle(vg, cx - 9, cy + 2, 7);
    nvgCircle(vg, cx + 1, cy - 3, 10);
    nvgCircle(vg, cx + 11, cy + 3, 6);
    nvgRoundedRect(vg, cx - 16, cy + 1, 33, 9, 4.5f);
    nvgFillColor(vg, c);
    nvgFill(vg);
}

// What the list says of the cheats of a game, up to `right`: how many there are for the version
// installed, with a tick when it has some on the card already, or for which other version there
// are. Returns the width drawn.
float CheatsTag(NVGcontext* vg, const Theme& t, float right, float cy, const CheatsOfGames& known, unsigned long long app, bool on_card) {
    const More& m = TrM();
    const auto it = known.find(app);
    if (it == known.end()) {
        // nothing in the library for it, or not known: only what is on the card
        if (!on_card) return 0;
        ui::Text(vg, right, cy, 14, t.work, m.t_mods, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        return ui::TextWidth(vg, 14, m.t_mods);
    }
    const bool has = it->second.Has();
    char text[160];
    if (!has && it->second.other == 0) std::snprintf(text, sizeof(text), "%s", m.cm_other_base);
    else if (!has) std::snprintf(text, sizeof(text), m.cm_other_fmt, VersionText(it->second.other).c_str());
    else if (it->second.count == 1) std::snprintf(text, sizeof(text), "%s", m.cm_count_one);
    else std::snprintf(text, sizeof(text), m.cm_count_fmt, it->second.count);
    const float tick = on_card ? 20 : 0, w = ui::TextWidth(vg, 14, text) + 24 + tick, x = right - w;
    if (has) {
        NVGcolor fill = t.work;
        fill.a = 0.18f;
        ui::FillRound(vg, x, cy - 13, w, 26, 13, fill);
    } else {
        ui::StrokeRound(vg, x + .5f, cy - 12.5f, w - 1, 25, 12.5f, t.line, 1.2f);
    }
    if (on_card) ui::CheckMark(vg, x + 19, cy, 10, has ? t.work : t.muted, 2.f);
    ui::Text(vg, x + 12 + tick, cy, 14, has ? t.work : t.muted, text, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
    return w;
}

} // namespace

int App::ModsCard() const {
    if (m_mods_app == 0) return 0;
    if (m_mods_fail.app == m_mods_app) return 2;
    if (m_mods_fetch_app == m_mods_app && ModsDownloading()) return 1;
    const auto mine = [this](const LibraryMod& w) { return w.app == m_mods_app; };
    if (std::any_of(m_mods_waiting.begin(), m_mods_waiting.end(), mine)) return 1;
    return 0;
}

// The card above the mods of the game (1A of #13): the zip coming down, with its bar; waiting its
// turn behind another game (2A); or in red with why it failed, and A tries again (3A).
void App::DrawModsCard(NVGcontext* vg, float x, float y, float w, int card, bool focus) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const bool failed = card == 2;
    // waiting: nothing of this game coming down now (not the bytes of the zip before)
    const bool waiting = !failed && !(ModsDownloading() && m_mods_fetch_app == m_mods_app);
    const float in = ui::EaseOut(ui::Appear(m_mods_card_at, 0.35f));
    nvgSave(vg);
    nvgTranslate(vg, (1 - in) * 18, 0);
    nvgGlobalAlpha(vg, in);
    draw::Panel(vg, t, x, y, w, 64, 12);
    NVGcolor edge = failed ? t.err : t.work;
    edge.a = failed ? 0.7f : 0.35f;
    ui::StrokeRound(vg, x + .5f, y + .5f, w - 1, 63, 12, edge, 1.2f);
    if (focus) ui::Focus(vg, t, x, y, w, 64, 12, m_time);
    // the mark: a red cross, or an arrow that bobs while the zip comes down
    const float cx = x + 30, cy = y + 24;
    nvgBeginPath(vg);
    nvgCircle(vg, cx, cy, 11);
    nvgFillColor(vg, failed ? t.err : waiting ? t.panel2 : t.work);
    nvgFill(vg);
    if (failed) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx - 4, cy - 4);
        nvgLineTo(vg, cx + 4, cy + 4);
        nvgMoveTo(vg, cx + 4, cy - 4);
        nvgLineTo(vg, cx - 4, cy + 4);
        nvgStrokeColor(vg, t.bg);
        nvgStrokeWidth(vg, 2.4f);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    } else {
        const float bob = (!waiting && ui::Lively()) ? float(std::sin(m_time * 5.2)) * 1.5f : 0.f;
        DownArrow(vg, cx, cy + bob - 0.5f, 5.5f, waiting ? t.muted : t.on_work, 2.2f);
    }
    // the zip coming down (set before its download starts), or the one that failed
    const std::string& zip = failed ? m_mods_fail.mod.name : m_mods_going.name;
    nvgSave(vg);
    nvgScissor(vg, x + 50, y, w - 68, 64);
    ui::Text(vg, x + 50, y + 20, 17, t.text, waiting ? tt.ml_lib_title : zip.c_str());
    nvgRestore(vg);
    if (failed) {
        char why[256];
        const ModsFail& f = m_mods_fail;
        if (f.write) std::snprintf(why, sizeof(why), "%s", tt.ml_fail_sd);
        else if (f.status >= 400) std::snprintf(why, sizeof(why), tt.ml_fail_code_fmt, f.status);
        else std::snprintf(why, sizeof(why), tt.ml_fail_net_fmt, draw::Size(f.at).c_str(), f.total ? draw::Size(f.total).c_str() : "?");
        ui::Marquee(vg, x + 50, y + 44, w - 68, 13, t.err, why, m_time);
    } else if (waiting) {
        ui::Text(vg, x + 50, y + 44, 13, t.muted, tt.ml_waiting_line);
    } else {
        // the line is made again twice a second, not on every frame
        if (m_mods_text_at < 0 || m_time - m_mods_text_at >= 0.5) {
            const unsigned long long done = m_mods_bytes;
            if (m_mods_text_at >= 0 && m_time > m_mods_text_at && done >= m_mods_rate_bytes) {
                const double now = double(done - m_mods_rate_bytes) / (m_time - m_mods_text_at);
                m_mods_rate = m_mods_rate > 0 ? m_mods_rate * 0.7 + now * 0.3 : now;
            }
            m_mods_rate_bytes = done;
            m_mods_text_at = m_time;
            const unsigned long long got = done, total = m_mods_total, all = total;
            char line[200];
            if (total) std::snprintf(line, sizeof(line), tt.ml_bytes_fmt, draw::Size(got).c_str(), draw::Size(total).c_str());
            else std::snprintf(line, sizeof(line), "%s", draw::Size(got).c_str());
            m_mods_line = line;
            if (m_mods_rate > 0) {
                std::snprintf(line, sizeof(line), " \xC2\xB7 %.1f MB/s", m_mods_rate / (1024.0 * 1024.0));
                m_mods_line += line;
                if (all > done) {
                    std::snprintf(line, sizeof(line), TrM().cz_left_fmt, appui::Duration(double(all - done) / m_mods_rate).c_str());
                    m_mods_line += " \xC2\xB7 ";
                    m_mods_line += line;
                }
            }
        }
        ui::Text(vg, x + 50, y + 38, 13, t.muted, m_mods_line.c_str());
        const unsigned long long got = m_mods_bytes, total = m_mods_total;
        const float frac = total ? std::clamp(float(double(got) / double(total)), 0.f, 1.f) : 0.f;
        ui::Progress(vg, t, x + 50, y + 49, w - 68, 6, frac, t.work, m_time);
    }
    nvgRestore(vg);
}

App::Cheats::~Cheats() {
    cancel = true;
    if (thread.joinable()) thread.join();
}

App::CheatsList::~CheatsList() {
    cancel = true;
    if (thread.joinable()) thread.join();
}

std::vector<int> App::ModsRows(const Space::View& v) const {
    std::vector<int> rows;
    std::vector<unsigned long long> ids;
    for (int i = 0; i < int(v.apps.size()); i++) {
        if (v.apps[size_t(i)].archived) continue;
        rows.push_back(i);
        ids.push_back(v.apps[size_t(i)].app_id);
    }
    if (m_cheats_of.empty()) return rows;
    std::vector<int> out;
    out.reserve(rows.size());
    for (const int at : CheatsFirst(ids, m_cheats_of)) out.push_back(rows[size_t(at)]);
    return out;
}

// Asks the library how many cheats each game has, once what is installed was read. A library from
// before it answers with an error: the list stays as it was, without the numbers.
void App::AskCheatsList(const Space::View& v) {
    if (m_cheats_asked || !v.scanned || v.task == Space::Task::Scan) return;
    m_cheats_asked = true;
    m_cheats_list.cancel = true;
    if (m_cheats_list.thread.joinable()) m_cheats_list.thread.join();
    m_cheats_list.cancel = false;
    m_cheats_list.fresh = false; // no thread now
    const Config c = m_link.CurrentConfig();
    std::vector<std::pair<unsigned long long, unsigned>> games;
    for (const auto& a : v.apps) {
        if (!a.archived) games.push_back({a.app_id, GameVersion(a)});
    }
    if (!c.Linked() || games.empty()) {
        m_cheats_of.clear();
        return;
    }
    m_cheats_list.thread = std::thread([this, url = c.url + "/install/cheats", key = c.key, body = CheatsAsk(games)] {
        const auto r = http::PostJsonLarge(url, body, key, 10000, 1024 * 1024, &m_cheats_list.cancel);
        CheatsOfGames found;
        if (r.status == 200) ReadCheatsOfGames(r.body, found);
        std::lock_guard lock(m_cheats_list.mutex);
        m_cheats_list.offline = r.status == 0;
        m_cheats_list.games = std::move(found);
        m_cheats_list.fresh = true;
    });
}

// Takes the answer: the games with cheats go first, and the one chosen stays chosen.
void App::FollowCheatsList(const Space::View& v) {
    CheatsOfGames found;
    {
        std::lock_guard lock(m_cheats_list.mutex);
        if (!m_cheats_list.fresh) return;
        m_cheats_list.fresh = false;
        m_cheats_offline = m_cheats_list.offline;
        found = std::move(m_cheats_list.games);
        m_cheats_list.games.clear();
    }
    const auto before = ModsRows(v);
    const int chosen = m_mods_pick > 0 && m_mods_pick < int(before.size()) ? before[size_t(m_mods_pick)] : -1;
    m_cheats_of = std::move(found);
    if (chosen < 0) return;
    const auto rows = ModsRows(v);
    m_mods_pick = int(std::find(rows.begin(), rows.end(), chosen) - rows.begin());
}

void App::OpenMods() {
    if (!m_space) m_space = std::make_unique<Space>();
    m_space->StartScan();
    m_cheats_asked = false;
    m_cheats_offline = false;
    m_mods_game = -1;
    m_mods_pick = 0;
    m_mods_from_detail = false;
    m_mods_has_cheats.clear();
    m_more = MoreScreen::Mods;
}

void App::OpenModsGame(unsigned long long app_id, const std::string& name, unsigned version) {
    m_mods_app = app_id;
    m_mods_name = name;
    m_mods_game = 1;
    m_mods_side = 0;
    m_mods_focus = 0;
    m_mods = ModPackages(ModsDir(), ModsStateDir(), app_id);
    m_mods_new.clear();
    // the mods kept in the library: only their list, each is downloaded when chosen (#17); one
    // that failed meanwhile keeps its red card, A tries it again
    ListLibraryMods(app_id);
    // the version installed, its update or the game, told by the list it was chosen in: what the
    // queue knows is read on a thread, and asking before it ended took every game for version 0,
    // so none with an update had cheats
    m_mods_version = version;
    // the cheats of the library, on a thread; the request of the game before stops at once (the
    // screen waited for it, up to 10 seconds with a slow library)
    m_cheats.cancel = true;
    if (m_cheats.thread.joinable()) m_cheats.thread.join();
    m_cheats.cancel = false;
    {
        std::lock_guard lock(m_cheats.mutex);
        m_cheats.done = false;
        m_cheats.found = false;
        m_cheats.offline = false;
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
        m_cheats.offline = r.status != 200 && r.status != 404; // 404: no cheats for this version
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
        // without its answer the list has no numbers: it says why
        if (m_cheats_offline) ui::Text(vg, kWidth - 48, 104, 14, t.muted, TrT().ch_off_title, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        const std::vector<int> rows = ModsRows(v);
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
            const bool on_card = known->second;
            float right = kWidth - 60; // where the name ends
            // the game whose mods come down shows how far, and the ones after it that they wait (#13)
            const bool going = a.app_id == m_mods_fetch_app && ModsDownloading();
            if (going) {
                const unsigned long long all = m_mods_total, done = m_mods_bytes;
                char pct[16];
                std::snprintf(pct, sizeof(pct), "%d %%", all ? int(std::min<unsigned long long>(100, done * 100 / all)) : 0);
                const float tx = kWidth - 60;
                ui::Text(vg, tx, y + 23, 14, t.work, pct, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                right = tx - ui::TextWidth(vg, 14, pct) - 12;
                DownArrow(vg, right, y + 23, 5, t.work, 1.8f);
            } else if (std::any_of(m_mods_waiting.begin(), m_mods_waiting.end(), [&a](const LibraryMod& w) { return w.app == a.app_id; })) {
                ui::Text(vg, kWidth - 60, y + 23, 14, t.muted, TrT().ml_waiting, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
                right -= ui::TextWidth(vg, 14, TrT().ml_waiting);
            } else {
                right -= CheatsTag(vg, t, kWidth - 60, y + 23, m_cheats_of, a.app_id, on_card);
            }
            ui::Marquee(vg, 60, y + 23, right - 60 - 24, 16, t.text, a.name.c_str(), m_time);
        }
        std::vector<ui::Hint> hints = {{ui::glyph::A, m.open, HidNpadButton_A}, {ui::glyph::B, s.back, HidNpadButton_B}};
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
    bool found, done, offline;
    std::string build;
    int count;
    {
        std::lock_guard lock(m_cheats.mutex);
        offline = m_cheats.offline;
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
        const char* sub = !linked ? m.need_link : !done ? m.cm_loading : offline ? tt.ch_off_title : m.cm_no_cheats;
        ui::Text(vg, lx + 18, y + 44, 13, t.muted, sub);
    } else {
        // each cheat with its switch (4A of 01/12); the file goes in with the first one turned on
        const bool file = Exists(CheatFile(m_mods_app, build));
        const int n = int(m_cheat_names.size());
        const float pitch = 60;
        const int visible = 6;
        m_cheat_focus = std::clamp(m_cheat_focus, 0, std::max(0, n - 1));
        const int first = std::clamp(m_cheat_focus - visible + 1, 0, std::max(0, n - visible));
        // the cheats are dragged too: the list of the side in focus first, the other one second
        if (m_mods_side == 0) ListArea(lx, 156, cw, visible * pitch, pitch);
        else ListArea2(lx, 156, cw, visible * pitch, pitch);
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
    // the download of a mod of the library goes first, as a card (1A of #13); in red it takes the
    // focus like a row, for A to try again (3A)
    const int card = ModsCard();
    const int lead = card == 2 ? 1 : 0;
    // the mods on the SD card, then the ones still in the library (#17), as many as fit; the list
    // scrolls with the focus
    const int local = int(m_mods.size());
    const int listed = local + int(m_mods_lib.size());
    const int slots = card ? 5 : 6;
    const int rows = lead + listed;
    if (m_mods_side == 1 && rows == 0) m_mods_side = 0;
    m_mods_focus = std::clamp(m_mods_focus, 0, std::max(0, rows - 1));
    const int at = std::max(0, m_mods_focus - lead);
    const int first = std::clamp(at - slots + 1, 0, std::max(0, listed - slots));
    float my = 156;
    if (card) {
        DrawModsCard(vg, rx, my, cw, card, card == 2 && m_mods_side == 1 && m_mods_focus == 0);
        if (card == 2) AddHit(rx, my, cw, 64, HitKind::ModRow, 100);
        my += 72;
    }
    if (listed == 0 && !card) draw::Box(vg, rx, 160, cw, 15, t.muted, m.cm_no_mods);
    // the mods are dragged from either side: the one dragged takes the focus (ListDragStarts)
    if (m_mods_side == 1 || m_list_pitch == 0) ListArea(rx, my, cw, slots * 72.f, 72);
    else ListArea2(rx, my, cw, slots * 72.f, 72);
    ui::ScrollThumb(vg, t, rx + cw + 8, my, slots * 72.f - 8, float(first), float(slots), float(listed), "mods");
    for (int i = first; i < listed && i < first + slots; i++) {
        const float y = my + (i - first) * 72;
        const int row = lead + i;
        const bool focus = m_mods_side == 1 && m_mods_focus == row;
        if (i >= local) {
            // a mod of the library not on the SD card: the whole row is its button (#17)
            const LibraryMod& mod = m_mods_lib[size_t(i - local)];
            const bool going = ModsDownloading() && m_mods_going.app == mod.app && m_mods_going.file == mod.file;
            const bool queued = !going && std::any_of(m_mods_waiting.begin(), m_mods_waiting.end(), [&mod](const LibraryMod& w) {
                return w.app == mod.app && w.file == mod.file;
            });
            draw::Panel(vg, t, rx, y, cw, 64, 12);
            if (focus) ui::Focus(vg, t, rx, y, cw, 64, 12, m_time);
            AddHit(rx, y, cw, 64, HitKind::ModRow, 100 + row);
            nvgSave(vg);
            nvgScissor(vg, rx + 18, y, cw - 120, 64);
            ui::Text(vg, rx + 18, y + 22, 17, t.text, mod.title.c_str());
            ui::Text(vg, rx + 18, y + 44, 13, t.muted, mod.sub.c_str());
            nvgRestore(vg);
            const float cx = rx + cw - 44, cy = y + 32;
            if (queued) {
                ui::Text(vg, rx + cw - 18, cy, 14, t.muted, tt.ml_waiting, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            } else {
                // a cloud with an arrow; it bobs while the zip comes down
                Cloud(vg, cx, cy, going ? t.work : t.panel2);
                const float bob = (going && ui::Lively()) ? float(std::sin(m_time * 5.2)) * 1.5f : 0.f;
                DownArrow(vg, cx, cy + 1 + bob, 4.5f, going ? t.on_work : t.work, 2.f);
            }
            continue;
        }
        const auto& p = m_mods[size_t(i)];
        // a mod that just came from the library slides in where its row of the cloud was
        const float in = m_mods_new.count(p.name) ? ui::EaseOut(ui::Appear(m_mods_new_at, 0.4f)) : 1.f;
        nvgSave(vg);
        nvgTranslate(vg, (1 - in) * 24, 0);
        nvgGlobalAlpha(vg, in);
        draw::Panel(vg, t, rx, y, cw, 64, 12);
        if (focus) ui::Focus(vg, t, rx, y, cw, 64, 12, m_time);
        AddHit(rx, y, cw, 64, HitKind::ModRow, 100 + row);
        nvgSave(vg);
        nvgScissor(vg, rx + 18, y, cw - 110, 64);
        ui::Text(vg, rx + 18, y + 22, 17, t.text, p.title.c_str());
        char sub[200];
        std::snprintf(sub, sizeof(sub), m.cm_mod_files_fmt, p.files, draw::Size(p.bytes).c_str());
        if (p.on && (!p.over.empty() || p.over_before)) {
            // the mod it went over (#14)
            const size_t n = std::strlen(sub);
            if (!p.over.empty()) std::snprintf(sub + n, sizeof(sub) - n, m.mo_row_fmt, ModTitleOf(m_mods, p.over).c_str());
            else std::snprintf(sub + n, sizeof(sub) - n, "%s", m.mo_row_before);
        }
        ui::Text(vg, rx + 18, y + 44, 13, t.muted, sub);
        nvgRestore(vg);
        draw::Toggle(vg, t, rx + cw - 72, y + 32, p.on, "mod:" + p.name);
        nvgRestore(vg);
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
    if (card == 2 && m_mods_side == 1 && m_mods_focus == 0) hints = {{ui::glyph::A, s.retry, HidNpadButton_A}, {ui::glyph::B, s.back, HidNpadButton_B}};
    else if (m_mods_side == 1 && CloudModRow(m_mods_focus) >= 0) hints = {{ui::glyph::A, tt.ml_download, HidNpadButton_A}, {ui::glyph::B, s.back, HidNpadButton_B}};
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::UpdateMods(u64 down, u64 held) {
    const More& m = TrM();
    if (m_mods_game < 0) {
        const auto v = m_space ? m_space->Snapshot() : Space::View{};
        AskCheatsList(v);
        FollowCheatsList(v);
        const std::vector<int> rows = ModsRows(v);
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_mods_pick > 0) m_mods_pick--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_mods_pick < int(rows.size()) - 1) m_mods_pick++;
        if (down & HidNpadButton_B) m_more = MoreScreen::Tiles;
        if ((down & HidNpadButton_A) && m_mods_pick < int(rows.size())) {
            const auto& a = v.apps[size_t(rows[size_t(m_mods_pick)])];
            OpenModsGame(a.app_id, a.name, GameVersion(a));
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
    // the red card of a download that failed is the first row of the mods (3A of #13); the mods of
    // the library not on the SD card come after the ones on it (#17)
    const int card = ModsCard();
    const int lead = card == 2 ? 1 : 0;
    const int rows = lead + int(m_mods.size()) + int(m_mods_lib.size());
    if (Repeat(down, held, HidNpadButton_AnyLeft)) m_mods_side = 0;
    if (Repeat(down, held, HidNpadButton_AnyRight) && rows > 0) m_mods_side = 1;
    if (m_mods_side == 1) {
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_mods_focus > 0) m_mods_focus--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_mods_focus < rows - 1) m_mods_focus++;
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
    // a mod of the library comes down when chosen, if it fits with the ones before it and the room
    // every work leaves free (#17), as when a mod is turned on
    const auto want = [&](const LibraryMod& mod) {
        if (ModQueued(mod)) return; // coming down or waiting already: nothing to count twice
        if (mod.size) {
            unsigned long long need = mod.size;
            for (const auto& w : m_mods_waiting) need += w.size;
            if (ModsDownloading() && m_mods_total > m_mods_bytes) need += m_mods_total - m_mods_bytes;
            long long free_bytes = -1, total_bytes = -1;
            SdChecker::Space(free_bytes, total_bytes);
            if (free_bytes >= 0 && need + RoomMargin(total_bytes) > (unsigned long long)free_bytes) {
                fail(TrM().e_space_t, TrM().e_space_d, mod.title + " \xC2\xB7 " + draw::Size(mod.size));
                return;
            }
        }
        WantLibraryMod(mod);
    };
    if (lead && m_mods_focus == 0) {
        want(m_mods_fail.mod); // that zip again, from its start; it waits if another is coming
        return;
    }
    if (const int cloud = CloudModRow(m_mods_focus); cloud >= 0) {
        want(m_mods_lib[size_t(cloud)]);
        return;
    }
    const int index = m_mods_focus - lead;
    if (index < 0 || index >= int(m_mods.size())) return;
    if (m_mod_work.running) return; // one at a time
    const ModPackage p = m_mods[size_t(index)];
    if (!p.on) {
        // the files of the package must fit, with the room every work leaves free: a large mod
        // filled the card before it failed, and every other work failed meanwhile
        long long free_bytes = -1, total_bytes = -1;
        SdChecker::Space(free_bytes, total_bytes);
        if (free_bytes >= 0 && p.bytes + RoomMargin(total_bytes) > (unsigned long long)free_bytes) {
            fail(TrM().e_space_t, TrM().e_space_d, p.title + " \xC2\xB7 " + draw::Size(p.bytes));
            return;
        }
    }
    if (p.on) {
        // the ones turned on over it go off first, after a question (3A of #14)
        std::vector<ModPackage> first;
        for (const auto& n : ModsOver(ModsStateDir(), m_mods_app, p.name)) {
            ModPackage q;
            q.name = n;
            q.title = n;
            for (const auto& o : m_mods) {
                if (SafeModName(o.name) == n || o.name == n) q = o; // by its safe name, or its name from before (#15)
            }
            first.push_back(q);
        }
        if (!first.empty()) {
            std::string names;
            for (const auto& q : first) names += (names.empty() ? "" : ", ") + q.title;
            m_mod_ask = p;
            m_mod_ask_first = first;
            m_tool = ToolDialog{};
            char text[300];
            std::snprintf(text, sizeof(text), m.mo_off_title_fmt, p.title.c_str());
            m_tool.title = text;
            std::snprintf(text, sizeof(text), m.mo_off_body_fmt, names.c_str());
            m_tool.body = text;
            m_tool.primary = m.mo_off_go;
            OpenDialog(DialogKind::ModOffBoth);
            return;
        }
    }
    StartModWork(p, !p.on, false, {});
}

void App::StartModWork(const ModPackage& p, bool install, bool over, std::vector<ModPackage> first) {
    // on a thread: the screen keeps drawing and HOME answers while a large mod is written
    if (m_mod_work.thread.joinable()) m_mod_work.thread.join();
    m_mod_work.install = install;
    m_mod_work.over = over;
    m_mod_work.ok = false;
    m_mod_work.conflict.clear();
    m_mod_work.found = {};
    m_mod_work.name = p.title; // shown in its notices and questions
    m_mod_work.pkg = p;
    m_mod_work.first = first;
    m_mod_work.app = m_mods_app;
    m_mod_work.done = false;
    m_mod_work.running = true;
    NoticeBusy(p.title);
    m_mod_work.thread = std::thread([this, p, install, over, first = std::move(first), app = m_mods_app] {
        net::Awake awake; // a large mod takes minutes to write
        if (install) {
            std::string conflict;
            m_mod_work.ok = InstallMod(p, app, ContentsDir(app), ModsStateDir(), conflict, over, &m_mod_work.found);
            if (!m_mod_work.ok && conflict.empty()) {
                // why the SD card said no, read at once (#15)
                const int e = ModErrno();
                log_write("[NXDock] mods: could not turn a mod on (errno %d, result 0x%X)\n", e, unsigned(fsdevGetLastResult()));
            }
            // what was written goes again (and what it went over comes back)
            if (!m_mod_work.ok && (over || conflict.empty())) {
                RemoveMod(p, app, ContentsDir(app), ModsStateDir());
                conflict.clear();
            }
            m_mod_work.conflict = conflict;
        } else {
            bool ok = true;
            for (const auto& q : first) ok = RemoveMod(q, app, ContentsDir(app), ModsStateDir()) && ok;
            m_mod_work.ok = ok && RemoveMod(p, app, ContentsDir(app), ModsStateDir());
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
    const ModConflict& f = m_mod_work.found;
    char text[300];
    if (!m_mod_work.ok && !m_mod_work.conflict.empty() && f.files > 0 && m_mods_app == m_mod_work.app) {
        // it would go over another mod's files: asked, Cancel in focus (1A of #14)
        m_mod_ask = m_mod_work.pkg;
        m_mod_ask_first.clear();
        m_tool = ToolDialog{};
        const char* name = m_mod_work.name.c_str();
        const std::string& owner = ModTitleOf(m_mods, f.owner);
        if (!f.owner.empty()) std::snprintf(text, sizeof(text), m.mo_title_fmt, name, owner.c_str());
        else std::snprintf(text, sizeof(text), m.mo_title_before_fmt, name);
        m_tool.title = text;
        if (!f.owner.empty()) std::snprintf(text, sizeof(text), m.mo_body_fmt, f.files, owner.c_str());
        else std::snprintf(text, sizeof(text), m.mo_body_before_fmt, f.files);
        m_tool.body = text;
        m_tool.primary = m.mo_go;
        OpenDialog(DialogKind::ModOver);
    } else if (!m_mod_work.ok) {
        if (!m_mod_work.conflict.empty()) fail(m.cm_conflict_t, m.cm_conflict_d, m_mod_work.conflict);
        else fail(m.cm_failed_t, m.cm_failed_d, m_mod_work.name);
    } else if (m_mod_work.install && m_mod_work.over && !f.owner.empty()) {
        std::snprintf(text, sizeof(text), m.mo_on_fmt, m_mod_work.name.c_str(), ModTitleOf(m_mods, f.owner).c_str());
        NoticeOk(text);
    } else if (!m_mod_work.install && !m_mod_work.first.empty()) {
        std::snprintf(text, sizeof(text), m.mo_off_done_fmt, m_mod_work.first.front().title.c_str(), m_mod_work.name.c_str());
        NoticeOk(text);
    } else if (!m_mod_work.install && (!m_mod_work.pkg.over.empty() || m_mod_work.pkg.over_before)) {
        NoticeOk(m.mo_back);
    } else {
        NoticeOk(m_mod_work.install ? m.cm_put : m.cm_removed);
    }
    if (m_mods_app == m_mod_work.app) {
        const std::string focus = ModsFocusKey(); // the same row keeps the focus
        m_mods = ModPackages(ModsDir(), ModsStateDir(), m_mods_app);
        ModsRefocus(focus);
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
