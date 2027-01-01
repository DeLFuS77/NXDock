// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The More tab (3A of the visual test of phases 9 to 15): a tile for each tool, and the screens of
// installing without the library app (phase 10):
//  - the SD card or a USB disk: a list of files with the places on the left, several can be
//    marked, split files show as one (4A);
//  - from the computer over MTP, and over the USB cable with NS-USBloader: what to do on the
//    computer on the left, what is arriving on the right (5A).
// Everything goes to the usual queue, all or nothing, and the internal memory always asks first.
#include "app.hpp"

#include "draw.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"
#include "i18n_tools.hpp"
#include "mtp.hpp"
#include "mtp_more.hpp"
#include "usb_disks.hpp"
#include "usb_tinfoil.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace nxdock {

bool IsImageName(const std::string& name); // more_image.cpp (12A of 01/12)
namespace {

// Ten tiles in three rows of four, all of the same size (14/11): four without the library app,
// six on the console (the dumps apart from Space, as the recommended option A of the visual test
// of 11/11; Compress games apart too, so it is in sight). kOrder gives the tool of each place.
constexpr int kTiles = 11, kCols = 4, kFirstRow = 4;
// the tool of Compress games (the game card is 9)
constexpr int kCompressTool = 10;
// get this console ready from another one (P3 of 01/12)
constexpr int kPrepareTool = 11;
constexpr int kOrder[kTiles] = {0, 1, 2, 3, 4, 5, kCompressTool, 8, 6, 7, kPrepareTool};
// the place of the tile of MTP (tool 1), which X opens from any tile (#19)
constexpr int kMtpPlace = 1;
static_assert(kOrder[kMtpPlace] == 1);
constexpr float kTileGap = 18, kTileH = 148, kRowGap = 14;
constexpr float kTileW = (kWidth - 96 - float(kCols - 1) * kTileGap) / float(kCols);
constexpr float kSideW = 250;
constexpr float kRowTop = 134, kRowPitch = 50, kRowsBottom = 576;
constexpr int kVisibleRows = int((kRowsBottom - kRowTop) / kRowPitch);
// The game card (14A of groups 3 and 4): while one is in, the last tile of the console, tool 9.
constexpr int kCardTool = 9;
int TileCount(bool card) { return kTiles + (card ? 1 : 0); }
int ToolAt(int place, bool card) {
    if (card && place == kTiles) return kCardTool;
    return kOrder[std::clamp(place, 0, kTiles - 1)];
}
// The row and column of a place: the first row without the library app, then the console's.
int RowOf(int place) { return place < kFirstRow ? 0 : 1 + (place - kFirstRow) / kCols; }
int ColOf(int place) { return place < kFirstRow ? place : (place - kFirstRow) % kCols; }
// The place at a row and column, or the last of that row when it is shorter.
int PlaceAt(int row, int col, int tiles) {
    const int first = row == 0 ? 0 : kFirstRow + (row - 1) * kCols;
    const int count = row == 0 ? kFirstRow : std::min(kCols, tiles - first);
    return first + std::clamp(col, 0, std::max(0, count - 1));
}
int Rows(int tiles) { return 1 + (tiles - kFirstRow + kCols - 1) / kCols; }

// A dashed outline with round corners, in one path.
void DashedRound(NVGcontext* vg, float x, float y, float w, float h, float r, NVGcolor c) {
    nvgBeginPath(vg);
    const auto side = [&](float x1, float y1, float x2, float y2) {
        const float len = std::fabs(x2 - x1) + std::fabs(y2 - y1);
        const int n = std::max(1, int(len / 16));
        for (int i = 0; i < n; i++) {
            const float a = (float(i) + 0.22f) / float(n), b = (float(i) + 0.78f) / float(n);
            nvgMoveTo(vg, x1 + (x2 - x1) * a, y1 + (y2 - y1) * a);
            nvgLineTo(vg, x1 + (x2 - x1) * b, y1 + (y2 - y1) * b);
        }
    };
    side(x + r, y, x + w - r, y);
    side(x + w, y + r, x + w, y + h - r);
    side(x + w - r, y + h, x + r, y + h);
    side(x, y + h - r, x, y + r);
    const float corners[4][3] = {{x + r, y + r, 1.f}, {x + w - r, y + r, 1.5f}, {x + w - r, y + h - r, 0.f}, {x + r, y + h - r, 0.5f}};
    for (const auto& k : corners) {
        // from its own start, not joined to the dash before
        const float a = (k[2] + 0.12f) * NVG_PI, b = (k[2] + 0.38f) * NVG_PI;
        nvgMoveTo(vg, k[0] + std::cos(a) * r, k[1] + std::sin(a) * r);
        nvgArc(vg, k[0], k[1], r, a, b, NVG_CW);
    }
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
}

// A small padlock: what NXDock never deletes, renames or moves.
void Padlock(NVGcontext* vg, float x, float cy, NVGcolor c) {
    nvgBeginPath(vg);
    nvgArc(vg, x + 6, cy - 2, 4, 3.1416f, 0, NVG_CW);
    nvgStrokeColor(vg, c);
    nvgStrokeWidth(vg, 1.8f);
    nvgStroke(vg);
    ui::FillRound(vg, x + 1, cy - 2, 10, 8, 2, c);
}

std::string LowerExt(const std::string& name) {
    const auto dot = name.find_last_of('.');
    std::string ext = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
    for (auto& c : ext) c = char(std::tolower((unsigned char)c));
    return ext;
}

std::string BaseName(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

// ---- the tiles ----

void App::OpenMoreTile(int place) {
    const auto& s = Tr();
    m_tile = place;
    switch (ToolAt(place, m_card.ok)) {
        case kCardTool: OpenCard(); break;
        case 0: OpenMoreScreen(MoreScreen::Files); break;
        case 1: OpenMoreScreen(MoreScreen::Mtp); break;
        case 2: OpenMoreScreen(MoreScreen::Usb); break;
        case 3: m_tab = Tab::Shops; break; // the Shops tab
        case 6: OpenMods(); break;
        case 7: AskScreenOff(); break;
        case kPrepareTool: OpenPrepare({}); break; // P3 of 01/12
        case 5:
            OpenSpace();
            m_space_dumps = false;
            break;
        case 8:
            // the dumps: the game card, or a game installed, to the library
            OpenSpace();
            m_space_dumps = true;
            m_space_focus = 4;
            break;
        case 4:
            OpenVault();
            m_more = MoreScreen::Saves;
            break;
        case kCompressTool:
            // Compress games, as from Space; B goes back to the tiles
            OpenSpace();
            m_space_dumps = false;
            OpenCompress();
            m_compress_to_tiles = true;
            break;
        default: Notice(s.coming_soon); break;
    }
}

void App::OpenMoreScreen(MoreScreen screen) {
    // the computer sends files on its own: the warning of an unsafe system comes first
    if ((screen == MoreScreen::Mtp || screen == MoreScreen::Usb) && !m_risk_ok && m_safety && m_safety->Risky()) {
        OpenDialog(DialogKind::Risk);
        m_after_risk = screen;
        return;
    }
    if (CableAsks(screen)) return; // the port is one: the library may be using it
    m_more = screen;
    FollowCable(); // it lets go of the port before another takes it
    m_usb3_read = false; // USB 3.0: read again for these screens (USB A)
    m_usb_chip_focus = false;
    m_usb_speed = 0;
    m_files_nand = false; // the SD card, always, unless chosen for this install
    m_files_after = false; // and the files are kept unless chosen for this install (4A)
    m_files_menu = false;
    switch (screen) {
        case MoreScreen::Files:
            UsbDisksStart();
            m_place = std::clamp(m_place, 0, 8);
            m_places_checked = -100;
            FollowPlaces();
            if (m_folder.empty()) OpenFolder(m_place_roots.empty() ? "sdmc:/" : m_place_roots[0], true);
            break;
        case MoreScreen::Mtp: {
            MtpAllowNand(false);
            // the games installed for their folder (8A): read now if they were not
            if (!m_space) m_space = std::make_unique<Space>();
            if (!m_space->Snapshot().scanned && !m_space->Busy()) m_space->StartScan();
            Space* space = m_space.get();
            MtpSetInstalled([space] { return space->Snapshot().apps; });
            MtpSetDumpName(m_ui.dump_name);
            UsbDisksStart();
            const bool ok = MtpStart([this](InstallJob job) { return m_queue && m_queue->Add(std::move(job)); },
                                     [this] { return m_queue && m_queue->Busy(); }, m_ui.mtp_units);
            m_more_error = ok ? std::string{} : std::string(TrM().mtp_failed);
            break;
        }
        case MoreScreen::Usb: {
            auto& usb = UsbLink();
            const bool ok = usb.Start();
            usb.Listen(ok);
            m_more_error = ok ? std::string{} : std::string(TrM().usb_failed);
            break;
        }
        default: break;
    }
}

void App::LeaveMoreScreen() {
    switch (m_more) {
        case MoreScreen::Mtp:
            MtpStop();
            break;
        case MoreScreen::Usb:
            if (m_usb_active) {
                Notice(TrM().wait_usb);
                return;
            }
            UsbLink().Listen(false);
            UsbLink().Stop();
            break;
        default: break;
    }
    m_more = MoreScreen::Tiles;
}

void App::DrawMore(NVGcontext* vg) {
    // a screen of More shown anew (or the tab just opened): its entrance starts
    if (int(m_more) != m_more_seen || m_tab_at > m_more_at) {
        m_more_seen = int(m_more);
        m_more_at = m_list_at = m_time;
        m_glide_list = {};
        m_glide_side = {};
    }
    switch (m_more) {
        case MoreScreen::Tiles: DrawTiles(vg); break;
        case MoreScreen::Files: DrawFiles(vg); break;
        case MoreScreen::Mtp:
        case MoreScreen::Usb: DrawArrival(vg); break;
        case MoreScreen::Saves: DrawVault(vg); break;
        case MoreScreen::Space: DrawSpace(vg); break;
        case MoreScreen::Shops: DrawShops(vg); break;
        case MoreScreen::Mods: DrawMods(vg); break;
        case MoreScreen::Card: DrawCard(vg); break;
        case MoreScreen::Viewer: DrawViewer(vg); break;
        case MoreScreen::Image: DrawImage(vg); break;
        case MoreScreen::Prepare: DrawPrepare(vg); break;
        default: DrawTiles(vg); break;
    }
}

void App::UpdateMore(u64 down, u64 held) {
    switch (m_more) {
        case MoreScreen::Tiles: UpdateTiles(down, held); break;
        case MoreScreen::Files: UpdateFiles(down, held); break;
        case MoreScreen::Mtp:
        case MoreScreen::Usb: UpdateArrival(down, held); break;
        case MoreScreen::Saves: UpdateVault(down, held); break;
        case MoreScreen::Space: UpdateSpace(down, held); break;
        case MoreScreen::Shops: UpdateShops(down, held); break;
        case MoreScreen::Mods: UpdateMods(down, held); break;
        case MoreScreen::Card: UpdateCard(down, held); break;
        case MoreScreen::Viewer: UpdateViewer(down, held); break;
        case MoreScreen::Image: UpdateImage(down, held); break;
        case MoreScreen::Prepare: UpdatePrepare(down, held); break;
        default: m_more = MoreScreen::Tiles; break;
    }
}

void App::DrawTiles(NVGcontext* vg) {
    const Theme& t = m_theme;
    const More& m = TrM();
    // the game card in: its name and its size under its tile (14A)
    const std::string card_sub = m_card.ok ? m_card.name + " \xC2\xB7 " + draw::Size(m_card.Bytes()) : std::string{};
    const char* titles[kTiles + 1] = {m.t_files, m.t_mtp, m.t_usb, m.t_shops, m.t_saves, m.t_space, m.t_mods, m.t_screen, m.t_dumps, m.gc_tile, m.cz_action, TrT().pr_tile};
    const char* subs[kTiles + 1] = {m.t_files_sub, m.t_mtp_sub, m.t_usb_sub, m.t_shops_sub, m.t_saves_sub, m.t_space_sub, m.t_mods_sub, m.t_screen_sub, m.t_dumps_sub,
                                    card_sub.c_str(), m.cz_action_sub, TrT().pr_tile_sub};
    const bool card = m_card.ok;
    const int tiles = TileCount(card);
    m_tile = std::clamp(m_tile, 0, tiles - 1);
    m_tile_lift.resize(size_t(tiles), 0.f);
    // the words of each tile fitted in it (#21), measured only when they change, and without the
    // lift and the bounce of the tile, so the lines do not change while it moves
    m_tile_fit.resize(size_t(tiles));
    for (int i = 0; i < tiles; i++) {
        const int tool = ToolAt(i, card);
        TileFit& f = m_tile_fit[size_t(i)];
        if (f.title == titles[tool] && f.sub == subs[tool]) continue;
        nvgSave(vg);
        nvgResetTransform(vg);
        f = FitTile(vg, titles[tool], subs[tool]);
        nvgRestore(vg);
    }
    for (int i = 0; i < tiles; i++) {
        const int row = RowOf(i), col = ColOf(i);
        const int tool = ToolAt(i, card);
        const TileFit& fit = m_tile_fit[size_t(i)];
        // the title of each group over its first row; the third row follows the second
        const float y0 = row == 0 ? 100 : 100 + (kTileH + 42) + float(row - 1) * (kTileH + kRowGap);
        if (col == 0 && row < 2) draw::Section(vg, t, 50, y0 - 4, row == 0 ? m.sect_noserver : m.sect_console);
        const float tile_w = kTileW;
        const float x = 48 + col * (tile_w + kTileGap), y = y0 + 20;
        AddHit(x, y, tile_w, kTileH, HitKind::MoreTile, i);
        // in one after another with a little bounce (2A); the one in focus lifted and leaning; the
        // game card comes in when it is put in
        const double since = tool == kCardTool ? std::max(m_more_at + 0.05 * i, m_card_at) : m_more_at + 0.05 * i;
        const float in = ui::EaseOutBack(ui::Appear(since, 0.45f));
        float& lift = m_tile_lift[size_t(i)];
        const float want = i == m_tile ? 1.f : 0.f;
        lift = ui::Still() ? want : lift + (want - lift) * 0.25f;
        const float cx = x + tile_w / 2, cy = y + kTileH / 2;
        nvgSave(vg);
        // (the game card, just put in, falls from higher)
        const float from = tool == kCardTool && m_card_at > m_more_at ? -46.f : 18.f;
        nvgTranslate(vg, cx, cy + (1 - in) * from - lift * 4); // clear of the title of its group
        if (ui::Lively()) nvgRotate(vg, -0.012f * lift);
        const float sc = (0.94f + 0.06f * in) * (1 + 0.03f * lift);
        nvgScale(vg, sc, sc);
        nvgTranslate(vg, -cx, -cy);
        nvgGlobalAlpha(vg, std::min(1.f, ui::Appear(since, 0.3f) * 1.2f));
        draw::Panel(vg, t, x, y, tile_w, kTileH, 16);
        // a touch of the colour of its group from the top (13A)
        const NVGcolor group = row == 0 ? t.work : t.violet;
        NVGcolor wash = group;
        wash.a = t.dark ? 0.10f : 0.06f;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, tile_w, kTileH, 16);
        nvgFillPaint(vg, nvgLinearGradient(vg, x, y, x, y + kTileH, wash, Hex(0, 0)));
        nvgFill(vg);
        if (i == m_tile) {
            ui::Focus(vg, t, x, y, tile_w, kTileH, 16, m_time);
            if (ui::Lively()) {
                // a gleam crossing it now and then
                const float p = float(std::fmod(m_time * 0.45, 1.6)) - 0.3f;
                const float gx = x + p * tile_w;
                nvgSave(vg);
                nvgIntersectScissor(vg, x, y, tile_w, kTileH);
                nvgBeginPath(vg);
                nvgMoveTo(vg, gx - 30, y);
                nvgLineTo(vg, gx + 10, y);
                nvgLineTo(vg, gx - 50, y + kTileH);
                nvgLineTo(vg, gx - 90, y + kTileH);
                nvgClosePath(vg);
                nvgFillColor(vg, nvgRGBAf(1, 1, 1, t.dark ? 0.07f : 0.18f));
                nvgFill(vg);
                nvgRestore(vg);
            }
        }
        if (tool == kCardTool) {
            // the game card: its cover with a card on it and "inserted", not a picture in a bubble
            DrawCardTile(vg, x + 20, y + 16, 52, 52);
            DrawTileWords(vg, x, y, fit, titles[tool], subs[tool]);
            nvgRestore(vg);
            continue;
        }
        // its picture in white in a bubble of the colour of its group: blue to install without the
        // library, violet for the console (13A); never red
        const float bx = x + 20, by = y + 16, bs = 52;
        nvgBeginPath(vg);
        nvgRect(vg, bx - 14, by - 6, bs + 28, bs + 26);
        nvgFillPaint(vg, nvgBoxGradient(vg, bx, by + 5, bs, bs, 15, 12, nvgRGBAf(0, 0, 0, t.dark ? 0.4f : 0.18f), nvgRGBAf(0, 0, 0, 0)));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, bx, by, bs, bs, 15);
        // in the colours of the style, a little darker below so the white picture reads on any
        const NVGcolor hue = row == 0 ? t.work : t.violet, black = nvgRGB(0, 0, 0);
        nvgFillPaint(vg, nvgLinearGradient(vg, bx, by, bx + bs, by + bs, nvgLerpRGBA(hue, black, 0.05f), nvgLerpRGBA(hue, black, 0.4f)));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgMoveTo(vg, bx + 12, by + 1.2f);
        nvgLineTo(vg, bx + bs - 12, by + 1.2f);
        nvgStrokeColor(vg, nvgRGBAf(1, 1, 1, 0.35f));
        nvgStrokeWidth(vg, 1.2f);
        nvgStroke(vg);
        const NVGcolor white = nvgRGB(255, 255, 255);
        nvgSave(vg);
        nvgTranslate(vg, bx + bs / 2, by + bs / 2);
        nvgScale(vg, 0.8f, 0.8f);
        nvgTranslate(vg, -(bx + bs / 2), -(by + bs / 2));
        DrawTileIcon(vg, tool, bx + bs / 2 - 16, by + bs / 2, &white);
        nvgRestore(vg);
        // Compress games is experimental for 1.0 (1A): its pill beside the picture
        if (tool == kCompressTool) draw::ExperimentalPill(vg, t, bx + bs + 14, by + bs / 2, m.cz_exp_pill, 12);
        DrawTileWords(vg, x, y, fit, titles[tool], subs[tool]);
        nvgRestore(vg);
    }
    // without a game card, the place of its tile: a dashed outline, which it falls into once it is in
    if (!card) {
        const float x = 48 + ColOf(kTiles) * (kTileW + kTileGap);
        const float y = 120 + (kTileH + 42) + float(RowOf(kTiles) - 1) * (kTileH + kRowGap);
        nvgSave(vg);
        nvgGlobalAlpha(vg, ui::Appear(m_more_at + 0.05 * kTiles, 0.4f));
        NVGcolor edge = t.muted;
        edge.a = 0.55f;
        DashedRound(vg, x + 1, y + 1, kTileW - 2, kTileH - 2, 16, edge);
        const char* title = m.gc_tile;
        const char* sub = m_card_in ? m.gc_reading : TrT().gc_ghost;
        const float tw = ui::TextWidth(vg, 17, title), room = kTileW - 32;
        ui::Text(vg, x + kTileW / 2, y + kTileH / 2 - 18, tw > room ? 17 * room / tw : 17.f, t.muted, title, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFontSize(vg, 13);
        nvgTextLineHeight(vg, 1.3f);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_TOP);
        nvgFillColor(vg, t.muted);
        nvgTextBox(vg, x + 16, y + kTileH / 2 + 2, room, sub, nullptr);
        nvgRestore(vg);
    }
    // X opens MTP from any tile (#19)
    std::vector<ui::Hint> hints = {{ui::glyph::A, m.open, HidNpadButton_A}, {ui::glyph::X, "MTP", HidNpadButton_X}};
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

// The title of a tile and the line under it, as they fit (#21). The title a little smaller when it
// is long (as «Desde el ordenador (MTP)»). The line in two lines at 14, else smaller; when it needs
// three, the two go up into the room under the picture. Measured only when a text changes.
App::TileFit App::FitTile(NVGcontext* vg, const char* title, const std::string& sub) {
    TileFit f;
    f.title = title;
    f.sub = sub;
    const float w = kTileW - 40;
    const float tw = ui::TextWidth(vg, 19, title);
    f.title_size = tw > w ? std::max(15.f, 19 * w / tw) : 19.f;
    if (sub.empty()) return f;
    // each letter is rounded to whole pixels of the screen, so the same words take a little more or
    // less at another scale: a line that just fits here could need one more when it is drawn
    const float safe = w * 0.96f;
    const auto lines = [&](float size) {
        const float one = draw::BoxHeight(vg, safe, size, "Ag");
        return one > 0 ? int(draw::BoxHeight(vg, safe, size, sub.c_str()) / one + 0.5f) : 1;
    };
    for (const float size : {14.f, 13.f, 12.f}) {
        if (lines(size) <= 2) {
            f.sub_size = size;
            return f;
        }
    }
    // where two lines at 14 end is where the words of a tile end; the title stays under the
    // picture (its bubble ends at 68)
    const float bottom = f.sub_y + 2 * draw::BoxHeight(vg, w, 14, "Ag");
    for (const float size : {12.f, 11.f}) {
        const float top = bottom - draw::BoxHeight(vg, safe, size, sub.c_str());
        if (top - 16 >= 80) {
            f.sub_size = size;
            f.sub_y = top;
            f.title_y = top - 16;
            return f;
        }
    }
    // longer still: as high as it goes, and cut by the tile
    f.sub_size = 11;
    f.title_y = 80;
    f.sub_y = 96;
    return f;
}

void App::DrawTileWords(NVGcontext* vg, float x, float y, const TileFit& fit, const char* title, const char* sub) {
    const Theme& t = m_theme;
    nvgSave(vg);
    nvgIntersectScissor(vg, x + 12, y, kTileW - 24, kTileH - 6);
    ui::Title(vg, x + 20, y + fit.title_y, fit.title_size, t.text, title);
    draw::Box(vg, x + 20, y + fit.sub_y, kTileW - 40, fit.sub_size, t.muted, sub);
    nvgRestore(vg);
}

// The pictures of the tiles, drawn in the blue of work: an SD card, a screen, a plug, a shop, a
// safe, a pie, a wand and a moon.
void App::DrawTileIcon(NVGcontext* vg, int tile, float x, float cy, const NVGcolor* ink) {
    const Theme& t = m_theme;
    const NVGcolor c = ink ? *ink : t.work;
    // each picture moves a little in its own way (2A)
    nvgSave(vg);
    if (ui::Lively()) {
        const float tt = float(m_time) + float(tile) * 0.7f;
        const float px = x + 16, py = cy;
        switch (tile) {
            case 0: nvgTranslate(vg, 0, -3 * std::fabs(std::sin(tt * 1.6f))); break;              // the card hops
            case 2: {                                                                                // the plug beats
                const float k = 1 + 0.08f * std::max(0.f, std::sin(tt * 4.f));
                nvgTranslate(vg, px, py);
                nvgScale(vg, k, k);
                nvgTranslate(vg, -px, -py);
                break;
            }
            case 3:                                                                                  // the shop sways
                nvgTranslate(vg, px, py - 16);
                nvgRotate(vg, 0.07f * std::sin(tt * 1.5f));
                nvgTranslate(vg, -px, -(py - 16));
                break;
            case 10:                                                                                 // the press squeezes
            case 5:
            case 4: {                                                                                // pie and safe breathe
                const float k = 1 + 0.05f * std::sin(tt * 2.f);
                nvgTranslate(vg, px, py);
                nvgScale(vg, k, k);
                nvgTranslate(vg, -px, -py);
                break;
            }
            case 6:                                                                                  // the wand waves
                nvgTranslate(vg, x + 2, cy + 14);
                nvgRotate(vg, -0.22f * (0.5f + 0.5f * std::sin(tt * 3.f)));
                nvgTranslate(vg, -(x + 2), -(cy + 14));
                break;
            default: break;
        }
        if (tile == 1 && std::fmod(tt, 1.8f) > 1.2f) nvgGlobalAlpha(vg, 0.55f); // the screen blinks
        if (tile == 7) {                                                         // the moon glows
            NVGcolor glow = c;
            glow.a = 0.25f + 0.2f * std::sin(tt * 2.f);
            NVGcolor clear = c;
            clear.a = 0;
            nvgBeginPath(vg);
            nvgCircle(vg, x + 16, cy, 26);
            nvgFillPaint(vg, nvgRadialGradient(vg, x + 16, cy, 8, 26, glow, clear));
            nvgFill(vg);
        }
    }
    nvgStrokeColor(vg, c);
    nvgFillColor(vg, c);
    nvgStrokeWidth(vg, 2.6f);
    switch (tile) {
        case 0: // an SD card
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 6, cy - 16);
            nvgLineTo(vg, x + 26, cy - 16);
            nvgLineTo(vg, x + 26, cy + 16);
            nvgLineTo(vg, x, cy + 16);
            nvgLineTo(vg, x, cy - 10);
            nvgClosePath(vg);
            nvgStroke(vg);
            for (int k = 0; k < 3; k++) ui::FillRound(vg, x + 8 + k * 5.5f, cy - 12, 3, 7, 1, c);
            break;
        case 1: // a computer screen
            ui::StrokeRound(vg, x - 2, cy - 15, 36, 24, 3, c, 2.6f);
            ui::FillRound(vg, x + 10, cy + 12, 12, 3, 1, c);
            ui::FillRound(vg, x + 6, cy + 16, 20, 2.6f, 1, c);
            break;
        case 2: // a plug
            ui::StrokeRound(vg, x + 6, cy - 6, 20, 16, 3, c, 2.6f);
            ui::FillRound(vg, x + 10, cy - 15, 3, 9, 1, c);
            ui::FillRound(vg, x + 19, cy - 15, 3, 9, 1, c);
            ui::FillRound(vg, x + 14.5f, cy + 10, 3, 8, 1, c);
            break;
        case 3: // a shop with an awning
            nvgBeginPath(vg);
            nvgMoveTo(vg, x, cy - 6);
            nvgLineTo(vg, x + 4, cy - 15);
            nvgLineTo(vg, x + 30, cy - 15);
            nvgLineTo(vg, x + 34, cy - 6);
            nvgClosePath(vg);
            nvgStroke(vg);
            ui::StrokeRound(vg, x + 3, cy - 6, 28, 22, 2, c, 2.6f);
            ui::FillRound(vg, x + 13, cy + 4, 8, 12, 1, c);
            break;
        case 4: // a safe
            ui::StrokeRound(vg, x, cy - 15, 32, 30, 4, c, 2.6f);
            nvgBeginPath(vg);
            nvgCircle(vg, x + 16, cy, 7);
            nvgStroke(vg);
            ui::FillRound(vg, x + 15, cy - 3, 2, 6, 1, c);
            break;
        case 5: // a pie of space
            nvgBeginPath(vg);
            nvgCircle(vg, x + 16, cy, 15);
            nvgStroke(vg);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 16, cy);
            nvgArc(vg, x + 16, cy, 15, -1.5708f, 0.6f, NVG_CW);
            nvgClosePath(vg);
            nvgFill(vg);
            break;
        case 10: // a box pressed by two arrows (Compress games)
            ui::StrokeRound(vg, x + 4, cy - 6, 24, 12, 3, c, 2.6f);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 16, cy - 18);
            nvgLineTo(vg, x + 16, cy - 10);
            nvgMoveTo(vg, x + 11, cy - 15);
            nvgLineTo(vg, x + 16, cy - 10);
            nvgLineTo(vg, x + 21, cy - 15);
            nvgMoveTo(vg, x + 16, cy + 18);
            nvgLineTo(vg, x + 16, cy + 10);
            nvgMoveTo(vg, x + 11, cy + 15);
            nvgLineTo(vg, x + 16, cy + 10);
            nvgLineTo(vg, x + 21, cy + 15);
            nvgStroke(vg);
            break;
        case kPrepareTool: // two consoles and an arrow from one to the other
            ui::StrokeRound(vg, x - 4, cy - 12, 14, 24, 3, c, 2.4f);
            ui::StrokeRound(vg, x + 22, cy - 12, 14, 24, 3, c, 2.4f);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 12, cy);
            nvgLineTo(vg, x + 20, cy);
            nvgMoveTo(vg, x + 16, cy - 4);
            nvgLineTo(vg, x + 20, cy);
            nvgLineTo(vg, x + 16, cy + 4);
            nvgStroke(vg);
            break;
        case 8: // a tray with an arrow into it
            ui::StrokeRound(vg, x, cy + 2, 32, 14, 3, c, 2.6f);
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 16, cy - 16);
            nvgLineTo(vg, x + 16, cy + 6);
            nvgMoveTo(vg, x + 9, cy - 1);
            nvgLineTo(vg, x + 16, cy + 6);
            nvgLineTo(vg, x + 23, cy - 1);
            nvgStroke(vg);
            break;
        case 6: // a wand with a sparkle
            nvgBeginPath(vg);
            nvgMoveTo(vg, x + 2, cy + 14);
            nvgLineTo(vg, x + 22, cy - 6);
            nvgStroke(vg);
            for (int k = 0; k < 4; k++) {
                const float a = float(k) * 1.5708f;
                nvgBeginPath(vg);
                nvgMoveTo(vg, x + 26, cy - 10);
                nvgLineTo(vg, x + 26 + std::cos(a) * 8, cy - 10 + std::sin(a) * 8);
                nvgStroke(vg);
            }
            break;
        default: // a moon
            nvgBeginPath(vg);
            nvgCircle(vg, x + 16, cy, 15);
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgCircle(vg, x + 24, cy - 6, 13);
            nvgFillColor(vg, ink ? Hex(0x8a70f0) : t.panel); // in its bubble, the violet behind it
            nvgFill(vg);
            break;
    }
    nvgRestore(vg);
}

