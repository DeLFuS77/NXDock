// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The study of installers of 01/12, the parts that go with the library app: checking every game
// when the library asks (P5) and repairing one, getting this console ready from what another one had,
// with its saves (P3), and the mods the user keeps in the library (P6).
#include "app_shared.hpp"

#include "http.hpp"
#include "log.hpp"
#include "mod_name.hpp"
#include "sdfile.hpp"

#include <yyjson.h>

#include <sys/stat.h>

#include <cerrno>

namespace nxdock {

using namespace appui;

namespace {

std::string Tid(unsigned long long id) {
    char t[20];
    std::snprintf(t, sizeof(t), "%016llX", id);
    return t;
}

// What the library tells of the other consoles of the user (GET /install/consoles/others).
std::vector<App::PrepConsole> ParseOthers(const std::string& json) {
    std::vector<App::PrepConsole> out;
    yyjson_doc* doc = yyjson_read(json.data(), json.size(), 0);
    if (!doc) return out;
    size_t i, n;
    yyjson_val* v;
    yyjson_arr_foreach(yyjson_doc_get_root(doc), i, n, v) {
        App::PrepConsole c;
        const char* id = yyjson_get_str(yyjson_obj_get(v, "id"));
        const char* name = yyjson_get_str(yyjson_obj_get(v, "name"));
        c.id = id ? id : "";
        c.name = name ? name : "";
        c.when = yyjson_get_sint(yyjson_obj_get(v, "when"));
        size_t j, m;
        yyjson_val* it;
        yyjson_arr_foreach(yyjson_obj_get(v, "items"), j, m, it) {
            App::PrepItem p;
            const char* tid = yyjson_get_str(yyjson_obj_get(it, "titleId"));
            const char* type = yyjson_get_str(yyjson_obj_get(it, "type"));
            p.title_id = tid ? std::strtoull(tid, nullptr, 16) : 0;
            p.type = type ? type : "";
            p.version = unsigned(yyjson_get_uint(yyjson_obj_get(it, "version")));
            if (p.title_id) c.items.push_back(p);
        }
        if (!c.id.empty()) out.push_back(std::move(c));
    }
    yyjson_doc_free(doc);
    return out;
}

} // namespace

// ---- what the library asks besides installing and removing ----

bool App::FollowStudyAsks() {
    if (m_study_asks.empty()) return false;
    const PushItem p = m_study_asks.front();
    m_study_asks.pop_front();
    const Tools& tt = TrT();
    if (p.action == "verify-all") {
        if (m_vall_running && m_vall.url == m_link.CurrentConfig().url) {
            // already at it: it goes on, never from the first game again
            m_push->Answer(p.id, true);
            PostVerifyAll();
            return false;
        }
        OpenVerifyAll({p.id});
        return true;
    }
    if (p.action == "repair") {
        const unsigned long long app = p.title_id & ~0x1FFFULL;
        const Game* g = LibraryGame(app);
        OpenDialog(DialogKind::PushRepair);
        m_dialog.push = {p.id};
        m_dialog.ids = {app};
        m_dialog.text = g ? g->name : !p.game.empty() ? p.game : Tid(app);
        return true;
    }
    if (p.action == "prepare") {
        m_push->Answer(p.id, true);
        OpenPrepare(p.from);
        m_tab = Tab::More;
        (void)tt;
        return true;
    }
    m_push->Answer(p.id, false);
    return false;
}

// ---- P5: every game checked, one after another ----

void App::OpenVerifyAll(std::vector<std::string> asks) {
    int games = 0;
    if (m_queue) {
        for (const auto& [app, st] : m_queue->Installed()) games += st.base;
    }
    OpenDialog(DialogKind::PushVerifyAll);
    m_dialog.push = std::move(asks);
    m_dialog.entry = games;
    m_dialog.from = LibraryName();
    if (m_vall_kept) m_dialog.focus = 1; // going on in focus, as an install that stopped
}

// One cut by closing NXDock, looked for once in each library: the library is told it stopped.
void App::LookForVerifyAll(const std::string& url) {
    if (m_vall_looked == url || m_vall_running) return;
    m_vall_looked = url;
    m_vall_kept = LoadVerifyRound(kVerifyRound, url, std::time(nullptr), m_vall);
    if (m_vall_kept) PostVerifyAll("cut");
}

void App::KeepVerifyAll() {
    m_vall.when = std::time(nullptr);
    SaveVerifyRound(kVerifyRound, m_vall);
}

void App::StartVerifyAll() {
    const auto installed = m_queue ? m_queue->Installed() : std::map<u64, InstalledState>{};
    const auto here = [&installed](unsigned long long app) {
        const auto it = installed.find(app);
        return it != installed.end() && it->second.base;
    };
    if (m_vall_kept) {
        // the games left, without the ones removed since
        std::vector<unsigned long long> left(m_vall.apps.begin() + std::ptrdiff_t(m_vall.at), m_vall.apps.end());
        if (!installed.empty()) std::erase_if(left, [&here](unsigned long long app) { return !here(app); });
        m_vall.apps.resize(m_vall.at);
        m_vall.apps.insert(m_vall.apps.end(), left.begin(), left.end());
    } else {
        m_vall = VerifyRound{};
        m_vall.url = m_link.CurrentConfig().url;
        for (const auto& [app, st] : installed) {
            if (st.base) m_vall.apps.push_back(app);
        }
        m_vall_views.clear();
    }
    m_vall.asked = false; // cut once more, it is asked about again
    m_vall_kept = false;
    m_vall_started = false;
    m_vall_running = m_vall.Left();
    if (m_vall_running) KeepVerifyAll();
    else ForgetVerifyRound(kVerifyRound);
    PostVerifyAll();
}

// The library takes it back, also while its question is on the screen or another window is open.
void App::StopVerifyAll(const std::string& id) {
    std::erase_if(m_study_asks, [](const PushItem& p) { return p.action == "verify-all"; });
    if (m_dialog.kind == DialogKind::PushVerifyAll) m_dialog = Dialog{};
    if (m_vall_running || m_vall_kept) {
        if (m_vall_running) {
            if (m_vall_started) m_queue->CancelVerify();
            char text[160];
            std::snprintf(text, sizeof(text), TrT().va_stopped_fmt, int(m_vall.at), int(m_vall.apps.size()));
            Notice(text);
        }
        m_vall_running = m_vall_started = m_vall_kept = false;
        ForgetVerifyRound(kVerifyRound);
        PostVerifyAll("asked");
    }
    m_push->Answer(id, true);
}

// What a game of the round turned out to be: the damaged ones are told with their parts.
void App::NoteVerified(unsigned long long app, const InstallQueue::VerifyView& v) {
    VerifyRound::Bad bad;
    bad.failed = R_FAILED(v.rc); // not finished (an error, or stopped): not called sound
    for (const auto& c : v.result) {
        if (c.bad.empty()) continue;
        InstalledApp::Content ct{c.key.id, c.key.version, c.key.type, c.nand, 0, 0};
        bad.parts.push_back(ContentLabel(ct, app));
    }
    if (bad.parts.empty() && !bad.failed) {
        m_vall.bad.erase(app);
        return;
    }
    const Game* g = LibraryGame(app);
    bad.name = g ? g->name : Tid(app);
    if (!g && m_space) {
        for (const auto& a : m_space->Snapshot().apps) {
            if (a.app_id == app && !a.name.empty()) bad.name = a.name;
        }
    }
    m_vall.bad[app] = std::move(bad);
}

void App::PostVerifyAll(const char* stopped) {
    // only to the library that asked for it
    if (m_push && m_link.CurrentConfig().url == m_vall.url) m_push->Post("/install/verify/result", VerifyRoundJson(m_vall, m_vall_running, stopped));
}

void App::FollowVerifyAll() {
    if (!m_queue) return;
    // a repair asked for a game not checked in this round: checked first, then repaired
    if (m_repair_after && !m_vall_running) {
        if (!m_repair_started) {
            m_repair_started = m_queue->StartVerify(m_repair_after);
            return;
        }
        const auto v = m_queue->GetVerify();
        if (!v.done || v.app != m_repair_after) return;
        const unsigned long long app = m_repair_after;
        m_repair_after = 0;
        m_repair_started = false;
        m_vall_views[app] = v;
        RepairFromView(app);
        return;
    }
    if (!m_vall_running) return;
    const auto ended = [this] {
        m_vall_running = false;
        ForgetVerifyRound(kVerifyRound);
        PostVerifyAll();
    };
    if (!m_vall_started) {
        if (!m_vall.Left()) {
            ended();
            return;
        }
        m_vall_started = m_queue->StartVerify(m_vall.apps[m_vall.at]); // waits while something installs
        if (m_vall_started) {
            char text[160];
            std::snprintf(text, sizeof(text), TrT().va_running_fmt, int(m_vall.at) + 1, int(m_vall.apps.size()));
            NoticeBusy(text);
        }
        return;
    }
    const unsigned long long app = m_vall.apps[m_vall.at];
    const auto v = m_queue->GetVerify();
    if (!v.done || v.app != app) return;
    m_vall_views[app] = v;
    NoteVerified(app, v);
    m_vall.at++;
    m_vall_started = false;
    if (!m_vall.Left()) {
        ended();
        char text[160];
        std::snprintf(text, sizeof(text), TrT().va_done_fmt, int(m_vall.bad.size()));
        if (!m_vall.bad.empty()) Notice(text);
        else NoticeOk(text);
        return;
    }
    KeepVerifyAll();
    PostVerifyAll();
}

void App::RepairFromView(unsigned long long app) {
    const Game* g = LibraryGame(app);
    const auto it = m_vall_views.find(app);
    if (!g || it == m_vall_views.end()) {
        Notice(Tr().repair_missing);
        return;
    }
    std::vector<InstallJob> jobs;
    if (!RepairJobsFor(*g, it->second, jobs)) {
        Notice(Tr().repair_missing);
        return;
    }
    if (jobs.empty()) return; // nothing damaged
    AddJobs(std::move(jobs));
    NoticeOk(TrM().ck_queued);
}

void App::RepairAsked(unsigned long long app) {
    // checked in this round: repaired from what it found; else checked first
    if (m_vall_views.count(app)) {
        RepairFromView(app);
        return;
    }
    m_repair_after = app;
    m_repair_started = false;
}

// ---- P3: get this console ready ----

void App::OpenPrepare(const std::string& from) {
    const Config c = m_link.CurrentConfig();
    if (!c.Linked()) {
        Notice(TrM().need_link);
        return;
    }
    m_prep_from = from;
    m_prep_focus = 0;
    m_prep_off.clear();
    m_prep_ready = false;
    {
        std::lock_guard lock(m_prep_mutex);
        m_prep_consoles.clear();
    }
    if (m_prep_thread.joinable()) m_prep_thread.join();
    m_prep_thread = std::thread([this, url = c.url, key = c.key] {
        const auto r = http::GetLarge(url + "/install/consoles/others", key, 10000, 4 * 1024 * 1024);
        auto list = r.status == 200 ? ParseOthers(r.body) : std::vector<PrepConsole>{};
        std::lock_guard lock(m_prep_mutex);
        m_prep_consoles = std::move(list);
        m_prep_ready = true;
    });
    // the copies of the saves of the library, to say which game has one
    if (!m_vault) m_vault = std::make_unique<Vault>();
    m_vault->StartList(c.url, c.key);
    m_more = MoreScreen::Prepare;
    m_more_at = m_time;
}

std::vector<App::PrepRow> App::PrepRows() {
    std::vector<PrepRow> rows;
    std::lock_guard lock(m_prep_mutex);
    if (m_prep_consoles.empty()) return rows;
    // the console asked by the library, or the one in focus
    int src = 0;
    for (int i = 0; i < int(m_prep_consoles.size()); i++) {
        if (m_prep_consoles[size_t(i)].id == m_prep_from) src = i;
    }
    m_prep_src = src;
    const auto& c = m_prep_consoles[size_t(src)];
    const auto installed = m_queue ? m_queue->Installed() : std::map<u64, InstalledState>{};
    const auto library = m_vault ? m_vault->Snapshot().library : std::vector<LibrarySave>{};
    for (const auto& it : c.items) {
        if (it.type != "game") continue;
        const Game* g = LibraryGame(it.title_id);
        if (!g) continue; // only what the library has
        const auto inst = installed.find(it.title_id);
        if (inst != installed.end() && inst->second.base) continue; // already here
        PrepRow r;
        r.app = it.title_id;
        r.name = g->name;
        // the game, the update it had (or the newest under it) and its DLC
        const CatalogFile* base = nullptr;
        const CatalogFile* update = nullptr;
        unsigned want = 0;
        std::set<unsigned long long> dlc;
        for (const auto& x : c.items) {
            if ((x.title_id & ~0x1FFFULL) != it.title_id) continue;
            if (x.type == "update") want = std::max(want, x.version);
            if (x.type == "dlc") dlc.insert(x.title_id);
        }
        for (const auto& f : g->files) {
            if (f.kind == CatalogFile::Kind::Game && (!base || f.version > base->version)) base = &f;
            if (f.kind == CatalogFile::Kind::Update && want && f.version <= want && (!update || f.version > update->version)) update = &f;
        }
        if (!base) continue;
        r.files.push_back(int(base - g->files.data()));
        r.bytes += base->size;
        if (update) {
            r.files.push_back(int(update - g->files.data()));
            r.bytes += update->size;
            r.update = update->version;
        }
        for (const auto& f : g->files) {
            if (f.kind == CatalogFile::Kind::Dlc && dlc.count(f.title_id)) {
                r.files.push_back(int(&f - g->files.data()));
                r.bytes += f.size;
                r.dlc++;
            }
        }
        // its newest copy of a user's save in the library
        for (const auto& s : library) {
            if (s.title_id != Tid(it.title_id) || Vault::KindOf(s) != 0) continue;
            if (!r.save || s.when > r.save_when) {
                r.save = true;
                r.save_when = s.when;
                r.save_who = s.account;
            }
        }
        rows.push_back(std::move(r));
    }
    std::sort(rows.begin(), rows.end(), [](const PrepRow& a, const PrepRow& b) { return a.name < b.name; });
    return rows;
}

void App::DrawPrepare(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    ui::Title(vg, 48, 104, 22, t.text, tt.pr_tile);
    ui::Text(vg, 48, 134, 14, t.muted, tt.pr_sub);
    if (!m_prep_ready) {
        ui::Text(vg, 48, 180, 15, t.muted, tt.pr_loading);
        ui::HintBar(vg, t, nullptr, {{ui::glyph::B, Tr().back, HidNpadButton_B}}, m_hint_rects);
        return;
    }
    std::vector<std::string> names;
    {
        std::lock_guard lock(m_prep_mutex);
        for (const auto& c : m_prep_consoles) names.push_back(c.name.empty() ? std::string(tt.pr_other) : c.name);
    }
    if (names.empty()) {
        draw::Box(vg, 48, 170, kWidth - 96, 15, t.muted, tt.pr_none);
        ui::HintBar(vg, t, nullptr, {{ui::glyph::B, Tr().back, HidNpadButton_B}}, m_hint_rects);
        return;
    }
    // the consoles to take from, as chips (48 px for a finger)
    float x = ui::Text(vg, 48, 172, 14, t.muted, tt.pr_from) + 12;
    for (int i = 0; i < int(names.size()); i++) {
        const float w = ui::Chip(vg, t, x, 155, names[size_t(i)].c_str(), i == m_prep_src);
        AddHit(x - 4, 148, w + 8, 48, HitKind::PrepSource, i, 17);
        x += w + 10;
    }
    const auto rows = PrepRows();
    const int n = int(rows.size());
    m_prep_focus = std::clamp(m_prep_focus, 0, n); // n: the button
    const float top = 200, pitch = 70;
    const int visible = 5;
    const int first = std::clamp(m_prep_focus - visible + 1, 0, std::max(0, n - visible));
    ListArea(48, top, kWidth - 96, visible * pitch, pitch);
    unsigned long long bytes = 0;
    int games = 0, saves = 0;
    for (const auto& r : rows) {
        if (m_prep_off.count(r.app)) continue;
        bytes += r.bytes;
        games++;
        saves += r.save;
    }
    // the list scrolls smoothly and the focus glides from row to row (2A of the polish)
    const float scroll = m_glide_prep_scroll.Step(first * pitch);
    const int from = std::max(0, int(scroll / pitch));
    nvgSave(vg);
    nvgScissor(vg, 0, top - 10, kWidth, visible * pitch + 2);
    for (int i = from; i < n && i <= from + visible; i++) {
        const auto& r = rows[size_t(i)];
        const float y = top + i * pitch - scroll;
        const float in = ui::EaseOut(ui::Appear(m_more_at + 0.05 * (i - from), 0.3f));
        nvgSave(vg);
        nvgTranslate(vg, (1 - in) * 30, 0);
        nvgGlobalAlpha(vg, in);
        draw::Panel(vg, t, 48, y, kWidth - 96, pitch - 8, ui::kRowR);
        const float hy = std::max(y, top), hb = std::min(y + pitch - 8, top + visible * pitch);
        if (hb > hy) AddHit(48, hy, kWidth - 96, hb - hy, HitKind::PrepRow, i, ui::kRowR);
        draw::TickBox(vg, t, 64, y + (pitch - 8) / 2, !m_prep_off.count(r.app), "prep:" + std::to_string(r.app));
        const Game* g = LibraryGame(r.app);
        const int image = g ? m_covers.Get(g->cover) : 0;
        ui::Cover(vg, t, 98, y + 6, 50, PlaceholderColor(g ? g->key : r.name), Initial(r.name).c_str(), nullptr, false, false, 8, image);
        nvgSave(vg);
        nvgIntersectScissor(vg, 162, y, kWidth - 96 - 420, pitch);
        ui::Text(vg, 162, y + 21, 17, t.text, r.name.c_str());
        std::string what = Tr().base_game;
        if (r.update) what += " + " + VersionText(r.update);
        if (r.dlc) what += " + " + std::to_string(r.dlc) + " DLC";
        ui::Text(vg, 162, y + 44, 13.5f, t.muted, (what + " \xC2\xB7 " + draw::Size(r.bytes)).c_str());
        nvgRestore(vg);
        char tag[200];
        if (r.save) std::snprintf(tag, sizeof(tag), tt.pr_save_fmt, r.save_who.empty() ? "?" : r.save_who.c_str(), WhenText(r.save_when).c_str());
        else std::snprintf(tag, sizeof(tag), "%s", tt.pr_no_save);
        const float tw = ui::TextWidth(vg, 13, tag) + 18;
        NVGcolor tc = r.save ? t.ok : t.muted;
        NVGcolor tb = tc;
        tb.a = 0.18f;
        ui::FillRound(vg, kWidth - 64 - tw, y + (pitch - 8) / 2 - 11, tw, 22, 11, tb);
        ui::Text(vg, kWidth - 64 - tw / 2, y + (pitch - 8) / 2, 13, tc, tag, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgRestore(vg);
    }
    if (m_prep_focus < n) {
        ui::Focus(vg, t, 48, top + m_glide_prep_focus.Step(m_prep_focus * pitch) - scroll, kWidth - 96, pitch - 8, ui::kRowR, m_time);
    } else {
        m_glide_prep_focus = {}; // on the button: back on the list, the focus starts from where it is
    }
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, kWidth - 38, top, visible * pitch - 8, scroll, visible * pitch, float(n) * pitch, "prepare");
    // what it all takes, whether it fits, and the button
    const bool fits = m_sd_free_bytes >= 0 && bytes + RoomMargin(m_sd_total_bytes) <= u64(m_sd_free_bytes);
    char total[300];
    std::snprintf(total, sizeof(total), tt.pr_total_fmt, games, draw::Size(bytes).c_str(), fits ? tt.pr_fits : tt.pr_no_fit, saves);
    const float fy = 560;
    ui::Text(vg, 48, fy + 22, 15, fits ? t.text : t.orange, total);
    ui::Text(vg, 48, fy + 46, 13, t.muted, tt.pr_note);
    const float bw = ui::TextWidth(vg, 19, tt.pr_go) + 80, bx = kWidth - 48 - bw;
    if (m_prep_focus == n) ui::Focus(vg, t, bx, fy + 4, bw, 52, 12, m_time);
    ui::FillRound(vg, bx, fy + 4, bw, 52, 12, games ? t.work : t.panel2);
    ui::Symbol(vg, t, bx + 30, fy + 30, 22, ui::glyph::A, games ? t.on_work : t.muted, HidNpadButton_A);
    ui::Text(vg, bx + 50, fy + 30, 19, games ? t.on_work : t.muted, tt.pr_go);
    AddHit(bx, fy + 4, bw, 52, HitKind::PrepGo, 0);
    std::vector<ui::Hint> hints = {{ui::glyph::A, m_prep_focus == n ? tt.pr_go : TrM().ac_mark, HidNpadButton_A}};
    if (names.size() > 1) hints.push_back({ui::glyph::ZR, tt.pr_other, HidNpadButton_ZR});
    hints.push_back({ui::glyph::B, Tr().back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::UpdatePrepare(u64 down, u64 held) {
    if (down & HidNpadButton_B) {
        m_more = MoreScreen::Tiles;
        return;
    }
    if (!m_prep_ready) return;
    int consoles = 0;
    {
        std::lock_guard lock(m_prep_mutex);
        consoles = int(m_prep_consoles.size());
        if ((down & (HidNpadButton_ZL | HidNpadButton_ZR)) && consoles > 1) {
            const int next = (m_prep_src + ((down & HidNpadButton_ZL) ? consoles - 1 : 1)) % consoles;
            m_prep_from = m_prep_consoles[size_t(next)].id;
            m_prep_focus = 0;
            m_prep_off.clear();
            m_more_at = m_time;
        }
    }
    const auto rows = PrepRows();
    const int n = int(rows.size());
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_prep_focus > 0) m_prep_focus--;
    if (Repeat(down, held, HidNpadButton_AnyDown) && m_prep_focus < n) m_prep_focus++;
    if (!(down & HidNpadButton_A)) return;
    if (m_prep_focus < n) {
        const unsigned long long app = rows[size_t(m_prep_focus)].app;
        if (!m_prep_off.erase(app)) m_prep_off.insert(app);
        return;
    }
    // into the queue, each save behind its game
    std::vector<InstallJob> jobs;
    int games = 0;
    for (const auto& r : rows) {
        if (m_prep_off.count(r.app)) continue;
        const Game* g = LibraryGame(r.app);
        if (!g) continue;
        for (const int f : r.files) jobs.push_back(JobFor(*g, g->files[size_t(f)]));
        if (r.save) m_prep_restore.insert(r.app);
        games++;
    }
    if (jobs.empty()) return;
    AddJobs(std::move(jobs));
    char text[200];
    std::snprintf(text, sizeof(text), TrT().pr_queued_fmt, games);
    NoticeOk(text);
    m_more = MoreScreen::Tiles;
    m_tab = Tab::Queue;
}

void App::FollowPrepareRestore() {
    if (m_prep_restore.empty() || !m_queue || !m_vault || m_vault->Busy()) return;
    const Config c = m_link.CurrentConfig();
    if (!c.Linked()) return;
    // the restore started last, once the vault has ended it: its error says how it went
    if (m_prep_restoring) {
        const auto v = m_vault->Snapshot();
        if (v.finished == m_prep_finished) return;
        (v.error.empty() ? m_prep_ok : m_prep_bad).insert(m_prep_restoring);
        m_prep_restoring = 0;
    }
    const auto installed = m_queue->Installed();
    const auto jobs = QueueJobs();
    for (const unsigned long long app : std::vector<unsigned long long>(m_prep_restore.begin(), m_prep_restore.end())) {
        const auto it = installed.find(app);
        if (it == installed.end() || !it->second.base) continue;
        // its update and DLC first: then it is the game as it was
        const bool pending = std::any_of(jobs.begin(), jobs.end(), [app](const InstallJob& j) {
            return (j.title_id & ~0x1FFFULL) == app && (j.state == InstallJob::State::Waiting || j.state == InstallJob::State::Running);
        });
        if (pending) continue;
        // the newest copy of each user of this console, by the name of the account; with one user,
        // the newest of any
        const auto users = m_vault->Users();
        const auto library = m_vault->Snapshot().library;
        for (const auto& u : users) {
            const std::string key = std::to_string(app) + "/" + u.name;
            if (m_prep_restored.count(key)) continue;
            const LibrarySave* best = nullptr;
            for (const auto& s : library) {
                if (s.title_id != Tid(app) || Vault::KindOf(s) != 0) continue;
                const bool mine = s.account == u.name || users.size() == 1;
                if (mine && (!best || s.when > best->when)) best = &s;
            }
            m_prep_restored.insert(key);
            if (!best) continue;
            m_prep_finished = m_vault->Snapshot().finished;
            if (!m_vault->StartRestore(c.url, c.key, u, app, *best, TrT().pr_tile, 0)) {
                m_prep_bad.insert(app);
                continue;
            }
            m_prep_restoring = app;
            return; // one at a time: the next when this one ends
        }
        m_prep_restore.erase(app);
        // said only for what was done: a save put back, or one that failed (the vault has why)
        const Game* g = LibraryGame(app);
        const std::string name = g ? g->name : Tid(app);
        if (m_prep_bad.count(app)) {
            Notice((std::string(TrM().v_restore_failed) + " \xC2\xB7 " + name).c_str());
        } else if (m_prep_ok.count(app)) {
            char text[200];
            std::snprintf(text, sizeof(text), TrT().pr_restored_fmt, name.c_str());
            NoticeOk(text);
        }
        m_prep_ok.erase(app);
        m_prep_bad.erase(app);
    }
}

// ---- P6: the mods of the library, each one brought to the SD card when it is chosen (#17) ----

namespace {

// A text with one name in it, as long as it needs: a name cut in a fixed buffer could end in the
// middle of a letter of UTF-8.
std::string WithName(const char* format, const std::string& name) {
    const int n = std::snprintf(nullptr, 0, format, name.c_str());
    if (n <= 0) return {};
    std::string out(size_t(n) + 1, '\0');
    std::snprintf(out.data(), out.size(), format, name.c_str());
    out.resize(size_t(n));
    return out;
}

} // namespace

void App::ListLibraryMods(unsigned long long app) {
    m_mods_lib.clear();
    m_mods_list_want = app;
    // the list of the game before stops at once; this one is asked when it ends (FollowLibraryMods),
    // without waiting for it here
    if (m_mods_list.joinable()) {
        if (m_mods_list_app != app) m_mods_list_cancel = true; // the same game's goes on
        return;
    }
    StartModsList(app);
}

void App::StartModsList(unsigned long long app) {
    const Config c = m_link.CurrentConfig();
    if (!c.Linked()) return;
    m_mods_list_cancel = false;
    m_mods_listed = false;
    m_mods_list_app = app;
    m_mods_list_new.clear();
    m_mods_list = std::thread([this, app, url = c.url, key = c.key] {
        // only the list, a small JSON: nothing is downloaded until a mod is chosen
        const auto r = http::GetLarge(url + "/install/mods/" + Tid(app), key, 8000, 1024 * 1024, &m_mods_list_cancel);
        std::vector<LibraryMod> out;
        yyjson_doc* doc = r.status == 200 && !m_mods_list_cancel ? yyjson_read(r.body.data(), r.body.size(), 0) : nullptr;
        if (doc) {
            const std::string dir = ModsDir() + "/" + Tid(app);
            size_t i, n;
            yyjson_val* v;
            yyjson_arr_foreach(yyjson_doc_get_root(doc), i, n, v) {
                const char* name = yyjson_get_str(yyjson_obj_get(v, "name"));
                const char* path = yyjson_get_str(yyjson_obj_get(v, "url"));
                const unsigned long long size = yyjson_get_uint(yyjson_obj_get(v, "size"));
                if (!name || !path || path[0] != '/' || path[1] == '/') continue;
                const std::string clean = name;
                // a plain name of a .zip, never a path nor a line break
                if (clean.find('/') != std::string::npos || clean.find('\\') != std::string::npos || clean.find("..") != std::string::npos) continue;
                if (std::any_of(clean.begin(), clean.end(), [](char ch) { return (unsigned char)ch < 0x20; })) continue;
                if (clean.size() < 5 || AsciiLower(clean.substr(clean.size() - 4)) != ".zip") continue;
                // kept under a name the SD card takes (#15); its own name goes in its mark. What
                // came from the library is marked: a zip of the user's own with that name is never
                // replaced, and one already here is not offered again
                const std::string file = LibraryZipFile(dir, clean);
                if (!LibraryZipWanted(dir, ModsStateDir(), app, file, size)) continue;
                out.push_back({app, clean, path, file, size, {}, {}});
            }
            yyjson_doc_free(doc);
        }
        m_mods_list_new = std::move(out);
        m_mods_listed = true;
    });
}

int App::CloudModRow(int row) const {
    const int index = row - (ModsCard() == 2 ? 1 : 0) - int(m_mods.size());
    return index >= 0 && index < int(m_mods_lib.size()) ? index : -1;
}

std::string App::ModsFocusKey() const {
    if (m_mods_side != 1) return {};
    const int lead = ModsCard() == 2 ? 1 : 0;
    if (lead && m_mods_focus == 0) return "!";
    const int i = m_mods_focus - lead;
    if (i >= 0 && i < int(m_mods.size())) return "p" + m_mods[size_t(i)].name;
    const int cloud = CloudModRow(m_mods_focus);
    return cloud >= 0 ? "c" + m_mods_lib[size_t(cloud)].file : std::string();
}

void App::ModsRefocus(const std::string& key) {
    if (key.empty() || m_mods_side != 1) return;
    const int lead = ModsCard() == 2 ? 1 : 0;
    if (key == "!") {
        if (lead) m_mods_focus = 0;
        return;
    }
    // a mod of the library that came down is found again as the package it became
    const std::string name = key[0] == 'c' ? key.substr(1, key.size() - 5) : key.substr(1);
    for (size_t i = 0; key[0] == 'c' && i < m_mods_lib.size(); i++) {
        if (m_mods_lib[i].file == key.substr(1)) {
            m_mods_focus = lead + int(m_mods.size() + i);
            return;
        }
    }
    for (size_t i = 0; i < m_mods.size(); i++) {
        if (m_mods[i].name == name) {
            m_mods_focus = lead + int(i);
            return;
        }
    }
}

bool App::ModQueued(const LibraryMod& mod) const {
    const auto same = [&](const LibraryMod& o) { return o.app == mod.app && o.file == mod.file; };
    return (ModsDownloading() && same(m_mods_going)) || std::any_of(m_mods_waiting.begin(), m_mods_waiting.end(), same);
}

void App::WantLibraryMod(LibraryMod mod) {
    // a download that ended this frame is taken first: its notice, its row and its red card are
    // not lost, and the next one waiting goes before this one
    FollowLibraryMods();
    if (ModQueued(mod)) return;
    const std::string focus = ModsFocusKey();
    if (m_mods_fail.app == mod.app) m_mods_fail = {}; // a new try: the red card goes
    ModsRefocus(focus);
    // another one coming down is not cut: this one waits its turn (2A of #13)
    if (m_mods_fetch.joinable()) {
        m_mods_waiting.push_back(mod);
        return;
    }
    StartLibraryMod(mod);
}

void App::StartLibraryMod(const LibraryMod& mod) {
    const Config c = m_link.CurrentConfig();
    if (!c.Linked()) {
        m_mods_waiting.push_front(mod); // it goes when the library is there again
        return;
    }
    if (m_mods_fetch.joinable()) m_mods_fetch.join();
    m_mods_cancel = false;
    m_mods_fetch_app = mod.app;
    m_mods_going = mod;
    m_mods_got = false;
    m_mods_bytes = 0;
    m_mods_total = mod.size;
    m_mods_fail_new = {};
    m_mods_card_at = m_time;
    m_mods_text_at = -1;
    m_mods_rate = 0;
    m_mods_fetched = false;
    m_mods_fetch = std::thread([this, mod, url = c.url, key = c.key] {
        net::Awake awake; // a mod can be several GB
        const std::string dest = ModsDir() + "/" + Tid(mod.app) + "/" + mod.file;
        // why the SD card said no, in the log (the report of #15 had nothing): errno and the result
        // of the file system, read right after the call that failed
        const auto note = [](const char* what, int e) {
            log_write("[NXDock] mods: could not %s the zip on the SD card (errno %d, result 0x%X)\n", what, e, unsigned(fsdevGetLastResult()));
        };
        sdfile::MakeDirsFor(dest);
        const std::string tmp = dest + ".part";
        FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) {
            note("create", errno);
            m_mods_fail_new = {mod.app, 0, mod.size, mod, 0, true};
            m_mods_fetched = true;
            return;
        }
        bool wrote = true;
        const auto got = http::Receive(url + mod.path, key, 4ull << 30, [this, f, &wrote, &note](const char* d, size_t k) {
            if (m_mods_cancel) return false;
            if (std::fwrite(d, 1, k, f) != k) {
                note("write", errno);
                wrote = false;
                return false;
            }
            m_mods_bytes += k;
            return true;
        });
        bool closed = std::fclose(f) == 0;
        if (!closed) note("close", errno);
        // all of it, when the library said how much
        const bool whole = mod.size == 0 || m_mods_bytes.load() == mod.size;
        if (got.status == 200 && closed && wrote && whole && !m_mods_cancel) {
            // the one there before (a newer one of the library) goes aside, and comes back if the
            // new one cannot take its place
            const std::string old = dest + ".old";
            struct stat st{};
            const bool had = stat(dest.c_str(), &st) == 0;
            std::remove(old.c_str());
            if (!had || std::rename(dest.c_str(), old.c_str()) == 0) {
                if (std::rename(tmp.c_str(), dest.c_str()) == 0) {
                    if (had) std::remove(old.c_str());
                    // the mark keeps its name in the library: the list shows it (#15)
                    sdfile::Write(ModMarkPath(ModsStateDir(), mod.app, mod.file), "library\n" + mod.name + "\n", false);
                    m_mods_got = true;
                    m_mods_fetched = true;
                    return;
                }
                note("rename", errno);
                if (had) std::rename(old.c_str(), dest.c_str());
            } else {
                note("replace", errno);
            }
            closed = false;
        }
        // nothing half written stays on the SD card; the card says why, and A tries again (3A)
        std::remove(tmp.c_str());
        if (!m_mods_cancel) m_mods_fail_new = {mod.app, m_mods_bytes.load(), mod.size, mod, got.status == 200 && !whole ? 0 : got.status, !wrote || !closed};
        m_mods_fetched = true;
    });
}

void App::FollowLibraryMods() {
    if (m_mods_listed) {
        // ended: the join does not wait
        m_mods_listed = false;
        if (m_mods_list.joinable()) m_mods_list.join();
        const bool cancelled = m_mods_list_cancel;
        // kept only for the game still open, and without what is on the card already (a zip that
        // was coming down while the list was asked)
        if (!cancelled && m_mods_game >= 0 && m_mods_app == m_mods_list_app && m_mods_list_want == m_mods_list_app) {
            const std::string focus = ModsFocusKey();
            const std::string dir = ModsDir() + "/" + Tid(m_mods_app);
            m_mods_lib.clear();
            const Tools& tt = TrT();
            for (auto& mod : m_mods_list_new) {
                const std::string stem = mod.file.substr(0, mod.file.size() - 4);
                const bool listed = std::any_of(m_mods.begin(), m_mods.end(), [&](const ModPackage& p) { return p.name == stem; });
                if (listed && !LibraryZipWanted(dir, ModsStateDir(), mod.app, mod.file, mod.size)) continue;
                mod.title = mod.name.substr(0, mod.name.size() - 4);
                mod.sub = WithName(tt.ml_cloud_fmt, mod.size ? draw::Size(mod.size) : std::string("?"));
                m_mods_lib.push_back(std::move(mod));
            }
            ModsRefocus(focus);
        }
        m_mods_list_new.clear();
        // another game opened meanwhile: its list now
        if (m_mods_list_want && (cancelled || m_mods_list_want != m_mods_list_app)) StartModsList(m_mods_list_want);
    }
    if (!m_mods_fetched) {
        // ones left waiting while the library was away
        if (!m_mods_waiting.empty() && !m_mods_fetch.joinable() && m_link.CurrentConfig().Linked()) {
            const LibraryMod next = m_mods_waiting.front();
            m_mods_waiting.pop_front();
            StartLibraryMod(next);
        }
        return;
    }
    m_mods_fetched = false;
    if (m_mods_fetch.joinable()) m_mods_fetch.join();
    const LibraryMod mod = m_mods_going;
    const bool open = m_more == MoreScreen::Mods && m_mods_game >= 0 && m_mods_app == mod.app;
    const std::string focus = open ? ModsFocusKey() : std::string();
    if (m_mods_fail_new.app) {
        m_mods_fail = m_mods_fail_new;
        m_mods_fail_new = {};
    }
    if (m_mods_got && m_mods_app == mod.app) {
        // the row of the cloud becomes the row of the mod on the SD card, which comes in sliding
        for (size_t i = 0; i < m_mods_lib.size(); i++) {
            if (m_mods_lib[i].file == mod.file) {
                m_mods_lib.erase(m_mods_lib.begin() + long(i));
                break;
            }
        }
        if (open) {
            m_mods = ModPackages(ModsDir(), ModsStateDir(), m_mods_app);
            m_mods_new = {mod.file.substr(0, mod.file.size() - 4)};
            m_mods_new_at = m_time;
        }
    }
    if (open) ModsRefocus(focus);
    if (m_mods_got) NoticeOk(WithName(TrT().ml_ready_fmt, mod.name.substr(0, mod.name.size() - 4)).c_str());
    // the next one waiting its turn (2A)
    if (!m_mods_waiting.empty()) {
        const LibraryMod next = m_mods_waiting.front();
        m_mods_waiting.pop_front();
        StartLibraryMod(next);
    }
}

} // namespace nxdock
