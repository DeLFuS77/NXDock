// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Several games of the Library installed at once: marked on their covers, then a window with what
// goes of each, the room it takes and about how long, before anything is added to the queue.
#include "app_shared.hpp"

namespace nxdock {

using namespace appui;

void App::StartMarking() {
    if (m_marking) return;
    m_marking = true;
    m_marking_at = m_time;
    m_batch_keys.clear();
    m_mark_last.clear();
    m_touch_focus = false;
    CountMarked();
}

void App::EndMarking() {
    m_marking = false;
    m_batch_keys.clear();
    CountMarked();
}

std::vector<InstallJob> App::MissingJobs(const Game& g) {
    // what the page of the game would mark: the game, then its update, then its DLC. An update goes
    // where its game is, as Update all does; the rest to the SD card
    std::vector<InstallJob> jobs;
    const auto picks = PicksOf(g, m_ui.pick);
    for (const auto kind : {CatalogFile::Kind::Game, CatalogFile::Kind::Update, CatalogFile::Kind::Dlc}) {
        for (size_t i = 0; i < g.files.size(); i++) {
            if (!picks[i] || g.files[i].kind != kind) continue;
            InstallJob job = JobFor(g, g.files[i]);
            job.nand = kind == CatalogFile::Kind::Update && g.installed.base && g.installed.base_nand;
            jobs.push_back(std::move(job));
        }
    }
    return jobs;
}

void App::CountMarked() {
    // looked at only when a mark or the list of games changes, never at every frame
    m_marked_count = 0;
    m_marked_size = 0;
    m_marked_epoch = m_games_epoch;
    if (m_batch_keys.empty()) return;
    for (const auto& g : m_games) {
        if (!m_batch_keys.count(g.key)) continue;
        const auto picks = PicksOf(g, m_ui.pick);
        for (size_t i = 0; i < g.files.size(); i++) m_marked_size += picks[i] ? g.files[i].size : 0;
        m_marked_count++;
    }
}

void App::ToggleMark(int view_index) {
    if (view_index < 0 || view_index >= int(m_view.size())) return;
    const Game& g = m_games[size_t(m_view[size_t(view_index)])];
    if (!m_batch_keys.erase(g.key)) {
        const auto picks = PicksOf(g, m_ui.pick);
        if (std::none_of(picks.begin(), picks.end(), [](char p) { return p != 0; })) {
            Notice(TrT().bt_whole);
            return;
        }
        m_batch_keys.insert(g.key);
    }
    m_mark_last = g.key;
    m_mark_last_at = m_time;
    CountMarked();
}

void App::AskBatch() {
    m_batch.clear();
    for (const auto& g : m_games) {
        if (!m_batch_keys.count(g.key)) continue;
        BatchRow row;
        row.name = g.name;
        row.jobs = MissingJobs(g);
        int dlc = 0;
        for (const auto& j : row.jobs) {
            row.size += j.size;
            if (j.kind == CatalogFile::Kind::Dlc) dlc++;
            else row.what += (row.what.empty() ? "" : " + ") + j.label;
        }
        if (dlc) row.what += (row.what.empty() ? "" : " + ") + std::to_string(dlc) + " DLC";
        if (!row.jobs.empty()) m_batch.push_back(std::move(row));
    }
    if (m_batch.empty()) {
        Notice(Tr().nothing_picked);
        return;
    }
    std::sort(m_batch.begin(), m_batch.end(), [](const BatchRow& a, const BatchRow& b) { return a.name < b.name; });
    m_sd_checked = -100;
    CheckSdSpace();
    m_net_rate = NetworkRate(History(HistoryPath()).Load()); // read once, when the window opens
    OpenDialog(DialogKind::Batch);
    m_dialog.marks.assign(m_batch.size(), 1);
    m_dialog.entry = 0;
    m_dialog.focus = 1;
}

void App::RoomText(DialogContent& dc, unsigned long long sd) {
    // the room of the SD card: what is taken, what this adds, what is left
    dc.bar = dc.bar_sd = m_sd_total_bytes > 0 && m_sd_free_bytes >= 0;
    dc.size = sd;
    dc.over = dc.bar && sd + RoomMargin(m_sd_total_bytes) > u64(m_sd_free_bytes);
    if (!dc.over) return;
    char text[200];
    // with ticks something can be left out; what the library sends is taken whole
    std::snprintf(text, sizeof(text), m_dialog.kind == DialogKind::Batch ? TrT().bt_no_room_fmt : TrM().nr_missing_fmt, SizeText(sd + RoomMargin(m_sd_total_bytes) - u64(m_sd_free_bytes)).c_str());
    dc.warn = text;
}

std::string App::TimeText(unsigned long long bytes) const {
    // about how long, by the last installs over the network; nothing while there are none
    if (m_net_rate <= 0 || bytes == 0) return {};
    const int min = std::max(1, int(double(bytes) / m_net_rate / 60 + 0.5));
    char time[32], text[200];
    if (min < 60) std::snprintf(time, sizeof(time), "%d min", min);
    else std::snprintf(time, sizeof(time), "%d h %02d min", min / 60, min % 60);
    std::snprintf(text, sizeof(text), TrT().bt_time_fmt, time);
    return text;
}

void App::BatchText(DialogContent& dc) {
    const Tools& tt = TrT();
    const int n = int(m_batch.size());
    m_dialog.marks.resize(size_t(n), 1);
    m_dialog.entry = std::clamp(m_dialog.entry, 0, std::max(0, n - 1));
    int marked = 0;
    unsigned long long all = 0, sd = 0;
    for (int i = 0; i < n; i++) {
        if (!m_dialog.marks[size_t(i)]) continue;
        marked++;
        for (const auto& j : m_batch[size_t(i)].jobs) {
            all += j.size;
            if (!j.nand) sd += j.size;
        }
    }
    char text[200];
    std::snprintf(text, sizeof(text), tt.bt_title_fmt, marked);
    dc.title = text;
    // only one left: its name
    for (int i = 0; marked == 1 && i < n; i++) {
        if (m_dialog.marks[size_t(i)]) dc.title = m_batch[size_t(i)].name;
    }
    // a window of five around the focus, each with its box
    const int first = std::clamp(m_dialog.entry - 2, 0, std::max(0, n - 5));
    dc.first = first, dc.total = n;
    for (int r = first; r < n && r < first + 5; r++) {
        const BatchRow& b = m_batch[size_t(r)];
        DialogLine l{b.name, b.jobs.front().nand ? WhereText(true) : "", b.what + " \xC2\xB7 " + SizeText(b.size), m_theme.text};
        l.focus = r == m_dialog.entry;
        l.hit = r;
        l.tick = m_dialog.marks[size_t(r)] ? 1 : 0;
        dc.lines.push_back(l);
    }
    RoomText(dc, sd);
    dc.can = marked > 0 && !dc.over;
    const std::string time = TimeText(all);
    dc.note = time;
    if (marked > 1) dc.note += (time.empty() ? "" : " ") + std::string(tt.bt_goes_on);
    std::snprintf(text, sizeof(text), tt.bt_install_fmt, SizeText(all).c_str());
    dc.primary = text;
}

void App::GoBatch() {
    std::vector<InstallJob> jobs;
    for (size_t i = 0; i < m_batch.size(); i++) {
        if (i < m_dialog.marks.size() && !m_dialog.marks[i]) continue;
        for (auto& j : m_batch[i].jobs) jobs.push_back(std::move(j));
    }
    m_batch.clear();
    m_dialog = Dialog{};
    if (jobs.empty()) return;
    EndMarking();
    if (m_ui.dest == 2) {
        // "ask each time" (wizard): the SD card or the internal memory, as on the page of a game
        OpenDialog(DialogKind::Where);
        m_dialog.jobs = std::move(jobs);
        m_dialog.focus = 1;
        return;
    }
    char text[160];
    std::snprintf(text, sizeof(text), TrM().uh_added_fmt, int(jobs.size()));
    AddJobs(std::move(jobs));
    if (m_dialog.kind == DialogKind::None) NoticeOk(text);
}

void App::DrawMark(NVGcontext* vg, const Game& g, float x, float y, float s) {
    // on a cover while marking: a round box at the top left, filled in blue with its tick when the
    // game is marked, and the cover with a blue edge
    if (!m_marking) return;
    const Theme& t = m_theme;
    const bool on = m_batch_keys.count(g.key) > 0;
    const float in = ui::EaseOutBack(ui::Appear(m_marking_at, 0.3f));
    const float pop = g.key == m_mark_last ? ui::EaseOutBack(ui::Appear(m_mark_last_at, 0.28f)) : 1.f;
    const float r = (s < 110 ? 11.f : 15.f) * std::max(0.f, in), cx = x + 9 + (s < 110 ? 11.f : 15.f), cy = y + 9 + (s < 110 ? 11.f : 15.f);
    if (on) ui::StrokeRound(vg, x + 1.5f, y + 1.5f, s - 3, s - 3, 9, t.work, 4);
    nvgBeginPath(vg);
    nvgCircle(vg, cx, cy, r + 2.5f);
    nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.42f));
    nvgFill(vg);
    if (on) {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, r * (0.5f + 0.5f * pop));
        nvgFillColor(vg, t.work);
        nvgFill(vg);
        ui::CheckMark(vg, cx, cy, r * pop, t.on_work, s < 110 ? 2.4f : 3.f);
    } else {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, r - 1);
        nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.9f));
        nvgStrokeWidth(vg, 2.2f);
        nvgStroke(vg);
    }
}

std::string App::MarkedText() const {
    char text[96];
    std::snprintf(text, sizeof(text), TrT().bt_marked_fmt, m_marked_count);
    return m_marked_count ? std::string(text) + " \xC2\xB7 " + SizeText(m_marked_size) : text;
}

} // namespace nxdock