void App::UpdateTiles(u64 down, u64 held) {
    // three rows of four: left and right along a row, up and down to the same column
    const int tiles = TileCount(m_card.ok);
    m_tile = std::clamp(m_tile, 0, tiles - 1);
    const int row = RowOf(m_tile), col = ColOf(m_tile);
    if (Repeat(down, held, HidNpadButton_AnyLeft) && col > 0) m_tile--;
    if (Repeat(down, held, HidNpadButton_AnyRight) && m_tile + 1 < tiles && RowOf(m_tile + 1) == row) m_tile++;
    if (Repeat(down, held, HidNpadButton_AnyUp) && row > 0) m_tile = PlaceAt(row - 1, col, tiles);
    if (Repeat(down, held, HidNpadButton_AnyDown) && row + 1 < Rows(tiles)) m_tile = PlaceAt(row + 1, col, tiles);
    if (down & HidNpadButton_A) OpenMoreTile(m_tile);
    else if (down & HidNpadButton_X) OpenMoreTile(kMtpPlace); // a shortcut to MTP (#19)
}

// ---- the SD card and USB disks (4A) ----

void App::FollowPlaces() {
    if (m_time - m_places_checked < 2) return;
    m_places_checked = m_time;
    const More& m = TrM();
    std::vector<std::string> roots = {"sdmc:/"}, names = {Tr().sd_card};
    for (const auto& d : UsbDisks()) {
        roots.push_back(d.mount);
        names.push_back(std::string(m.usb_disk) + (d.label.empty() ? "" : " · " + d.label));
    }
    if (roots != m_place_roots) {
        const std::string current = m_place < int(m_place_roots.size()) ? m_place_roots[m_place] : "";
        m_place_roots = roots;
        m_place_names = names;
        // the disk shown was pulled out: back to the SD card
        const auto it = std::find(roots.begin(), roots.end(), current);
        if (it == roots.end() && !current.empty()) {
            m_place = 0;
            OpenFolder(roots[0], true);
        } else if (it != roots.end()) {
            m_place = int(it - roots.begin());
        }
    }
}

