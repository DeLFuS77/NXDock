// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// Shops of the kind of Tinfoil and Ownfoil (9A): a list of shops in More › Shops; opened, a shop
// is shown as another library, with its name in the top bar, and B goes back to the library app.
// The user and the password are typed on the console's keyboard and kept on the SD card, as the
// console key is; they are never shown.
#include "app.hpp"

#include "draw.hpp"
#include "errors.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"
#include "i18n_tools.hpp"

#include <algorithm>

namespace nxdock {
namespace {

// The keyboard of the console; `secret` hides what is typed. True unless cancelled.
bool AskField(const char* guide, const std::string& initial, bool secret, std::string& out) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetStringLenMax(&kbd, 500);
    if (secret) {
        swkbdConfigSetPasswordFlag(&kbd, 1);
    } else {
        swkbdConfigSetInitialText(&kbd, initial.c_str());
    }
    char text[512] = {};
    const Result rc = swkbdShow(&kbd, text, sizeof(text));
    swkbdClose(&kbd);
    if (R_FAILED(rc)) return false;
    out = text;
    return true;
}

std::string Host(const std::string& url) {
    const auto scheme = url.find("://");
    const auto start = scheme == std::string::npos ? 0 : scheme + 3;
    const auto end = url.find('/', start);
    return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

} // namespace

bool App::EditShop(ShopConfig& shop, bool fresh) {
    const More& m = TrM();
    std::string url = fresh ? "http://" : shop.url;
    if (!AskField(m.sh_guide_url, url, false, url) || url.size() < 8) return false;
    std::string name = shop.name.empty() ? Host(url) : shop.name;
    if (!AskField(m.sh_guide_name, name, false, name)) return false;
    std::string user = shop.user;
    if (!AskField(m.sh_guide_user, user, false, user)) return false;
    std::string pass;
    // the password is typed again each time; empty keeps none
    if (!AskField(m.sh_guide_pass, "", true, pass)) return false;
    // an address from outside home, optional (7A of 01/12): empty keeps none
    std::string away = shop.away;
    if (!AskField(TrT().sf_away_guide, away, false, away)) return false;
    if (away == "http://" || away == "https://") away.clear();
    // saved again, the key of its certificate is read anew the next time it opens
    shop = {name.empty() ? Host(url) : name, url, user, pass, "", away, ""};
    return true;
}

void App::OpenShopFind() {
    m_shop_finder = std::make_unique<ShopFinder>();
    OpenDialog(DialogKind::ShopFind);
    m_dialog.focus = 1;
    m_dialog.entry = 0;
}

void App::AddShopFound(int entry) {
    ShopConfig shop;
    const auto found = m_shop_finder ? m_shop_finder->Found() : std::vector<FoundShop>{};
    bool fresh = true;
    if (entry >= 0 && entry < int(found.size())) {
        // the address and the name it said; the rest is asked as always
        shop.url = found[size_t(entry)].url;
        shop.name = found[size_t(entry)].name;
        fresh = false;
    }
    m_shop_finder.reset();
    if (EditShop(shop, fresh)) {
        m_shops.push_back(shop);
        SaveShops(ShopsPath(), m_shops);
        m_shop_focus = int(m_shops.size()) - 1;
    }
}

void App::FollowShop() {
    if (!m_shop_loader) return;
    ShopError error;
    std::vector<ShopFile> files;
    std::string pin, message;
    if (!m_shop_loader->Take(error, files, pin, message)) return;
    // the key of an https shop, the first time it opened: kept with the shop, for the address it
    // opened by (the one at home or the one away)
    if (!pin.empty() && m_shop_opening >= 0 && m_shop_opening < int(m_shops.size())) {
        auto& kept = m_shops[size_t(m_shop_opening)];
        (m_shop_away_tried ? kept.away_pin : kept.pin) = pin;
        SaveShops(ShopsPath(), m_shops);
    }
    const More& m = TrM();
    if (error == ShopError::Network && !m_shop_away_tried && m_shop_opening >= 0 && m_shop_opening < int(m_shops.size()) &&
        !m_shops[size_t(m_shop_opening)].away.empty()) {
        // the address at home did not answer: the one away from home, once (7A of 01/12)
        m_shop_away_tried = true;
        ShopConfig away = m_shops[size_t(m_shop_opening)];
        away.url = away.away;
        away.pin = away.away_pin;
        Notice(TrT().sf_using_away);
        m_shop_loader->Start(away);
        return;
    }
    if (error != ShopError::None) {
        m_update_shop = -1; // nothing to look for updates in (15A)
        ErrorText e;
        switch (error) {
            case ShopError::Encrypted: e = {m.e_shop_enc_t, m.e_shop_enc_w, m.e_shop_enc_d, {}}; break;
            case ShopError::Auth: e = {m.e_shop_auth_t, {}, m.e_shop_auth_d, {}}; break;
            case ShopError::Network: e = {m.e_network_t, m.e_network_w, m.e_network_d, {}}; break;
            case ShopError::Empty: e = {m.e_shop_empty, {}, m.e_shop_bad_d, {}}; break;
            case ShopError::KeyChanged: e = {m.e_shop_key_t, m.e_shop_key_w, m.e_shop_key_d, {}}; break;
            // the shop's own words (#9): Ownfoil says why it does not let NXDock in
            case ShopError::Server: e = {m.e_shop_server_t, message, m.e_shop_server_d, {}}; break;
            default: e = {m.e_shop_bad_t, m.e_shop_bad_w, m.e_shop_bad_d, {}}; break;
        }
        OpenDialog(DialogKind::VaultError);
        m_dialog.single = true;
        m_dialog.from = PackError(e);
        m_dialog.text = m.t_shops;
        return;
    }
    if (m_shop_opening < 0 || m_shop_opening >= int(m_shops.size())) return;
    // the shop as the library: its games, with what the console has of them
    const auto& shop = m_shops[size_t(m_shop_opening)];
    if (!m_shop_active) m_library_games = std::move(m_games); // put back by LeaveShop
    m_shop_active = true;
    EndMarking(); // other games
    m_shop_name = shop.name;
    m_shop_key = ShopKey(shop);
    // the address the list came from: the files of the shop get its user and password only when
    // they are on that address (app_queue.cpp), so the one away from home when that one answered
    m_shop_url = m_shop_away_tried ? shop.away : shop.url;
    m_shop_loaded_url = m_shop_url;
    m_games = ShopGames(files);
    m_games_epoch++;
    if (m_queue) {
        const auto installed = m_queue->Installed();
        for (auto& g : m_games) {
            const auto it = installed.find(g.title_id);
            g.installed = it != installed.end() ? it->second : InstalledState{};
        }
    }
    m_detail = false;
    m_focus = 0;
    m_scroll = m_scroll_target = 0;
    RebuildView();
    m_tab = Tab::Shops;
    m_tab_seen = Tab::Shops;
}

void App::LeaveShop() {
    if (!m_shop_active) return;
    m_shop_active = false;
    EndMarking(); // the marks were of its games
    m_shop_key.clear();
    // a newer list of the library, come meanwhile, is taken in the next frame
    m_games = std::move(m_library_games);
    m_library_games = {};
    m_games_epoch++;
    if (m_queue) {
        const auto installed = m_queue->Installed();
        for (auto& g : m_games) {
            const auto it = installed.find(g.title_id);
            g.installed = it != installed.end() ? it->second : InstalledState{};
        }
    }
    m_detail = false;
    m_focus = 0;
    RebuildView();
}

void App::DrawShops(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    FollowShop();
    ui::Text(vg, 48, 104, 22, t.text, m.t_shops);
    draw::Box(vg, 48, 124, kWidth - 96, 14, t.muted, m.sh_note);
    const int rows = int(m_shops.size()) + 1; // the last row adds one
    m_shop_focus = std::clamp(m_shop_focus, 0, rows - 1);
    // as many rows as fit above the hint bar; the list scrolls smoothly to keep the focus in sight
    const float top = 160, pitch = 64;
    const int visible = 7;
    const int first = std::clamp(m_shop_focus - visible + 1, 0, std::max(0, rows - visible));
    const float scroll = m_glide_shop_scroll.Step(first * pitch);
    ListArea(48, top, kWidth - 96, visible * pitch, pitch);
    nvgSave(vg);
    nvgScissor(vg, 0, top - 12, kWidth, visible * pitch + 8);
    const int from = std::max(0, int(scroll / pitch));
    for (int i = from; i < rows && i <= from + visible; i++) {
        const float y = top + i * pitch - scroll;
        draw::Panel(vg, t, 48, y, kWidth - 96, 56, ui::kRowR);
        // only the part in sight can be tapped
        const float hy = std::max(y, top - 4), hb = std::min(y + 56, top + visible * pitch);
        if (hb > hy) AddHit(48, hy, kWidth - 96, hb - hy, HitKind::ShopRow, i, ui::kRowR);
        if (i == int(m_shops.size())) {
            ui::Text(vg, 76, y + 28, 22, t.work, "+", NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            ui::Text(vg, 100, y + 20, 17, t.text, m.sh_add);
            ui::Text(vg, 100, y + 40, 13, t.muted, m.sh_add_sub);
            continue;
        }
        const auto& sh = m_shops[size_t(i)];
        DrawTileIcon(vg, 3, 62, y + 28);
        ui::Text(vg, 110, y + 20, 17, t.text, sh.name.c_str());
        ui::Text(vg, 110, y + 40, 13, t.muted, Host(sh.url).c_str());
        if (m_shop_loader && m_shop_loader->Busy() && m_shop_opening == i) {
            ui::Spinner(vg, kWidth - 90, y + 28, 9, t.work, m_time);
            ui::Text(vg, kWidth - 110, y + 28, 14, t.muted, m.sh_loading, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
    }
    // the focus glides over the rows
    ui::Focus(vg, t, 48, top + m_glide_list.Step(m_shop_focus * pitch) - scroll, kWidth - 96, 56, ui::kRowR, m_time);
    nvgRestore(vg);
    ui::ScrollThumb(vg, t, kWidth - 36, top, visible * pitch - 8, scroll, visible * pitch, rows * pitch, "shops");
    if (m_shops.empty()) ui::EmptyState(vg, t, kWidth / 2, 380, m.sh_empty, nullptr, m_tab_at);
    std::vector<ui::Hint> hints;
    if (m_shop_focus < int(m_shops.size())) {
        hints.push_back({ui::glyph::A, m.open, HidNpadButton_A});
        hints.push_back({ui::glyph::X, m.sh_add, HidNpadButton_X});
    } else {
        // on the row that adds one, A and X do the same: said once
        hints.push_back({ui::glyph::A, m.sh_add, HidNpadButton_A});
    }
    // editing and taking off are in the menu of + (1A, 14/11)
    if (m_shop_focus < int(m_shops.size())) hints.push_back({ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus});
    hints.push_back({ui::glyph::B, s.back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::EnterShopsTab() {
    m_shops = LoadShops(ShopsPath());
    m_shop_focus = std::clamp(m_shop_focus, 0, std::max(0, int(m_shops.size()) - 1));
    if (!m_shop_loader) m_shop_loader = std::make_unique<ShopLoader>();
    // the shop that was open, as it was: not loaded again
    if (!m_shop_active && m_shop_cached >= 0 && m_shop_cached < int(m_shops.size()) && !m_shop_cache.empty()) {
        const auto& shop = m_shops[size_t(m_shop_cached)];
        m_shop_active = true;
        EndMarking(); // other games
        m_shop_opening = m_shop_cached;
        m_shop_name = shop.name;
        m_shop_key = ShopKey(shop);
        m_shop_url = m_shop_loaded_url.empty() ? shop.url : m_shop_loaded_url;
        m_library_games = std::move(m_games);
        m_games = std::move(m_shop_cache);
        m_shop_cache = {};
        m_games_epoch++;
        if (m_queue) {
            const auto installed = m_queue->Installed();
            for (auto& g : m_games) {
                const auto it = installed.find(g.title_id);
                g.installed = it != installed.end() ? it->second : InstalledState{};
            }
        }
        m_detail = false;
        m_focus = 0;
        m_scroll = m_scroll_target = 0;
        RebuildView();
    }
}

void App::LeaveShopsTab() {
    // the Library and the other tabs see the library app again; the shop is kept to come back to
    if (!m_shop_active) return;
    m_shop_cache = std::move(m_games);
    m_shop_cached = m_shop_opening;
    LeaveShop();
}

void App::OpenShopAt(int index) {
    if (index < 0 || index >= int(m_shops.size()) || !m_shop_loader || m_shop_loader->Busy()) return;
    m_shop_focus = index;
    m_shop_opening = index;
    m_shop_loader->Start(m_shops[size_t(index)]);
}

// Above the games of a shop: a pill for each shop (ZL and ZR, or a tap) and one to add a shop.
void App::DrawShopChips(NVGcontext* vg) {
    const Theme& t = m_theme;
    const More& m = TrM();
    float x = 36;
    for (int i = 0; i <= int(m_shops.size()); i++) {
        const bool add = i == int(m_shops.size());
        std::string label = add ? std::string("+ ") + m.sh_add : m_shops[size_t(i)].name;
        if (!add && i == m_shop_opening) label += " · " + std::to_string(m_view.size());
        const float w = ui::Chip(vg, t, x, 92, label.c_str(), !add && i == m_shop_opening);
        AddHit(x - 4, 82, w + 8, 54, HitKind::ShopChip, i);
        if (!add && m_shop_loader && m_shop_loader->Busy() && m_shop_opening == i) ui::Spinner(vg, x + w + 14, 92, 7, t.work, m_time);
        x += w + (add ? 0 : 10);
        if (x > kWidth - 300) break;
    }
}

void App::UpdateShops(u64 down, u64 held) {
    const int rows = int(m_shops.size()) + 1;
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_shop_focus > 0) m_shop_focus--;
    if (Repeat(down, held, HidNpadButton_AnyDown) && m_shop_focus < rows - 1) m_shop_focus++;
    if (down & HidNpadButton_B) {
        m_more = MoreScreen::Tiles;
        return;
    }
    const bool on_add = m_shop_focus == int(m_shops.size());
    if ((down & HidNpadButton_X) || (on_add && (down & HidNpadButton_A))) {
        OpenShopFind(); // those of the network first, then typing (7A of 01/12)
        return;
    }
    if (on_add) return;
    if (down & HidNpadButton_Y) {
        ShopConfig shop = m_shops[size_t(m_shop_focus)];
        if (EditShop(shop, false)) {
            m_shops[size_t(m_shop_focus)] = shop;
            SaveShops(ShopsPath(), m_shops);
        }
        return;
    }
    if ((down & HidNpadButton_A) && m_shop_loader && !m_shop_loader->Busy()) {
        m_shop_opening = m_shop_focus;
        m_shop_away_tried = false;
        m_shop_loader->Start(m_shops[size_t(m_shop_focus)]);
    }
}

} // namespace nxdock
