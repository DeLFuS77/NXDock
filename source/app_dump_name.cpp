// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// How the dumps are named (dump_name.hpp): the window to choose it, opened from the question of a
// dump, with the name that very dump would have, and from Settings with an example.
#include "app_shared.hpp"

#include "dump_name.hpp"

namespace nxdock {

using namespace appui;

namespace {

constexpr unsigned char kGame = 0x80, kDlc = 0x82; // NcmContentMetaType

} // namespace

bool App::DumpAsked() const { return m_dialog.kind == DialogKind::SpaceDump || m_dialog.kind == DialogKind::SpaceCard; }

bool App::DumpNamed() const {
    // a game card with one game; one not read yet, or with several, keeps the date as its name
    if (m_dialog.kind != DialogKind::SpaceCard) return m_dialog.kind == DialogKind::SpaceDump;
    return m_card.ok && !m_card.contents.empty() && m_card.contents[0].type == kGame &&
           (m_card.contents.size() < 2 || m_card.contents[1].type != kGame);
}

void App::ReadDumpOf() {
    // what is asked to dump; the version the game shows is read from it only when the name has it
    m_dump_of = DumpNameOf{};
    if (!DumpNamed()) return;
    const bool card = m_dialog.kind == DialogKind::SpaceCard;
    if (card) {
        const auto& c = m_card.contents[0];
        m_dump_of = {m_card.name, c.id, c.version, c.type, "", ""};
    } else if (m_dialog.ids.size() >= 4) {
        m_dump_of = {m_dialog.text, m_dialog.ids[0], unsigned(m_dialog.ids[1]), (unsigned char)m_dialog.ids[2], "", ""};
    }
    m_dump_where = card ? ContentPlace::Card : m_dialog.ids.size() >= 4 && m_dialog.ids[3] ? ContentPlace::Internal : ContentPlace::Sd;
    m_dump_text_read = false;
    if (DumpNameNeedsText(m_ui.dump_name)) ReadDumpText();
}

void App::ReadDumpText() {
    if (m_dump_text_read) return;
    m_dump_text_read = true;
    if (m_dump_of.id && m_dump_of.type != kDlc) m_dump_of.version_text = ShownVersion(m_dump_of.id, m_dump_of.version, m_dump_of.type, m_dump_where);
}

std::string App::DumpFileName() const {
    // a dump of a card says so: it brings its update and its DLC too
    return DumpName(m_ui.dump_name, m_dump_of) + (m_dialog.kind == DialogKind::SpaceCard ? " (game card)" : "") + ".nsp";
}

std::string App::DumpNameExample() const {
    const DumpNameOf example{TrT().dn_game, 0, 131072, 0x81, "1.2.0", "ID"};
    return DumpName(m_ui.dump_name, example);
}

void App::OpenDumpNames() {
    m_dump_back = Dialog{};
    if (DumpAsked()) {
        ReadDumpText(); // the names with the version are shown too
        m_dump_back = m_dialog;
    } else {
        m_dump_of = {TrT().dn_game, 0, 131072, 0x81, "1.2.0", "ID"};
    }
    OpenDialog(DialogKind::DumpNames);
    m_dialog.focus = 1;
    m_dialog.entry = DumpNameIndex(m_ui.dump_name);
}

void App::CloseDumpNames() {
    // back to the question of the dump, as it was
    m_dialog = std::move(m_dump_back);
    m_dump_back = Dialog{};
    if (DumpAsked()) ReadDumpOf(); // a game card may have been read, or changed, meanwhile
}

void App::DumpNamesText(DialogContent& dc) {
    const Tools& tt = TrT();
    const int now = DumpNameIndex(m_ui.dump_name);
    dc.title = tt.dn_title;
    dc.body = tt.dn_body;
    m_dialog.entry = std::clamp(m_dialog.entry, 0, kDumpNameCount);
    for (int i = 0; i <= kDumpNameCount; i++) {
        // the name of the game short, so the end, where they differ, is always in sight
        const bool own = i == kDumpNameCount;
        std::string name = own && now != i ? "" : DumpName(own ? m_ui.dump_name : kDumpNames[i], m_dump_of, 18);
        if (own) name = tt.dn_own + (name.empty() ? std::string{} : ": " + name);
        DialogLine l{name, "", "", m_theme.text};
        l.tick = i == now ? 1 : 0;
        l.focus = i == m_dialog.entry;
        l.hit = i;
        dc.lines.push_back(l);
    }
    const bool own = m_dialog.entry == kDumpNameCount;
    const std::string text = own ? (now == kDumpNameCount ? m_ui.dump_name : "") : kDumpNames[m_dialog.entry];
    dc.note = own ? tt.dn_labels : text.find("{TITLE_ID}") == std::string::npos ? tt.dn_no_id : tt.dn_id;
    dc.primary = own ? tt.dn_write : tt.lg_choose;
}

void App::ConfirmDumpNames() {
    std::string text;
    if (m_dialog.entry >= kDumpNameCount) {
        std::string typed;
        if (!AskText(TrT().dn_guide, m_ui.dump_name, false, typed)) return; // the window stays
        text = CleanDumpText(typed);
        if (!DumpNameValid(text)) {
            NoticeError(TrT().dn_invalid);
            return;
        }
    } else {
        text = kDumpNames[std::max(0, m_dialog.entry)];
    }
    m_ui.dump_name = text;
    m_ui.Save();
    CloseDumpNames();
}

} // namespace nxdock