void App::OpenFolder(const std::string& folder, bool root) {
    m_folder = folder;
    m_folder_root = root;
    m_entries = ListFolder(folder, root, m_files_all);
    m_marked.assign(m_entries.size(), 0);
    m_mark_anchor = -1;
    m_file_focus = 0;
    m_file_first = 0;
    m_list_at = m_time;
}

void App::InstallMarkedFiles() {
    const auto& s = Tr();
    const More& m = TrM();
    std::vector<InstallJob> jobs;
    bool any = std::any_of(m_marked.begin(), m_marked.end(), [](char c) { return c; });
    std::vector<fileops::GameFile> files;
    for (size_t i = 0; i < m_entries.size(); i++) {
        const auto& e = m_entries[i];
        const bool chosen = any ? m_marked[i] : int(i) == m_file_focus;
        if (!chosen || e.name == "..") continue;
        if (e.dir) {
            // a folder marked: the games it holds (1A)
            if (any) {
                const auto inside = fileops::GamesUnder({e.path});
                files.insert(files.end(), inside.begin(), inside.end());
            }
            continue;
        }
        if (e.format.empty()) continue; // not a game
        files.push_back({e.name, e.parts, e.size, e.format});
    }
    for (const auto& f : files) {
        InstallJob job;
        job.game = f.name;
        job.label = f.parts.size() > 1 ? std::string(m.t_files) + " · " + std::to_string(f.parts.size()) : m.t_files;
        job.format = f.format;
        job.origin = InstallJob::Origin::File;
        job.resumable = true; // a journal while it installs (23A)
        job.parts = f.parts;
        job.file_id = "file:" + f.parts.front();
        job.size = f.size;
        job.nand = m_files_nand;
        job.color_key = f.name;
        job.delete_after = m_files_after; // 4A
        jobs.push_back(std::move(job));
    }
    if (jobs.empty()) {
        Notice(s.nothing_picked);
        return;
    }
    std::fill(m_marked.begin(), m_marked.end(), 0);
    QueueLocal(std::move(jobs));
    m_files_nand = false; // the next ones go to the SD card again
}

// Jobs that do not come from the library: the internal memory asks first, as on a game's page.
void App::QueueLocal(std::vector<InstallJob> jobs) {
    // in the order they go on: each game, then its update, then its DLC (an update is merged with
    // a game NXDock merged, and the console asks for the game before its DLC)
    const auto rank = [](const InstallJob& j) {
        u64 id = 0;
        u32 v = 0;
        if (!TitleFromName(j.game + " " + j.label, id, v)) return std::pair<u64, int>{~0ull, 0};
        const int kind = TitleKind(id);
        const u64 app = kind == 0 ? id : kind == 1 ? id & ~u64(0xFFF) : (id - 0x1000) & ~u64(0xFFF);
        return std::pair<u64, int>{app, kind};
    };
    std::stable_sort(jobs.begin(), jobs.end(), [&](const InstallJob& a, const InstallJob& b) { return rank(a) < rank(b); });
    if (!jobs.empty() && jobs.front().nand) {
        m_sd_checked = -100;
        CheckSdSpace();
        OpenDialog(DialogKind::Nand);
        m_dialog.jobs = std::move(jobs);
        return;
    }
    AddJobs(std::move(jobs));
}

void App::DrawFiles(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    FollowPlaces();
    CheckSdSpace();
    FollowConsoleHas(); // what the console has, for the tags of the files (13A)

    // the places on the left
    nvgBeginPath(vg);
    nvgRect(vg, kSideW, 73, 1, 664 - 73);
    nvgFillColor(vg, t.line);
    nvgFill(vg);
    draw::Section(vg, t, 28, 100, m.places);
    {
        // the chosen place glides there
        NVGcolor bg = t.work;
        bg.a = 0.16f;
        const float py = m_glide_side.Step(118 + m_place * 50.f);
        ui::FillRound(vg, 14, py, kSideW - 28, 42, 10, bg);
        if (m_files_side) ui::Focus(vg, t, 14, py, kSideW - 28, 42, 10, m_time);
    }
    for (int i = 0; i < int(m_place_roots.size()); i++) {
        const float y = 118 + i * 50;
        const bool on = i == m_place;
        AddHit(14, y - 3, kSideW - 28, 48, HitKind::MorePlace, i); // 48 px for a finger
        nvgSave(vg);
        nvgScissor(vg, 24, y, kSideW - 48, 42);
        ui::Text(vg, 28, y + 21, 16, on ? t.text : t.muted, m_place_names[i].c_str());
        nvgRestore(vg);
    }
    if (m_place_roots.size() < 2) {
        draw::Box(vg, 28, 118 + 60, kSideW - 56, 14, t.muted, m.no_usb);
    }

    // where we are, and the list
    const float lx = kSideW + 24, lw = kWidth - kSideW - 48;
    const Tools& tt = TrT();
    // the view on the right: the games, or every file (1A)
    float vx = lx + lw;
    {
        const char* names[2] = {tt.fv_games, tt.fv_all};
        float widths[2], all = 0;
        for (int k = 0; k < 2; k++) all += widths[k] = ui::TextWidth(vg, 14, names[k]) + 28;
        vx -= all;
        ui::StrokeRound(vg, vx, 89, all, 30, 15, t.line, 1);
        float cx = vx;
        for (int k = 0; k < 2; k++) {
            const bool on = (k == 1) == m_files_all;
            if (on) ui::FillRound(vg, cx, 89, widths[k], 30, 15, t.work);
            ui::Text(vg, cx + widths[k] / 2, 104, 14, on ? t.on_work : t.muted, names[k], NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
            AddHit(cx, 80, widths[k], 48, HitKind::FilesView, k);
            cx += widths[k];
        }
    }
    // what was copied or cut, to paste
    if (!m_clip.empty()) {
        char text[300];
        std::snprintf(text, sizeof(text), m_clip_move ? tt.fc_move_fmt : tt.fc_copy_fmt, int(m_clip.size()), draw::Size(m_clip_bytes).c_str(),
                      m_clip_from.c_str());
        const float cw = std::min(ui::TextWidth(vg, 14, text) + 28, lw * 0.5f);
        vx -= cw + 10;
        NVGcolor bg = t.work;
        bg.a = 0.16f;
        ui::FillRound(vg, vx, 89, cw, 30, 15, bg);
        nvgSave(vg);
        nvgIntersectScissor(vg, vx + 12, 89, cw - 24, 30);
        ui::Text(vg, vx + 14, 104, 14, t.text, text);
        nvgRestore(vg);
    }
    nvgSave(vg);
    nvgScissor(vg, lx, 86, vx - lx - 12, 30);
    const float path_end = ui::Text(vg, lx + 4, 104, 15, t.muted, m_folder.c_str());
    nvgRestore(vg);
    {
        // while the console is read, said in blue after the path; it fades once the tags are there
        const float a = m_has_ready ? 1 - ui::Appear(m_has_at + 0.4, 0.4f) : 1.f;
        const bool games = std::any_of(m_entries.begin(), m_entries.end(), [](const LocalEntry& e) { return !e.dir && !e.format.empty(); });
        if (a > 0 && games) {
            nvgGlobalAlpha(vg, a);
            nvgSave(vg);
            nvgScissor(vg, lx, 86, vx - lx - 12, 30);
            ui::Text(vg, std::min(path_end + 16, vx - 12 - ui::TextWidth(vg, 13, m.fs_comparing)), 104, 13, t.work, m.fs_comparing);
            nvgRestore(vg);
            nvgGlobalAlpha(vg, 1.f);
        }
    }
    if (m_entries.empty()) {
        ui::Text(vg, lx + lw / 2, 300, 18, t.muted, m.empty_folder, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    }
    // what is marked, for where it goes and the SD card without room (12A)
    int count = 0;
    unsigned long long bytes = 0;
    for (size_t i = 0; i < m_entries.size(); i++) {
        if (m_marked[i]) {
            count++;
            bytes += m_entries[i].size;
        }
    }
    if (NoRoomAppears(1, bytes, m_files_nand)) m_files_noroom = true;
    const bool noroom = NoRoomShown(bytes, m_files_nand);
    if (!noroom) m_files_noroom = false;
    const int visible = noroom ? kVisibleRows - 1 : kVisibleRows;
    m_file_focus = std::clamp(m_file_focus, 0, std::max(0, int(m_entries.size()) - 1));
    if (m_file_focus < m_file_first) m_file_first = m_file_focus;
    if (m_file_focus >= m_file_first + visible) m_file_first = m_file_focus - visible + 1;
    if (!m_entries.empty()) {
        // the focus glides from row to row (3A)
        const float fy = m_glide_list.Step(kRowTop + (m_file_focus - m_file_first) * kRowPitch);
        ui::FillRound(vg, lx, fy, lw, 44, ui::kRowR, t.panel2);
        if (!m_files_side && !m_files_noroom) ui::Focus(vg, t, lx, fy, lw, 44, ui::kRowR, m_time);
    }
    ListArea(lx, kRowTop, lw, visible * kRowPitch, kRowPitch);
    ui::ScrollThumb(vg, t, kWidth - 14, kRowTop, visible * kRowPitch - 6, float(m_file_first), float(visible), float(m_entries.size()), "files");
    for (int r = 0; r < visible && m_file_first + r < int(m_entries.size()); r++) {
        const int i = m_file_first + r;
        const auto& e = m_entries[i];
        const float y = kRowTop + r * kRowPitch, cy = y + 22;
        // the rows come in one after another
        const float in = ui::EaseOut(ui::Appear(m_list_at + 0.04 * r, 0.3f));
        nvgSave(vg);
        nvgTranslate(vg, -(1 - in) * 24, 0);
        nvgGlobalAlpha(vg, in);
        AddHit(lx + 50, y - 2, lw - 50, 48, HitKind::MoreRow, i);
        if (e.name != "..") {
            // files and folders can be marked (1A)
            draw::TickBox(vg, t, lx + 14, cy, m_marked[i], "file:" + e.path);
            AddHit(lx, y - 2, 50, 48, HitKind::MoreMark, i);
        }
        if (e.dir) draw::FolderIcon(vg, t, lx + 54, cy);
        else draw::FileIcon(vg, t, lx + 54, cy);
        std::string name = e.name;
        if (e.parts.size() > 1) {
            char split[48];
            std::snprintf(split, sizeof(split), m.split_fmt, int(e.parts.size()));
            name += "  (" + std::string(split) + ")";
        }
        u64 tid = 0;
        u32 tver = 0;
        const bool titled = !e.dir && TitleFromName(e.name, tid, tver);
        // next to what the console has (13A): installed and older dimmed, new for a game in green;
        // the tags come one after another once the console has been read
        const FileMatch match = titled && m_has_ready && !e.format.empty() ? MatchFile(m_has, tid, tver) : FileMatch{};
        const float tag_in = match.state == FileState::Unknown ? 0.f : ui::Appear(m_has_at + 0.08 * r, 0.35f);
        const bool dim = match.state == FileState::Installed || match.state == FileState::Older;
        const int kind = titled ? TitleKind(tid) : 0;
        char state_text[120] = "";
        const char* state_label = nullptr;
        NVGcolor state_col = t.muted;
        bool state_tick = false;
        // a version as the rest of NXDock says it ("Update 3"); a DLC has no updates: its number
        const auto said = [kind](unsigned v) { return kind == 2 ? "v" + std::to_string((v >> 16) ? v >> 16 : v) : VersionText(v); };
        if (tag_in > 0) {
            state_label = state_text;
            if (match.state == FileState::Installed) {
                std::snprintf(state_text, sizeof(state_text), m.fs_installed_fmt, said(kind == 0 ? match.running : match.installed).c_str());
                state_tick = true;
            } else if (match.state == FileState::Older) {
                std::snprintf(state_text, sizeof(state_text), m.fs_older_fmt, said(match.installed).c_str());
            } else {
                state_label = kind == 2 ? m.fs_dlc : m.fs_update;
                state_col = t.ok;
            }
        }
        const char* kind_tag = kind == 0 ? m.game_word : kind == 1 ? m.ic_update_word : m.ic_dlc_word;
        const float kind_w = titled ? ui::TextWidth(vg, 13, kind_tag) + 14 : 0, kind_x = lx + lw - 170 - kind_w;
        const float state_w = state_label ? ui::TextWidth(vg, 13, state_label) + (state_tick ? 34 : 18) : 0;
        const float state_max = kind_x - 10 - state_w;
        const float name_right = std::min(lx + lw - (titled ? 340 : 220), state_label ? state_max - 8 : 1e9f);
        if (dim) nvgGlobalAlpha(vg, in * (1 - 0.45f * tag_in));
        nvgSave(vg);
        nvgScissor(vg, lx + 90, y, std::max(40.f, name_right - lx - 90), 44);
        const float nx = ui::Text(vg, lx + 90, cy, 16, e.dir || !e.format.empty() ? t.text : t.muted, name.c_str());
        nvgRestore(vg);
        if (e.name != "..") {
            const auto guard = fileops::GuardOf(e.path);
            if (guard == fileops::Guard::System || guard == fileops::Guard::Self) {
                Padlock(vg, std::min(nx + 10, name_right), cy, t.muted);
            }
        }
        if (titled) {
            // what it is, as the numbers alone do not say it
            const NVGcolor col = kind == 0 ? t.work : kind == 1 ? t.cyan : t.violet;
            ui::StrokeRound(vg, kind_x, cy - 9, kind_w, 18, 9, col, 1.f);
            ui::Text(vg, kind_x + kind_w / 2, cy, 13, col, kind_tag, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        }
        if (state_label) {
            const float px = std::max(std::min(nx + 12, state_max), lx + 90);
            const float pop = ui::EaseOutBack(tag_in);
            nvgSave(vg);
            nvgGlobalAlpha(vg, in * std::min(1.f, tag_in * 1.5f));
            nvgTranslate(vg, px, cy);
            nvgScale(vg, 0.7f + 0.3f * pop, 0.7f + 0.3f * pop);
            nvgTranslate(vg, -px, -cy);
            NVGcolor bg = state_col;
            bg.a = match.state == FileState::ForGame ? 0.2f : 0.16f;
            ui::FillRound(vg, px, cy - 11, state_w, 22, 11, t.panel2);
            ui::FillRound(vg, px, cy - 11, state_w, 22, 11, bg);
            float sx = px + 9;
            if (state_tick) {
                ui::CheckMark(vg, sx + 5, cy, 10, state_col, 2.f);
                sx += 16;
            }
            ui::Text(vg, sx, cy, 13, state_col, state_label);
            nvgRestore(vg);
        }
        if (!e.dir) {
            std::string fmt = e.format;
            if (fmt.empty()) {
                // a file that is not a game: its extension
                const auto dot = e.name.find_last_of('.');
                if (dot != std::string::npos && dot + 1 < e.name.size() && e.name.size() - dot <= 6) fmt = e.name.substr(dot + 1);
            }
            for (auto& c : fmt) c = char(std::toupper((unsigned char)c));
            ui::Text(vg, lx + lw - 120, cy, 15, t.muted, fmt.c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            ui::Text(vg, lx + lw - 14, cy, 15, t.muted, draw::Size(e.size).c_str(), NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        }
        nvgRestore(vg);
    }

    // what is marked, and where it goes in large: the SD card unless chosen for this install
    const float sy = 586, sh = 64;
    if (noroom) DrawNoRoom(vg, lx, sy - 58, lw, bytes, m_files_noroom && !m_files_side, 1);
    char text[200];
    std::snprintf(text, sizeof(text), m.marked_short_fmt, count, draw::Size(bytes).c_str());
    const float mw = std::max({190.f, ui::TextWidth(vg, 16, text) + 40, ui::TextWidth(vg, 13, tt.fa_switch) + 98});
    draw::Panel(vg, t, lx, sy, mw, sh, 12);
    ui::CheckMark(vg, lx + 22, sy + 21, 12, t.work, 2.4f);
    ui::Text(vg, lx + 40, sy + 21, 16, t.text, text);
    draw::Toggle(vg, t, lx + 16, sy + 45, m_files_after, "files-after");
    ui::Text(vg, lx + 80, sy + 45, 13, m_files_after ? t.text : t.muted, tt.fa_switch); // clear of the switch
    AddHit(lx, sy, mw, sh, HitKind::FilesAfter);
    DestCards(vg, lx + mw + 12, sy, lw - mw - 12, sh, m_files_nand, bytes, HitKind::FilesDest);

    std::vector<ui::Hint> hints = {{ui::glyph::Y, m.mark, HidNpadButton_Y},
                                   {ui::glyph::ZL, tt.fm_all, HidNpadButton_ZL},
                                   {ui::glyph::Plus, tt.fm_actions, HidNpadButton_Plus},
                                   {ui::glyph::X, m.install_marked, HidNpadButton_X},
                                   {ui::glyph::ZR, m.dc_switch, HidNpadButton_ZR},
                                   {ui::glyph::B, s.back, HidNpadButton_B}};
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
    if (m_files_menu) DrawFilesMenu(vg);
}

void App::UpdateFiles(u64 down, u64 held) {
    if (m_files_menu) {
        UpdateFilesMenu(down, held);
        return;
    }
    if (!(held & HidNpadButton_Y)) m_mark_anchor = -1; // the range ends when Y is let go
    if (Repeat(down, held, HidNpadButton_AnyLeft)) m_files_side = true;
    if (Repeat(down, held, HidNpadButton_AnyRight)) m_files_side = false;
    if (down & HidNpadButton_ZR) m_files_nand = !m_files_nand;
    if (m_files_side) {
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_place > 0) m_place--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_place < int(m_place_roots.size()) - 1) m_place++;
        if ((down & HidNpadButton_A) && m_place < int(m_place_roots.size())) {
            OpenFolder(m_place_roots[m_place], true);
            m_files_side = false;
        }
        if (down & HidNpadButton_B) LeaveMoreScreen();
        return;
    }
    // the button of the SD card without room (12A), under the list
    unsigned long long bytes = 0;
    for (size_t i = 0; i < m_entries.size() && i < m_marked.size(); i++) {
        if (m_marked[i]) bytes += m_entries[i].size;
    }
    const bool noroom = NoRoomShown(bytes, m_files_nand);
    if (!noroom) m_files_noroom = false;
    if (m_files_noroom) {
        if (down & HidNpadButton_A) {
            UseNandOnce(1);
            return;
        }
        if (Repeat(down, held, HidNpadButton_AnyUp)) m_files_noroom = false;
        down &= ~u64(HidNpadButton_A | HidNpadButton_AnyUp | HidNpadButton_AnyDown);
    } else if (noroom && m_file_focus >= int(m_entries.size()) - 1 && Repeat(down, held, HidNpadButton_AnyDown)) {
        m_files_noroom = true;
        down &= ~u64(HidNpadButton_AnyDown);
    }
    const int before = m_file_focus;
    if (Repeat(down, held, HidNpadButton_AnyUp) && m_file_focus > 0) m_file_focus--;
    if (Repeat(down, held, HidNpadButton_AnyDown) && m_file_focus < int(m_entries.size()) - 1) m_file_focus++;
    // Y held while moving marks the rows in between, as the first one was set (1A)
    if (held & HidNpadButton_Y) FilesMarkMove(before, m_file_focus);
    const bool has = m_file_focus >= 0 && m_file_focus < int(m_entries.size());
    if (has && (down & (HidNpadButton_A | HidNpadButton_Y))) {
        const auto e = m_entries[m_file_focus];
        if (e.dir && (down & HidNpadButton_A)) {
            const bool to_root = e.name == ".." && std::find(m_place_roots.begin(), m_place_roots.end(), e.path) != m_place_roots.end();
            OpenFolder(e.path, to_root);
        } else if (!e.dir && (down & HidNpadButton_A) && IsTextName(e.name)) {
            OpenViewer(e); // read only (20A)
            return;
        } else if (!e.dir && (down & HidNpadButton_A) && IsImageName(e.name)) {
            OpenImage(e); // read only (12A of 01/12)
            return;
        } else if (!e.dir && (down & HidNpadButton_A) && LowerExt(e.name) == "nro") {
            AskOpenNro(e); // after a question: NXDock closes (22A)
            return;
        } else if (e.name != "..") {
            m_marked[m_file_focus] = !m_marked[m_file_focus];
            if (down & HidNpadButton_Y) {
                m_mark_anchor = m_file_focus;
                m_mark_value = m_marked[m_file_focus];
            }
        }
    }
    if (down & HidNpadButton_ZL) {
        // all, or none when all are marked
        bool all = true;
        for (size_t i = 0; i < m_entries.size(); i++) all = all && (m_entries[i].name == ".." || m_marked[i]);
        for (size_t i = 0; i < m_entries.size(); i++) m_marked[i] = !all && m_entries[i].name != "..";
    }
    if ((down & (HidNpadButton_Plus | HidNpadButton_Minus)) && !m_fwork) OpenFilesMenu(); // + (1A); - as before
    if (down & HidNpadButton_X) InstallMarkedFiles();
    if (down & HidNpadButton_B) {
        // up a folder, then back to the tiles
        if (!m_folder_root && !m_entries.empty() && m_entries[0].name == "..") {
            const auto up = m_entries[0].path;
            OpenFolder(up, std::find(m_place_roots.begin(), m_place_roots.end(), up) != m_place_roots.end());
        } else {
            LeaveMoreScreen();
        }
    }
}

// ---- MTP and NS-USBloader (5A) ----

void App::FollowUsb() {
    auto& usb = UsbLink();
    if (!usb.Started() || !m_queue) return;
    std::vector<std::string> names;
    if (!m_usb_active && usb.TakeList(names)) {
        std::vector<InstallJob> jobs;
        for (const auto& n : names) {
            const std::string fmt = GameFormat(n);
            if (fmt.empty()) continue;
            InstallJob job;
            job.game = BaseName(n);
            job.label = TrM().usb_from;
            job.format = fmt;
            job.origin = InstallJob::Origin::Usb;
            job.parts = {n};
            job.file_id = "usb:" + n;
            job.nand = m_files_nand;
            job.color_key = job.game;
            jobs.push_back(std::move(job));
        }
        if (jobs.empty()) {
            usb.SayDone();
            return;
        }
        m_usb_active = true;
        QueueLocal(std::move(jobs));
        m_files_nand = false; // the next ones go to the SD card again
        return;
    }
    if (m_usb_active && m_dialog.kind == DialogKind::None) {
        // what came over the cable is installed (or was cancelled): the computer is told
        const auto jobs = m_queue->Jobs();
        const bool pending = std::any_of(jobs.begin(), jobs.end(), [](const InstallJob& j) {
            return j.origin == InstallJob::Origin::Usb && (j.state == InstallJob::State::Waiting || j.state == InstallJob::State::Running);
        });
        if (!pending) {
            usb.SayDone();
            m_usb_active = false;
        }
    }
}

void App::DrawArrival(NVGcontext* vg) {
    const Theme& t = m_theme;
    const auto& s = Tr();
    const More& m = TrM();
    const bool mtp = m_more == MoreScreen::Mtp;
    const MtpView mv = mtp ? MtpSnapshot() : MtpView{};
    const bool connected = mtp ? mv.connected : UsbLink().Connected();

    const float px = 48, py = 98, pw = (kWidth - 96 - 36) / 2, ph = 540;
    // what to do on the computer
    draw::Panel(vg, t, px, py, pw, ph, 16);
    const float title_w = ui::Text(vg, px + 26, py + 36, 22, t.text, mtp ? m.mtp_title : m.usb_title) - (px + 26);
    // the speed of the cable once it is in (USB A of 14/11)
    FollowUsb3(connected);
    const bool chip = Usb3ChipKind() != kU3None;
    if (!chip && m_mtp_unit < 0) m_mtp_unit = 0;
    if (!chip) m_usb_chip_focus = false;
    float y = py + 64;
    if (mtp && chip) {
        // in the row of the title, as the panel is full; short when the title leaves little room
        const bool short_form = Usb3ChipWidth(vg, false) > pw - 52 - title_w - 16;
        DrawUsb3Chip(vg, px + pw - 22 - Usb3ChipWidth(vg, short_form), py + 14, m_mtp_unit < 0, short_form);
    }
    if (mtp) {
        y += draw::Box(vg, px + 26, y, pw - 52, 16, t.muted, m.mtp_hint) + 18;
        struct Folder { const char* name; const char* sub; bool off; };
        const Folder folders[] = {{m.mtp_install_sd, m.mtp_install_sd_sub, false},
                                  {m.mtp_install_nand, mv.nand_allowed ? m.nand_allowed : m.mtp_install_nand_sub, !mv.nand_allowed},
                                  {m.mtp_sd_card, m.mtp_sd_card_sub, false}};
        for (const auto& f : folders) {
            ui::FillRound(vg, px + 26, y, pw - 52, 58, 12, t.panel2);
            ui::StrokeRound(vg, px + 26.5f, y + .5f, pw - 53, 57, 12, t.line, 1);
            nvgGlobalAlpha(vg, f.off ? 0.55f : 1.f);
            draw::FolderIcon(vg, t, px + 44, y + 29);
            ui::Text(vg, px + 82, y + 19, 16, t.text, f.name);
            ui::Text(vg, px + 82, y + 41, 13, t.muted, f.sub);
            nvgGlobalAlpha(vg, 1.f);
            y += 64;
        }
        // the read-only folders, each with its switch (8A)
        const Tools& tt = TrT();
        ui::Text(vg, px + 28, y + 12, 13, t.muted, tt.mu_title);
        y += 24;
        const bool disk = !UsbDisks().empty();
        const struct { const char* name; const char* sub; } units[] = {
            {tt.mu_installed, tt.mu_installed_sub}, {tt.mu_saves, tt.mu_saves_sub}, {tt.mu_album, tt.mu_album_sub},
            {tt.mu_usb, disk ? tt.mu_usb_sub : tt.mu_usb_none}};
        for (int k = 0; k < 4; k++) {
            const bool on = (m_ui.mtp_units >> k) & 1;
            if (k == m_mtp_unit) {
                ui::FillRound(vg, px + 26, y, pw - 52, 46, 10, t.panel2);
                ui::Focus(vg, t, px + 26, y, pw - 52, 46, 10, m_time);
            }
            AddHit(px + 26, y - 1, pw - 52, 48, HitKind::MtpUnit, k);
            nvgSave(vg);
            nvgScissor(vg, px + 40, y, pw - 52 - 90, 46);
            const float nx = ui::Text(vg, px + 44, y + 23, 15, on ? t.text : t.muted, units[k].name) + 10;
            ui::Text(vg, nx, y + 23, 13, t.muted, units[k].sub);
            nvgRestore(vg);
            draw::Toggle(vg, t, px + pw - 26 - 62, y + 23, on, "mtp-unit:" + std::to_string(k));
            y += 50;
        }
    } else {
        const float steps_h = draw::Box(vg, px + 26, y, pw - 52, 17, t.muted, m.usb_steps);
        if (chip) DrawUsb3Chip(vg, px + 26, y + steps_h + 22, m_usb_chip_focus, false);
        // where what arrives goes, in large: the SD card unless chosen
        DestCards(vg, px + 20, py + ph - 84, pw - 40, 64, m_files_nand, 0, HitKind::FilesDest);
    }
    if (!m_more_error.empty() && !mtp) {
        draw::Box(vg, px + 26, py + ph - 150, pw - 52, 15, t.err, m_more_error.c_str());
    }

    // what is arriving
    const float rx = px + pw + 36;
    draw::Panel(vg, t, rx, py, pw, ph, 16);
    ui::Text(vg, rx + 26, py + 36, 22, t.text, m.arriving);
    ui::Text(vg, rx + 26, py + 66, 15, connected ? t.ok : t.muted, connected ? m.connected_usb : m.not_connected);
    // the job of the queue that comes from here, if any
    const auto& jobs = QueueJobs();
    const auto origin = mtp ? InstallJob::Origin::Mtp : InstallJob::Origin::Usb;
    const InstallJob* current = nullptr;
    int done = 0, failed = 0;
    for (const auto& j : jobs) {
        if (j.origin != origin) continue;
        if (j.state == InstallJob::State::Running) current = &j;
        if (j.state == InstallJob::State::Done) done++;
        if (j.state == InstallJob::State::Failed) failed++;
    }
    float cy = py + 96;
    if (current) {
        const auto live = m_queue->GetLive();
        ui::FillRound(vg, rx + 26, cy, pw - 52, 96, 12, t.panel2);
        ui::Cover(vg, t, rx + 40, cy + 16, 64, PlaceholderColor(current->color_key), Initial(current->game).c_str(), nullptr, false, false, 9, 0);
        nvgSave(vg);
        nvgScissor(vg, rx + 118, cy + 8, pw - 52 - 200, 40);
        ui::Text(vg, rx + 118, cy + 30, 17, t.text, current->game.c_str());
        nvgRestore(vg);
        float frac = live.total ? float(double(live.written) / double(live.total)) : 0.f;
        if (mtp && mv.size) frac = float(double(mv.received) / double(mv.size));
        char line[96];
        std::snprintf(line, sizeof(line), "%s · %.0f MB/s", current->nand ? s.internal : s.sd_card, mtp ? live.net_rate : live.write_rate);
        ui::Text(vg, rx + 118, cy + 54, 14, t.muted, line);
        ui::Progress(vg, t, rx + 118, cy + 70, pw - 52 - 200, 10, std::clamp(frac, 0.f, 1.f), t.work, m_time);
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%d %%", int(std::clamp(frac, 0.f, 1.f) * 100));
        ui::Text(vg, rx + pw - 40, cy + 48, 20, t.text, pct, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        cy += 112;
    }
    if (connected) {
        ui::Spinner(vg, rx + 36, cy + 16, 8, t.work, m_time);
        ui::Text(vg, rx + 54, cy + 16, 15, t.muted, m.waiting_files);
        cy += 40;
    }
    if (done || failed) {
        char line[96];
        std::snprintf(line, sizeof(line), m.count_fmt, done, failed);
        ui::Text(vg, rx + 26, cy + 10, 15, t.muted, line);
        cy += 34;
    }
    if (!m_more_error.empty() && mtp) {
        // on the side of what arrives: the left panel is full with the folders and their switches
        draw::Box(vg, rx + 26, cy + 4, pw - 52, 15, t.err, m_more_error.c_str());
    }
    {
        // the console, with what arrives flying into its screen (its Joy-Con in their own colours)
        const float ccx = rx + pw / 2 + 60, ccy = py + ph - 110, sw = 150, sh = 84, jw = 30;
        const float sx = ccx - sw / 2, sy = ccy - sh / 2;
        nvgBeginPath(vg);
        nvgRoundedRectVarying(vg, sx - jw, sy, jw, sh, sh / 2.6f, 0, 0, sh / 2.6f);
        nvgFillColor(vg, nvgRGB(0x0a, 0xb9, 0xe6));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRectVarying(vg, sx + sw, sy, jw, sh, 0, sh / 2.6f, sh / 2.6f, 0);
        nvgFillColor(vg, nvgRGB(0xff, 0x3c, 0x28));
        nvgFill(vg);
        ui::FillRound(vg, sx, sy, sw, sh, 3, nvgRGB(0x2b, 0x2f, 0x36));
        ui::FillRound(vg, sx + 7, sy + 7, sw - 14, sh - 14, 2, nvgRGB(0x11, 0x13, 0x17));
        NVGcolor glow = t.work;
        const float breathe = ui::Lively() ? 0.15f : ui::Still() ? 0.f : 0.06f;
        glow.a = current ? 0.4f + breathe * float(std::sin(m_time * 3)) : 0.12f;
        NVGcolor clear = t.work;
        clear.a = 0;
        nvgBeginPath(vg);
        nvgRect(vg, sx + 7, sy + 7, sw - 14, sh - 14);
        nvgFillPaint(vg, nvgRadialGradient(vg, ccx, ccy, 4, sw / 2, glow, clear));
        nvgFill(vg);
        if (current && ui::Lively()) {
            for (int k = 0; k < 3; k++) {
                const float p = float(std::fmod(m_time * 0.45 + k / 3.0, 1.0));
                const float fx = rx + 40 + (ccx - rx - 40) * p, fy = ccy + 30 - 60 * p + 70 * p * (1 - p);
                const float s = 22 * (1 - 0.6f * p * p);
                nvgGlobalAlpha(vg, std::min(1.f, p * 5) * (1 - p * p));
                ui::FillRound(vg, fx - s / 2, fy - s * 0.6f, s, s * 1.2f, 3, t.work);
                ui::FillRound(vg, fx - s / 4, fy - s * 0.2f, s / 2, 2, 1, t.on_work);
                nvgGlobalAlpha(vg, 1.f);
            }
        }
    }

    std::vector<ui::Hint> hints;
    // the internal memory allowed can be turned off again: only the SD card
    if (mtp) hints.push_back({ui::glyph::A, m_mtp_unit < 0 ? m.open : m.st_change, HidNpadButton_A});
    if (!mtp && m_usb_chip_focus) hints.push_back({ui::glyph::A, m.open, HidNpadButton_A});
    if (mtp) hints.push_back({ui::glyph::X, mv.nand_allowed ? m.mtp_sd_only : m.allow_nand, HidNpadButton_X});
    if (!mtp) hints.push_back({ui::glyph::ZR, m.dc_switch, HidNpadButton_ZR});
    hints.push_back({ui::glyph::Plus, TrT().fm_actions, HidNpadButton_Plus}); // USB 3.0 among them
    hints.push_back({ui::glyph::B, m.stop_back, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::ToggleMtpUnit(int unit) {
    m_ui.mtp_units ^= 1 << std::clamp(unit, 0, 3);
    m_ui.Save();
    // the folders are given when a computer connects: MTP starts again with them (nothing is arriving)
    if (MtpSnapshot().file.empty()) {
        MtpStop();
        OpenMoreScreen(MoreScreen::Mtp);
    }
    Notice(TrT().mu_note);
}

void App::UpdateArrival(u64 down, u64 held) {
    const bool chip = Usb3ChipKind() != kU3None;
    if (m_more == MoreScreen::Mtp) {
        // the chip of USB 3.0 is above the folders (-1)
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_mtp_unit > (chip ? -1 : 0)) m_mtp_unit--;
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_mtp_unit < 3) m_mtp_unit++;
        if (down & HidNpadButton_A) {
            if (m_mtp_unit < 0) OpenUsb3();
            else ToggleMtpUnit(m_mtp_unit);
            return;
        }
    }
    if (m_more == MoreScreen::Usb) {
        // up to the chip, down back to the cards
        if (Repeat(down, held, HidNpadButton_AnyUp) && chip) m_usb_chip_focus = true;
        if (Repeat(down, held, HidNpadButton_AnyDown)) m_usb_chip_focus = false;
        if ((down & HidNpadButton_A) && m_usb_chip_focus && chip) {
            OpenUsb3();
            return;
        }
    }
    if (m_more == MoreScreen::Mtp && (down & HidNpadButton_X)) {
        if (MtpSnapshot().nand_allowed) {
            MtpAllowNand(false); // only the SD card again, at once
            return;
        }
        // the internal memory, only after its question (Cancel in focus)
        OpenDialog(DialogKind::MtpNand);
        return;
    }
    if (m_more == MoreScreen::Usb && (down & HidNpadButton_ZR)) m_files_nand = !m_files_nand;
    if (down & HidNpadButton_B) LeaveMoreScreen();
}

} // namespace nxdock
