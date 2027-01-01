// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#pragma once
#include <future>
#include <map>
#include <set>
#include <thread>
#include <atomic>
#include <mutex>

#include <switch.h>
#include <memory>
#include <array>
#include <utility>
#include <vector>
#include "catalog.hpp"
#include "cable_usb.hpp"
#include "cheats_list.hpp"
#include "file_source.hpp"
#include "fileops.hpp"
#include "updater.hpp"
#include "versions_list.hpp"
#include "forwarder.hpp"
#include "child.hpp"
#include "config.hpp"
#include "covers.hpp"
#include "gfx.hpp"
#include "hbl_ini.hpp"
#include "history.hpp"
#include "install_queue.hpp"
#include "link.hpp"
#include "precheck.hpp"
#include "mods.hpp"
#include "shop.hpp"
#include "space.hpp"
#include "sdcheck_nx.hpp"
#include "queue_report.hpp"
#include "resume.hpp"
#include "compress_nx.hpp"
#include "vault.hpp"
#include "verify_round.hpp"
#include "push.hpp"
#include "sound.hpp"
#include "safety.hpp"
#include "speedtest.hpp"
#include "motion.hpp"
#include "theme.hpp"
#include "ui.hpp"
#include "file_match.hpp"
#include "text_view.hpp"
#include "usb30.hpp"
#include "compress_meta.hpp"
#include "report.hpp"
#include "shop_find.hpp"
#include "memwatch.hpp"
#include "net.hpp"
#include <deque>
#include <optional>

namespace nxdock {

// The console's keyboard was shown: its end is not a way back from the HOME menu (parental controls).
inline bool g_keyboard_shown = false;

// The colour of a cover without a picture and its initial (app.cpp).
unsigned PlaceholderColor(const std::string& key);
std::string Initial(const std::string& name);
// A version as people say it: "Update 3" (the number of the update), "No updates" for 0.
std::string VersionText(u32 version);
// Where the library is, as shown: its address without the scheme, or "USB cable".
std::string LibraryPlace(const std::string& url);
// The console and the computer, in 540 x 190, with the cable between them, or the air (app_cable.cpp).
void DrawConsoleAndComputer(NVGcontext* vg, const Theme& t, float x, float y, bool plugged, bool found, double time, bool wire_there);
// An error where there is little room (the pairing, the speed test): its title in `color`, what to
// do (or `todo` when it says nothing) and the code, small. Returns the height used.
float CompactError(NVGcontext* vg, const Theme& t, float x, float y, float w, const std::string& packed, NVGcolor color, const char* todo);

enum class Tab { Library, Shops, Queue, Installed, More, Settings };

// The title ID and the version in a file name ("Game [0100…][v65536].nsz"); false without an ID.
bool TitleFromName(const std::string& name, u64& id, u32& version);
// What a title ID is: 0 a game, 1 its update, 2 a DLC.
int TitleKind(u64 id);
// How many rows of the window of actions fit on the screen (more_actions.cpp, #18).
int ActRowsFit();
inline constexpr int kTabs = 6;

// The name of a style of Settings › Look, in the language in use.
const char* StyleName(int style);

// After a game has gone from In the console, when asked (7A): its folder in atmosphere/contents
// (its mods and cheats) and its tickets, each saved to the SD card first (more_console.cpp).
void RemoveGameExtras(unsigned long long app);

class App {
public:
    bool Init();
    void Exit();
    // Returns false when the user asks to leave.
    bool Frame();

private:
    // Everything on screen that answers to touch, rebuilt every frame.
    enum class HitKind { Button, Tab, Chip, Cover, QueueStrip, SettingsRow, PairRow, Remember, DetailRow, Dest, Install, QueueRow,
                         InstalledView, InstalledRow, ConsoleSize, ShopChip, FilesDest, DialogBack, DialogButton, MenuRow, MenuBack, WizItem, WizButton, WizMusic,
                         MoreTile, MorePlace, MoreRow, MoreMark, MoreSide, VaultGame, VaultCopy, SpaceAction, PickRow, ShopRow, ModRow, SdChoice, DialogLine, VersionChip, CompressRow, CompressMark, CompressFilter, Wifi, SearchChip,
                         OpenBubble, QuickRow, QuickBack, StyleCard,
                         FilesMenuRow, FilesMenuBack, FilesView, FilesAfter, ConsoleMissing, MtpUnit, VaultKind, VaultMenuRow, VaultMark, VaultCopyMark,
                         ActRow, ActBack, ActMore, DialogTick, ConsoleButton, ConsoleOrphans, ConsoleHidden, DialogTickExtra, RemoveStop, TicketRow,
                         NoRoomUse, NoRoomCompressed, ImageSide, PrepRow, PrepSource, PrepGo, CardRow, CardInstall, CardDest, ViewerArea, UsbChip, SigpatchInfo, SendReport, BuildNote, WakeButton, WakeRetry, SettingsGroup, CableCard, LinkOn, LinkOther,
                         ChildTab, ChildGame, ChildLock, ChildKey, ChildNothing };
    struct Hit {
        ui::HitRect rect;
        HitKind kind;
        int index;
    };

    // The parental controls (app_child.cpp): locked, only its screen is drawn and reached, by the buttons
    // (Update) and by a finger (ReadTouch); the questions that come meanwhile wait.
    enum class ChildPad { None, Unlock, New, Again };
    struct ChildGame {
        unsigned long long app;
        std::string name;
        long long idle;
    };
    struct ChildAnswer {
        unsigned long long app = 0;
        long status = 0;
        std::string body;
    };
    bool ChildScreen() const { return m_child_locked || m_child_pick || m_child_pad != ChildPad::None; }
    void LoadChild();
    bool SaveChild();
    void LockChild();
    void UnlockChild();
    void FollowChild();
    void BuildChildLists();
    int ChildCount() const;
    float ChildMaxScroll() const;
    void ChildTab(bool ask);
    void FollowChildAsks();
    void AskLibrary(unsigned long long app, const std::string& name);
    void ChildActivate(int index);
    void OpenChildPad(ChildPad pad);
    void PressChildKey(int key);
    void CheckChildPin();
    void UpdateChild(u64 down, u64 held);
    void ChildTouch(int count, float x, float y, u64& down);
    void DrawChildBar(NVGcontext* vg);
    void DrawChildGrid(NVGcontext* vg);
    void DrawChild(NVGcontext* vg);
    void DrawChildPad(NVGcontext* vg);
    std::string ChildGamesText() const;
    void ReadHbl();
    void WriteHbl(bool opens);
    void ActivateChildSetting(int row);
    void CloseChildPick();
    bool AllChildMarked() const;
    void TakeApproved();
    InstallJob PushedJob(const PushItem& p);
    ChildPrefs m_child;
    AlbumHbl m_hbl;
    bool m_child_locked = false, m_child_relock = false, m_child_ask_tab = false;
    bool m_child_pick = false, m_child_pick_all = false; // the games they can see, chosen in Settings
    ChildPad m_child_pad = ChildPad::None;
    std::string m_child_pin, m_child_first; // the digits written, and the new PIN written the first time
    bool m_child_turn_on = false, m_child_diff = false;
    int m_child_key = 4, m_child_focus = 0;
    double m_child_focus_at = -100, m_child_pad_at = -100, m_child_dot_at = -100, m_child_shake_at = -200, m_child_ok_at = -1, m_child_check_at = -1, m_child_wait_until = -100;
    double m_child_at = -100, m_child_tab_at = -100, m_child_hold_at = -1, m_child_list_at = -100, m_child_step_at = 0, m_child_read_at = -100;
    bool m_child_hold_touch = false, m_child_drag = false, m_child_scanned = false, m_child_ask_old = false;
    float m_child_scroll = 0, m_child_target = 0, m_child_fling = 0, m_child_drag_from = 0;
    std::vector<ChildGame> m_child_games;
    std::vector<int> m_child_wishes; // places in m_games
    std::pair<unsigned, unsigned> m_child_wish_for{~0u, ~0u};
    std::set<unsigned long long> m_child_marks;
    std::map<unsigned long long, AskState> m_child_asks;
    std::future<ChildAnswer> m_child_ask_job;
    std::string m_child_ask_name;
    std::vector<PushItem> m_child_approved;
    double m_applet_back_at = -100; // the console's keyboard closed: not the HOME menu

    // The first-run wizard (wizard.cpp) and the walk through the tabs after it.
    enum class WizKind { Choice, Toggle, Action, Button, Summary };
    struct WizItem {
        std::string label, sub;
        bool on;
        WizKind kind;
    };
    struct WizGroup {
        std::string title;
        std::vector<WizItem> items;
        int cols;
        bool small = false; // short tiles after their title, on one line
    };
    void OpenWizard();
    void CloseWizard(bool tour);
    void ApplyTheme(int mode); // 0 light, 1 dark, 2 as the console
    // the style (Settings › Look): its colours flow in and a wave of light leaves (cx, cy)
    void SetStyle(int style, float cx, float cy);
    void StepStyle();                    // the colours on their way, once a frame
    void DrawStyleWave(NVGcontext* vg); // the wave, over everything
    // the touch of the style in the opening, under the icon (centred at cx, cy, s wide)
    void DrawBootStyle(NVGcontext* vg, double a, float cx, float cy, float s, float veil);
    std::vector<WizGroup> WizardGroups();
    void WizardGo(int step);
    void ActivateWizard(int group, int item);
    void UpdateWizard(u64 down, u64 held);
    void DrawWizard(NVGcontext* vg);
    bool TourActive() const;
    void FollowTour();
    void EndTour();
    void DrawTour(NVGcontext* vg);
    bool m_wizard = false;
    int m_wiz_step = 0, m_wiz_group = 0, m_wiz_item = 0;
    bool m_wiz_fixing = false; // a step opened from the summary of the last one: Next goes back to it
    double m_wiz_step_at = 0;
    double m_tour_at = -100;
    ui::HitRect m_tab_rects[kTabs]{};

    // The More tab (3A, more.cpp): a tile for each tool and their screens.
    enum class MoreScreen { Tiles, Files, Mtp, Usb, Shops, Saves, Space, Mods, Card, Viewer, Image, Prepare };
    void OpenMoreTile(int tile);
    void OpenMoreScreen(MoreScreen screen);
    void LeaveMoreScreen();
    void DrawMore(NVGcontext* vg);
    void UpdateMore(u64 down, u64 held);
    void DrawTiles(NVGcontext* vg);
    // `ink`: its colour (the blue of work when none)
    void DrawTileIcon(NVGcontext* vg, int tile, float x, float cy, const NVGcolor* ink = nullptr);
    void UpdateTiles(u64 down, u64 held);
    // the SD card and USB disks (4A)
    void FollowPlaces();
    void OpenFolder(const std::string& folder, bool root);
    void InstallMarkedFiles();
    void QueueLocal(std::vector<InstallJob> jobs);
    void DrawFiles(NVGcontext* vg);
    void UpdateFiles(u64 down, u64 held);
    // MTP and NS-USBloader (5A)
    void FollowUsb();
    void DrawArrival(NVGcontext* vg);
    void UpdateArrival(u64 down, u64 held);
    // USB 3.0 (USB A of 14/11, more_usb3.cpp): a chip with the speed of the cable once it is in, its
    // sheet (what it gives, the risk, how), system_settings.ini changed with a copy kept, the reboot
    enum Usb3Chip { kU3None, kU3Slow, kU3Fast, kU3Pending, kU3Cable };
    void FollowUsb3(bool connected);
    int Usb3ChipKind() const;
    float Usb3ChipWidth(NVGcontext* vg, bool short_form) const;
    void DrawUsb3Chip(NVGcontext* vg, float x, float y, bool focused, bool short_form);
    const char* Usb3ChipText() const;
    const char* Usb3RowText() const; // the state, short, for the menu of +
    void OpenUsb3();
    void DrawUsb3Sheet(NVGcontext* vg);
    void UpdateUsb3Sheet(u64 down, u64 held);
    void Usb3Do(int action);
    void RebootWhenIdle();
    void FollowReboot();
    Usb30State m_usb3;
    bool m_usb3_read = false;
    int m_usb_speed = 0;               // 0 not known, 2 USB 2.0, 3 USB 3.0 (usb30.hpp)
    double m_usb_speed_at = -100;
    int m_usb3_shown = kU3None;        // the chip of the last frame, to start its entrance
    double m_usb3_at = -100;
    bool m_usb_chip_focus = false;     // NS-USBloader: the focus on the chip (MTP: m_mtp_unit -1)
    bool m_usb3_backed = false, m_usb3_written_on = false; // the last change: a copy kept, on or off
    std::string m_usb3_error;
    bool m_reboot_waiting = false;     // "Reboot now" while something installs: when it ends
    MoreScreen m_more = MoreScreen::Tiles;
    MoreScreen m_after_risk = MoreScreen::Tiles; // a screen to open once the warning is accepted
    int m_tile = 0;
    std::vector<std::string> m_place_roots, m_place_names;
    int m_place = 0;
    bool m_files_side = false;       // the focus on the places
    std::string m_folder;
    bool m_folder_root = true;
    std::vector<LocalEntry> m_entries;
    std::vector<char> m_marked;
    int m_file_focus = 0, m_file_first = 0;
    bool m_files_nand = false;       // where files go: R
    double m_places_checked = -100;
    bool m_usb_active = false;       // a list of the computer is being installed
    std::string m_more_error;
    // the file list's tools (1A to 4A of the test of the new tools, more_files.cpp): every file or the
    // games only, marking folders and ranges, a menu of actions on −, a clipboard, the work of a
    // copy, a move or a delete on its own thread, and deleting files once they install well
    struct FilesRow {
        int action;          // FilesAction
        std::string label, right;
        bool enabled;
    };
    enum FilesAction { kFaInstall, kFaView, kFaCopy, kFaCut, kFaPaste, kFaForget, kFaRename, kFaFolder, kFaProps, kFaDelete,
                       kFaInvert, kFaUpdateHere }; // groups 3 and 4: 16A, 15A
    std::vector<int> FilesChosen() const;                 // the marked rows, or the one in focus
    std::vector<std::string> FilesChosenPaths() const;
    std::vector<FilesRow> FilesMenuRows();
    void DrawFilesMenu(NVGcontext* vg);
    void UpdateFilesMenu(u64 down, u64 held);
    void FilesDo(int action);
    void FilesMarkMove(int from, int to);                // a range marked while Y is held
    void StartFilesWork(int kind, std::vector<std::string> paths, const std::string& to);
    void FollowFilesWork();
    bool FilesWorkBusy() const { return m_fwork != nullptr; }
    void ReopenFolder(const std::string& focus_name = {});
    void LongPress(float x, float y);
    // the texts and choices of the questions of the new tools (more_files.cpp and the others)
    struct ToolLine {
        std::string text, right;
        bool warn = false;
    };
    struct ToolDialog {
        std::string title, body, note, primary, error, cancel;
        std::vector<ToolLine> lines;
        bool can = true, single = false;
        bool bar = false, running = false;
        float frac = 0;
        std::string bar_text;
    };
    bool ToolDialogText(ToolDialog& d);       // false: nothing to show (the question closes)
    bool ToolDialogInput(u64 down, u64 held); // true: the question took the input
    void ConfirmToolDialog();
    bool m_files_all = false;          // every file, not only the games
    bool m_files_menu = false;
    int m_files_menu_focus = 0;
    bool m_files_after = false;        // delete the files once they install well (off each time it opens)
    int m_mark_anchor = -1;            // Y held: where the range began, and what it sets
    char m_mark_value = 1;
    std::vector<std::string> m_clip;   // copied or cut, to paste
    bool m_clip_move = false;
    std::string m_clip_from;
    unsigned long long m_clip_bytes = 0;
    std::unique_ptr<fileops::Progress> m_fwork;
    std::thread m_fwork_thread;
    std::optional<net::Awake> m_fwork_awake; // the console awake while the files are copied or deleted
    std::optional<memwatch::Task> m_fwork_memory; // and the most memory it took, to memory.log
    int m_fwork_kind = 0;              // 0 delete, 1 copy, 2 move
    std::string m_fwork_to, m_fwork_place;
    bool m_fwork_split = false;
    double m_fwork_at = 0;
    double m_touch_at = 0;             // when the finger came down, for a long press (m_long_fired is shared with the covers)
    void OpenFilesMenu();
    std::vector<fileops::GameFile> m_files_found; // the games under what is chosen, read when the menu opens
    fileops::Count m_files_count;                  // what is chosen holds, read then too
    ToolDialog m_tool;                             // a question of the new tools, prepared when it opens
    // NXDock updating itself (5A, more_update.cpp)
    void FollowSelfUpdate();
    void AskSelfUpdate();
    bool UpdaterDialogText(ToolDialog& d);
    bool UpdaterDialogInput(u64 down);
    void ConfirmUpdater();
    std::unique_ptr<Updater> m_updater;
    bool m_update_silent = false;   // the check at start: only a notice when a newer one is out
    bool m_update_has_old = false;  // NXDock.nro.old is there, to go back to
    double m_update_old_at = -100, m_update_done_at = -100;
    bool m_update_started = false;
    // what is missing for the games on the console (6A) and the details of a content (7A), more_console.cpp
    struct Missing {
        unsigned update = 0;     // a newer update than the one installed, 0 none
        bool update_lib = false; // the library has it (or one newer than what is installed)
        int dlc = 0, dlc_known = 0, dlc_lib = 0; // DLC not installed, all known, the missing ones the library has
        bool Any() const { return update || dlc; }
    };
    const Missing& MissingOf(unsigned long long app);
    void FollowMissing(const Space::View& v);
    Space::View ConsoleView(const Space::View& v); // only those missing something, when the filter is on
    Space::View ConsoleViewOf(const Space::View& apps); // the same, from what ConsoleApps gave
    void OpenContentDetails(const InstalledApp& a, const InstalledApp::Content& c);
    void ConsoleTicketBack();
    void ConsoleVersionReset();
    std::unique_ptr<VersionsList> m_versions;
    std::map<unsigned long long, Missing> m_missing;
    std::string m_missing_key;    // what the missing were worked out from
    bool m_console_missing = false; // the filter: only the games missing something
    // more folders over MTP (8A, more.cpp): the one in focus, and a switch turned
    int m_mtp_unit = 0;
    void ToggleMtpUnit(int unit);
    // the vault of saves (6A, more_vault.cpp)
    void OpenVault();
    // the saves of the kind and user on screen, from those read since the screen opened (#7): ZL
    // and ZR answer at once; the list read is forgotten after a copy, a restore or a delete
    void LoadVaultSaves();
    void SetVaultKind(int kind);
    std::map<int, std::vector<Vault::Save>> m_vault_cache;
    // the games marked with Y, for Copy marked of + (#7); one per row of m_vault_saves
    std::vector<char> m_vault_marks;
    int VaultMarked() const;
    std::vector<LibrarySave> VaultCopies();
    // the games installed without a save of this kind but with a copy, after those with one (2A of 01/12)
    void AddSavesWithoutSave();
    bool m_vault_listed_seen = false;
    void FollowVault();
    void DrawVault(NVGcontext* vg);
    void UpdateVault(u64 down, u64 held);
    std::unique_ptr<Vault> m_vault;
    std::vector<Vault::User> m_vault_users;
    std::vector<Vault::Save> m_vault_saves;
    int m_vault_user = 0, m_vault_focus = 0, m_vault_copy = 0, m_vault_side = 0, m_vault_finished = 0;
    // more of the saves (9A): the kind, the copies of the SD card, the menu of −, the automatic copies
    struct VaultRow {
        bool sd = false;
        LibrarySave lib;
        Vault::SdCopy copy;
        long long When() const { return sd ? copy.when : lib.when; }
    };
    std::vector<VaultRow> VaultRows();
    // the copies on the SD card of the save in focus, read again when the save, the kind or the
    // vault's last work changes, or every 2 seconds; not a listing of the card on every frame
    std::vector<Vault::SdCopy> m_sd_copies;
    unsigned long long m_sd_copies_app = ~0ull;
    int m_sd_copies_kind = -1, m_sd_copies_done = -1;
    double m_sd_copies_at = -100;
    const std::vector<Vault::SdCopy>& SdCopiesInFocus(unsigned long long app_id);
    void DrawVaultMenu(NVGcontext* vg);
    void VaultMenuDo(int row);
    void ConfirmSaveDelete();
    void FollowSaveAuto();
    int m_vault_kind = 0;
    bool m_vault_menu = false;
    int m_vault_menu_focus = 0;
    // #7: copies marked with Y on the right, by their key (the zip on the SD card, or the id in the
    // library); the ones being deleted fade out while the vault works
    std::set<std::string> m_vault_copy_marks, m_vault_leaving;
    std::vector<std::string> m_vault_dc_keys; // asked about in the question
    double m_vault_leave_at = 0;
    static std::string VaultRowKey(const VaultRow& r) { return r.sd ? r.copy.path : r.lib.id; }
    int VaultMenuRows(); // 3 with a copy in focus: Delete this copy (or the marked ones)
    void ConfirmCopiesDelete();
    bool m_save_auto_started = false, m_vault_auto_running = false;
    long long m_save_auto_before = 0; // when they were made before this time, for one cut by closing
    // space and dumps (8A, more_space.cpp)
    unsigned long long QueueNeedsOnSd();
    void OpenSpace();
    bool m_space_dumps = false; // Space shows the dumps only (their own tile of More)
    void OpenPicker(int kind); // 0 archive (several), 1 move, 2 dump
    void OpenPlanner();
    void FollowSpace();
    void DrawSpace(NVGcontext* vg);
    void DrawPicker(NVGcontext* vg, const Space::View& v);
    void UpdateSpace(u64 down, u64 held);
    void SpaceDialogText(std::string& title, std::string& body, std::string& primary);
    void ConfirmSpaceDialog();
    std::unique_ptr<Space> m_space;
    // What the screens of the console and of Compress games read while they are drawn or answer
    // the buttons: copied once for each part of a frame (touch, buttons, drawing), not once in
    // every function that reads them. A copy of the whole list is many small blocks of memory, and
    // the console screen made 6 to 10 of them a frame. A copy keeps until the next part, so a
    // reference to one is good until the function returns; after a change made in the same part
    // (a task started, a filter turned on) the list read is the one of before until the next part.
    void FreshViews() { m_views_part++; }
    const Space::View& SpaceNow();         // Space::Snapshot()
    const Space::View& ConsoleAllNow();    // ConsoleApps() of it: without the shortcuts of homebrew, unless shown
    const Space::View& ConsoleNow();       // ConsoleViewOf() of that: the filters and the order
    const Compressor::View& CompressNow(); // Compressor::Snapshot()
    unsigned m_views_part = 1, m_space_part = 0, m_console_all_part = 0, m_console_part = 0, m_compress_part = 0;
    Space::View m_space_now, m_console_all_now, m_console_now;
    Compressor::View m_compress_now;
    // the check of the SD card (phase 17), a screen of Space and dumps (m_space_mode 2)
    void OpenSdCheck();
    void DrawSdCheck(NVGcontext* vg);
    void UpdateSdCheck(u64 down, u64 held);
    std::unique_ptr<SdChecker> m_sdcheck;
    int m_sd_choice = 0;
    bool m_sd_seen_done = true;
    double m_sd_opened = 0, m_sd_result_at = -100;
    long long m_sdc_free = -1, m_sdc_total = -1;
    // compress games, experimental (phase 24), a screen of Space and dumps (m_space_mode 3)
    // Long lists: left and right jump to the previous or next first letter; the letter shows big
    // for a moment.
    int ListJump(const std::vector<std::string>& names, int focus, int dir);
    void DrawListLetter(NVGcontext* vg, float cx, float cy);
    std::string m_list_letter;
    double m_list_letter_at = -100;
    void OpenCompress();
    void LeaveCompress(); // as B does on Compress games
    std::vector<int> CompressRows(const Space::View& v) const;
    void DrawCompress(NVGcontext* vg);
    void UpdateCompress(u64 down, u64 held);
    // From the menu of + of a game In the console (14/11): the screen of Compress games with that
    // game in focus and its question open; B goes back to In the console.
    bool CanCompress(const InstalledApp& a) const;
    void CompressFromConsole(unsigned long long app);
    unsigned long long m_compress_ask = 0; // the game whose question opens once it is checked
    bool m_compress_return = false;        // B goes back to In the console
    bool m_compress_to_tiles = false;      // opened from its tile of More: B goes back to the tiles
    MoreScreen m_compress_back_more = MoreScreen::Tiles;
    void FollowCompress(const Compressor::View& c);
    void CompressDialogText(std::string& title, std::string& body, std::string& note, std::string& primary, std::string& warn);
    void ConfirmCompressDialog();
    // X, only this game: the game at work stops, its changes undone, and the queue goes on (#21)
    bool CompressCanSkip() const;
    void CompressSkipGame();
    std::unique_ptr<Compressor> m_compress;
    Sigpatches m_sigpatches;
    bool m_prodkeys = false; // prod.keys on the SD card, for Compress games
    double m_compress_opened = 0;
    // the free space when Compress games opened, to show what it has gained (#20)
    long long m_compress_nand_start = -1, m_compress_sd_start = -1;
    int m_compress_focus = 0, m_compress_finished = 0;
    unsigned long long m_compress_app = 0; // the game in focus: kept when the order changes
    bool m_compress_all = false;     // the list shows every game, or only those that can be compressed
    bool m_compress_started = false; // the check of every game began
    bool m_compress_told = false;    // the notice of an update not merged was shown (once)
    std::vector<int> CompressVisible(const Space::View& v, const Compressor::View& c) const;
    std::vector<CompressedGame> m_compressed_marks;
    // what every game compressed until now saves, added up for each read of the console (the count
    // of its tasks), and from which figure, and when, it counts up
    int m_compress_summed = -1;
    unsigned long long m_compress_saved = 0, m_compress_saved_from = 0;
    double m_compress_saved_at = 0;
    // Several at once (15/11, 1A-4A): the games marked, those waiting their turn, and what this
    // round of the queue did, for the card while it works and the summary when it ends.
    std::set<unsigned long long> m_compress_picked;
    std::vector<unsigned long long> m_compress_queue; // waiting, in order (not the one at work)
    struct CompressRound {
        std::vector<std::pair<unsigned long long, unsigned long long>> done; // game, saved
        std::vector<std::pair<unsigned long long, std::string>> failed;     // game, error (packed)
        int total = 0;          // the games of the round, those done and those to come
        double started = 0;     // when it began
        double game_at = 0;     // when the game at work began
        bool stopped = false;   // X: the rest of the queue is dropped
        unsigned long long skipped = 0; // X, only this game: the game stopped while the queue goes on (#21)
        bool log_new = true;    // its first game empties compress.log, the others add to it
        std::vector<unsigned long long> order; // the games as they ended, done or failed (the summary)
    };
    CompressRound m_compress_round;
    // what the summary shows once the round ends (3A)
    CompressRound m_compress_summary;
    double m_compress_summary_at = -100, m_compress_card_at = -100;
    bool m_compress_summary_pending = false; // shown once no other question is open
    // the speed, from what was read over the last seconds of the same step
    std::vector<std::pair<double, unsigned long long>> m_compress_samples;
    int m_compress_sample_step = -1;
    double m_compress_speed = 0;  // bytes a second, 0 while not known
    float m_compress_frac = 0;    // how far the piece at work is, all its steps together
    bool m_compress_measuring = false; // the piece at work began with a step of measuring
    int m_compress_piece = -1;
    static bool CompressCanQueue(const GameEstimate& e);
    bool CompressMarkable(const Compressor::View& c, unsigned long long app) const;
    std::vector<unsigned long long> CompressMarkableApps();
    void CompressEnqueue(const std::vector<unsigned long long>& apps);
    void AskCompress(const std::vector<unsigned long long>& apps);
    void FollowCompressQueue();
    void FollowCompressSpeed(const Compressor::View& c);
    void CompressStartNext();
    void DrawCompressCard(NVGcontext* vg, const Space::View& v, const Compressor::View& c, float lx, float lw);
    void DrawCompressDone(NVGcontext* vg);
    void UpdateCompressDone(u64 down);
    int CompressImage(unsigned long long app);
    std::string CompressName(const Space::View& v, unsigned long long app) const;
    bool m_marks_read = false;
    int m_space_focus = 0, m_space_mode = 0, m_pick_kind = 0, m_pick_focus = 0, m_pick_first = 0, m_space_finished = 0;
    std::vector<std::pair<int, int>> m_pick_rows; // the game, and its content (dump) or -1
    std::vector<char> m_pick_marks;
    void SortPickRows(const Space::View& v); // by name, the focus kept on its row, as names arrive
    std::string m_plan_head;
    // where a dump goes (11A of 01/12): 0 the library, 1 the SD card, 2.. a USB disk; NSZ only to the library
    struct DumpDest {
        std::string label, folder;
        unsigned long long free = 0;
        bool fat32 = false, library = false;
    };
    std::vector<DumpDest> DumpDests();
    Space::DumpTo DumpTarget();
    int m_dump_dest = 0;
    bool m_dump_nsz = false;
    // how the dumps are named (app_dump_name.cpp): what is asked to dump, the window to choose the
    // name, and the question it goes back to
    bool DumpAsked() const; // the question of a dump is open
    bool DumpNamed() const; // and it takes the name chosen
    void ReadDumpOf();
    void ReadDumpText();
    std::string DumpFileName() const;
    std::string DumpNameExample() const;
    void OpenDumpNames();
    void CloseDumpNames();
    void ConfirmDumpNames();
    DumpNameOf m_dump_of;
    ContentPlace m_dump_where = ContentPlace::Sd;
    bool m_dump_text_read = false;
    // shops of the kind of Tinfoil and Ownfoil (9A, more_shop.cpp)
    bool EditShop(ShopConfig& shop, bool fresh);
    void FollowShop();
    void LeaveShop();
    // the Shops tab: the list of shops, or the games of the one open with a pill for each above
    void EnterShopsTab();
    void LeaveShopsTab();
    void OpenShopAt(int index);
    void DrawShopChips(NVGcontext* vg);
    bool GridTab() const { return m_tab == Tab::Library || m_tab == Tab::Shops; }
    std::vector<Game> m_shop_cache; // the games of the shop open, kept while another tab is shown
    int m_shop_cached = -1;
    std::vector<Game> m_library_games; // the games of the library, while m_games holds a shop
    void DrawShops(NVGcontext* vg);
    void UpdateShops(u64 down, u64 held);
    std::vector<ShopConfig> m_shops;
    std::unique_ptr<ShopLoader> m_shop_loader;
    int m_shop_focus = 0, m_shop_opening = -1;
    bool m_shop_active = false;   // the library shows a shop
    std::string m_shop_name, m_shop_key, m_shop_url;
    std::string m_shop_loaded_url; // the address its list came from, kept with m_shop_cache
    // the shops of the network when one is added, and the address away from home (7A of 01/12)
    void OpenShopFind();
    void AddShopFound(int entry); // -1 or past the found: typed
    std::unique_ptr<ShopFinder> m_shop_finder;
    bool m_shop_away_tried = false;
    // cheats and mods (10A, more_mods.cpp)
    void OpenMods();
    void OpenModsGame(unsigned long long app_id, const std::string& name, unsigned version); // version: the one installed
    void DrawMods(NVGcontext* vg);
    void UpdateMods(u64 down, u64 held);
    struct Cheats {
        ~Cheats();
        std::thread thread;
        std::mutex mutex;
        bool done = false, found = false;
        bool fresh = false; // arrived, not yet read by the screen
        bool offline = false; // the library did not answer, or not to this: not the same as no cheats
        std::atomic<bool> cancel{false}; // another game opened: the request of this one stops
        std::vector<std::string> names;
        std::string build, text;
    };
    Cheats m_cheats;
    // how many cheats each game installed has, asked for all at once when the list opens (3A of 27/12)
    struct CheatsList {
        ~CheatsList();
        std::thread thread;
        std::mutex mutex;
        std::atomic<bool> cancel{false};
        bool fresh = false;   // answered, not yet taken by the screen
        bool offline = false; // the library did not answer
        CheatsOfGames games;
    };
    CheatsList m_cheats_list;
    CheatsOfGames m_cheats_of; // what the list shows
    bool m_cheats_asked = false, m_cheats_offline = false;
    void AskCheatsList(const Space::View& v);
    void FollowCheatsList(const Space::View& v);
    // the games of the list, those with cheats first: places in v.apps
    std::vector<int> ModsRows(const Space::View& v) const;
    std::vector<ModPackage> m_mods;
    // each cheat with its switch (4A of 01/12)
    void FollowCheats();
    bool SetCheats(const std::vector<bool>& on);
    void AfterModsChanged();
    std::vector<std::string> m_cheat_names;
    std::vector<bool> m_cheat_on;
    int m_cheat_focus = 0;
    unsigned long long m_mods_app = 0;
    std::string m_mods_name;
    // which games have a cheats folder, looked at once per list opened, not on every frame
    std::map<unsigned long long, bool> m_mods_has_cheats;
    // the screen off while installing (11A, screen_off.cpp)
    void AskScreenOff();
    // the shortcut on the HOME menu (Settings): asked first, then made, updated or taken away
    void AskHomeShortcut(bool remove);
    void DoHomeShortcut(bool remove);
    void ScreenOn();
    bool FollowScreenOff(u64& down, bool new_touch);
    void DrawScreenOff(NVGcontext* vg);
    // The screen off can show nothing: only black is drawn then, not the whole interface.
    bool ScreenDark() const;
    void DrawDark(NVGcontext* vg);
    double m_screen_off_at = -100; // the countdown started
    // the animation pass: when the dialog, the notice, a list or a screen of More appeared
    double m_dialog_at = -100, m_notice_at = -100, m_more_at = -100, m_list_at = -100;
    ui::Glide m_glide_list, m_glide_side, m_glide_dialog;
    // the lists of the tabs, each with its own: the focus that glides (in the list, in pixels) and
    // the scroll that follows it smoothly
    ui::Glide m_glide_shop_scroll, m_glide_set_focus, m_glide_set_h, m_glide_set_scroll, m_glide_queue_focus;
    ui::Glide m_glide_inst_focus, m_glide_inst_scroll, m_glide_console_focus, m_glide_console_scroll;
    ui::Glide m_glide_prep_focus, m_glide_prep_scroll;
    int m_more_seen = -1; // the screen of More last drawn, to start its entrance
    std::vector<float> m_tile_lift; // how much each tile of More is lifted
    // how the words of each tile of More fit in it, measured once for each text (a language
    // changed, the game card in): the size of the title and of the line under it, and where they go
    struct TileFit {
        const char* title = nullptr;
        std::string sub;
        float title_size = 19, sub_size = 14, title_y = 88, sub_y = 104;
    };
    std::vector<TileFit> m_tile_fit;
    TileFit FitTile(NVGcontext* vg, const char* title, const std::string& sub);
    void DrawTileWords(NVGcontext* vg, float x, float y, const TileFit& fit, const char* title, const char* sub);
    bool m_screen_off = false, m_lbl = false, m_screen_busy_before = false;
    unsigned m_mods_version = 0;
    int m_mods_game = -1, m_mods_pick = 0, m_mods_side = 0, m_mods_focus = 0;
    bool m_mods_from_detail = false; // opened from the page of a game: B goes back there
    bool m_detail_from_console = false; // the page of a game opened from In the console: B goes back there
    // saver mode: dark after a minute without input while installing
    void DrawSaver(NVGcontext* vg);
    double m_last_input = 0;
    bool m_saver_on = false;
    bool m_wake_touch = false;  // the touch that woke the screen does nothing until lifted
    bool m_updates_told = false;
    bool m_dest_touched = false; // the destination was chosen on the page, so "ask each time" does not ask

    void ReadTouch(u64& down);
    // true when the tap landed on something
    bool Tap(float x, float y, u64& down);
    void Update(u64 down, u64 held);
    void Draw(NVGcontext* vg);
    void DrawLibrary(NVGcontext* vg);
    void UpdateLibrary(u64 down, u64 held);
    void DrawDetail(NVGcontext* vg);
    void UpdateDetail(u64 down, u64 held);
    void OpenDetail(int view_index);
    void RebuildView();
    std::string FocusedKey() const;
    // moving fast in a long library (5A): the A-Z bar, the right stick by letter, a big letter
    // while jumping, and the Options menu on − (the order, Update all)
    bool AzBarShown() const;
    void JumpToLetter(int slot, int dir); // dir 0: to `slot`; -1 / 1: the letter before / after
    void DrawAzBar(NVGcontext* vg);
    void DrawJumpLetter(NVGcontext* vg);
    void DrawMenu(NVGcontext* vg);
    void UpdateMenu(u64 down, u64 held);
    void ActivateMenu(int row);
    void AskUpdateAll();
    // Several games installed at once (app_batch.cpp): marked on their covers by A or a tap, by their
    // key, so a filter, a search or a newer list keeps the marks; X asks with what goes and its room.
    bool m_marking = false;
    double m_marking_at = -100, m_mark_last_at = -100;
    std::set<std::string> m_batch_keys;
    std::string m_mark_last;     // the last one marked or unmarked, for its pop
    int m_marked_count = 0;      // of the list on screen, with their size
    unsigned long long m_marked_size = 0;
    unsigned m_marked_epoch = 0; // the list they were counted in
    std::string m_mark_hint;
    struct BatchRow {
        std::string name, what;
        unsigned long long size = 0;
        std::vector<InstallJob> jobs;
    };
    std::vector<BatchRow> m_batch;
    double m_net_rate = 0;       // bytes a second of the last installs over the network, read when a window opens
    void StartMarking();
    void EndMarking();
    void ToggleMark(int view_index);
    void CountMarked();
    std::string MarkedText() const;
    std::vector<InstallJob> MissingJobs(const Game& g);
    void AskBatch();
    void GoBatch();
    void DrawMark(NVGcontext* vg, const Game& g, float x, float y, float s);
    std::string TimeText(unsigned long long bytes) const;
    bool m_menu = false;
    // The menu of actions of + on every other screen (1A, 14/11): the same rows as its buttons, with
    // the button of each at its right (2A); - opens it too.
    enum class ActScreen { None, Detail, ConsoleList, ConsoleGame, Session, History, Queue, Shops, SpacePick, Compress, ConsoleSort, Tickets, Viewer, Arrival, Mods };
    struct ActRow {
        int id = 0;            // what it does (more_actions.cpp)
        std::string label, right;
        bool enabled = true;
        u64 button = 0;        // the button that does the same, shown at its right; 0: none
        bool danger = false;   // it deletes or takes off: in amber
        int icon = 0;
    };
    ActScreen CurrentActScreen();
    // the screen a menu belongs to: the orders of In the console open from its menu (4A)
    static ActScreen ActParent(ActScreen s) { return s == ActScreen::ConsoleSort ? ActScreen::ConsoleList : s; }
    std::vector<ActRow> ActRows(ActScreen screen, std::string& title);
    void OpenActions(ActScreen screen);
    void UpdateActions(u64 down, u64 held);
    void DrawActions(NVGcontext* vg);
    void ActDo(const ActRow& row);
    void ActPress(u64 button);
    bool ConsoleRemoveTakesGame();
    bool m_act = false;
    ActScreen m_act_screen = ActScreen::None;
    int m_act_focus = 0;
    int m_act_first = 0; // the first row shown, when they do not all fit (#18)
    double m_act_at = -100;
    int m_menu_focus = 0;
    double m_menu_at = 0; // when the Options menu opened
    bool m_az_touch = false;
    int m_jump_letter = -1;
    double m_jump_at = -100;
    double m_rstick_at = -100;    // the right stick last moved the library: its click is not the WiFi then
    std::string m_keep_key;      // the game to keep in focus when the view is rebuilt
    bool m_focus_restored = false;
    void FollowLink();
    void CheckSdSpace();
    void Notice(const std::string& text);
    void NoticeOk(const std::string& text); // in green, with a tick: something was done
    void NoticeBusy(const std::string& text);  // with a ring that spins, until another notice: something at work
    void NoticeError(const std::string& text); // in red, with its mark: something could not be done
    void NoticeWarn(const std::string& text);  // in orange, with a "!": done, with something to tell (#10)
    // The report for the library (4A, report.hpp, app_report.cpp): from Settings › Help and the
    // error cards of the queue and of Compress games; sent on a thread of its own while a notice spins.
    bool CanSendReport(); // a library is paired
    void SendReport();
    void FollowReport();
    // its button on an error card, its right edge at `right`; returns where it starts
    float DrawReportButton(NVGcontext* vg, float right, float cy);
    std::thread m_lib_report_thread;
    std::atomic<bool> m_lib_report_ready{false};
    bool m_lib_report_running = false;
    report::Result m_lib_report_result;
    void DrawPairing(NVGcontext* vg, const Link::View& v);
    // Without network: said in large, in place of what needs it (the pairing, the library).
    // `cable`: with the card that uses the USB cable instead (1A of 31/12).
    void DrawNoNetwork(NVGcontext* vg, const char* retry, bool cable);
    // The code to compare and "Remember", the same over the network and over the cable.
    void DrawPairCode(NVGcontext* vg, const Link::View& v, float x, float w, float y);
    void DrawRemember(NVGcontext* vg, const Link::View& v, float x, float w, float y);
    // what A and X do on the pairing screen now, for its hint bar and that of the first steps
    std::array<const char*, 2> PairKeys(const Link::View& v) const;
    // The library over the USB cable (app_cable.cpp): each frame, the port made and let go as it is
    // needed, and what is said when the cable is out and back.
    void FollowCable();
    bool NoNetwork() const;         // and the library is not over the cable
    const char* CableUser() const;  // MTP or NS-USBloader, open now; nullptr when neither is
    bool CableInstalls() const;     // something waits or installs from the library over the cable
    bool CableOut() const;          // the library in use does not answer on it
    void LibraryBack();             // it answers again: what failed meanwhile is asked for
    bool TakeCable();               // the port back from MTP or NS-USBloader; false while something arrives
    void ChooseCable();
    void LeaveCable();              // back to the network
    bool CableAsks(MoreScreen screen); // before MTP or NS-USBloader: true when it is not opened now
    void DrawCableCard(NVGcontext* vg, float y);
    // the library put down: B in the Library, or NXDock opened without connecting (app_off.cpp)
    bool LibraryDown() { return m_link.CurrentState() == Link::State::Off; }
    bool LinkOff(Link::State state) const;
    void PutDownLibrary(bool cable);
    void UpdateOff(u64 down, const Link::View& v);
    void DrawOff(NVGcontext* vg, const Link::View& v);
    double m_off_at = -100;     // since when its screen is there
    double m_connect_at = -1;   // its button was pressed: connecting
    bool m_off_back = false;    // another library is being chosen from it: B goes back
    bool m_off_cable = false;   // and it was the one of the cable
    void DrawCablePair(NVGcontext* vg, const Link::View& v, float x, float top, float w);
    void DrawCablePill(NVGcontext* vg);
    cable::UsbPort m_cable_port;
    cable::Service m_cable{m_cable_port};
    MoreScreen m_cable_for = MoreScreen::Tiles; // what the question of the cable opens
    bool m_cable_lent = false;                  // it was answered: opened without asking
    bool m_cable_failed = false;                // the port could not be made
    double m_cable_retry_at = 0;
    double m_cable_out_at = -1, m_cable_back_at = -100;
    std::string m_cable_says;                   // the pill, kept while it goes
    bool m_cable_says_ok = false;
    std::string m_cable_code;                   // the code shown, to bring it in
    double m_cable_code_at = 0;
    // Waking the computer of the library (app_wake.cpp): when its card shows, starting it, each
    // frame while it waits, the keys of the card, the card.
    bool WakeForLink(Link::State state) const;
    bool WakeForLibrary();
    void StartWake();
    void StepWake();
    bool UpdateWake(u64 down, bool library);
    void DrawWake(NVGcontext* vg, bool library);
    std::string m_wake_mac;      // the MAC address the app told (Config::wake), empty when none
    double m_wake_at = -1;       // when waking started; -1 when not waking
    double m_wake_retry_at = 0;  // when the library is asked again
    bool m_wake_failed = false;  // the last try ran out of time
    // the dumps (C of the visual test of 13/12): what the library has, by title and version, and
    // the titles whose only ticket is personal; both made when the list of dumps opens
    std::set<std::pair<u64, u32>> m_lib_have;
    std::set<u64> m_personal_titles;
    void UpdatePairing(u64 down, u64 held, const Link::View& v);
    void ActivatePairRow(int row, const Link::View& v);
    void DrawQueue(NVGcontext* vg);
    void UpdateQueue(u64 down, u64 held);
    // The jobs of the queue as the screens see them this frame, read again only when they changed
    // (SeeQueue, twice a frame: before the input and before drawing); QueueRows in the order of
    // the queue screen. They stay the same until the next SeeQueue.
    void SeeQueue();
    void FollowQueueMove(int id); // a job moved (8A of 01/12): the focus goes with it
    int m_queue_carry = 0;        // a waiting job held with the finger and dragged (8A), its id; 0 none
    float m_carry_y = 0;
    double m_queue_moved_at = -100;
    const std::vector<InstallJob>& QueueJobs() const { return m_seen_jobs; }
    const std::vector<InstallJob>& QueueRows() const { return m_seen_rows; }
    std::vector<InstallJob> m_seen_jobs, m_seen_rows;
    unsigned m_seen_rev = ~0u;
    // The marked files of the page of a game go to the queue; to the internal memory, only after
    // the question (1A).
    void EnqueuePicked();
    void AddJobs(std::vector<InstallJob> jobs);
    // an official update over a game compressed by NXDock or optimized (update_over_game.hpp)
    struct UpdateCheck {
        UpdateOver over = UpdateOver::Fine;
        BaseGame base;
        u64 app = 0;
    };
    std::vector<UpdateCheck> UpdatesThatStop(const std::vector<InstallJob>& jobs) const;
    // A game in `jobs` whose DLC on the console ask for a newer version than it gets: the version
    // asked for (0: none), and in `have` the one it will have (#18).
    u32 GameDlcBehind(const InstallJob& j, const std::vector<InstallJob>& jobs, const std::map<u64, InstalledState>& installed,
                      u32* have = nullptr) const;
    // The newest update of game `app` in the library, when it is `needs` or newer (#18).
    const CatalogFile* UpdateInLibrary(u64 app, u32 needs) const;
    // Whether the library has the update of every game the GameDlcNeeds question is about.
    bool GameDlcUpdatesThere() const;
    std::vector<InstallJob> OriginalsFor(const std::vector<InstallJob>& jobs);
    // A job for a file of a game of the library.
    InstallJob JobFor(const Game& g, const CatalogFile& f);
    // The newest update of every installed game that has a newer one in the library.
    std::vector<InstallJob> PendingUpdates();
    // whether a game's newest update can be installed now (as PendingUpdates chooses them)
    bool UpdatePending(const Game& g) const;
    // The repairs a finished check asks for; false when the library lacks a version.
    bool RepairJobs(const InstallQueue::VerifyView& v, std::vector<InstallJob>& out);
    bool RepairJobsFor(const Game& g, const InstallQueue::VerifyView& v, std::vector<InstallJob>& out);
    std::string ContentLabel(const Game& g, const NcmContentMetaKey& key) const;
    // The Installed tab (2A, 3A): what this session installed, and the history.
    void DrawInstalled(NVGcontext* vg);
    void UpdateInstalled(u64 down, u64 held);
    void DrawSession(NVGcontext* vg);
    void DrawConsole(NVGcontext* vg, const Space::View& v);
    void DrawConsolePage(NVGcontext* vg, const Space::View& v);
    void DrawConsoleGrid(NVGcontext* vg, const Space::View& v, bool library);
    void DrawRemoveProgress(NVGcontext* vg, const Space::View& v);
    void DrawHomeProgress(NVGcontext* vg, const Space::View& v);
    // a shortcut of homebrew on the HOME menu, not a game (shortcut_filter.hpp)
    static bool IsShortcut(const InstalledApp& a);
    // what In the console lists: the games, and the shortcuts of homebrew only when asked in +
    Space::View ConsoleApps(const Space::View& v) const;
    void StopRemove();
    void InstalledBadge(NVGcontext* vg, const Game& g, float x, float y, float s);
    // Where it installs, in large: the SD card and the internal memory side by side, each with its
    // free space; `kind` is the touch that chooses one (Dest for a game, FilesDest for the files).
    void DestCards(NVGcontext* vg, float x, float y, float w, float h, bool nand, unsigned long long need, HitKind kind);
    double m_installed_read_at = -100;
    double m_started_at = 0; // when NXDock opened
    // the files of the SD card or a USB disk, read before they are queued (PreflightFiles)
    std::future<std::vector<InstallJob>> m_preflight;
    bool m_preflight_dropped = false;
    void FollowPreflight(); // when the Library last read what is installed
    Tab m_tab_seen = Tab::Library; // the tab of the last frame: the Library reads what is installed again
    void UpdateConsole(u64 down, u64 held);
    void ReadConsole();
    const Game* LibraryGame(unsigned long long app) const;
    std::string ContentLabel(const InstalledApp::Content& c, unsigned long long app) const;
    void DrawHistory(NVGcontext* vg);
    void AskUndo(std::vector<int> jobs);
    // A question over everything, with Cancel in focus first.
    void DrawDialog(NVGcontext* vg);
public:
    // What a dialog shows (app_dialog_text.cpp fills it, DrawDialog draws it): its title, body,
    // rows, note, error, the bar of space and its buttons.
    struct DialogLine {
        std::string text, tag, right;
        NVGcolor color;
        int mark = 0; // 1: fine, 2: a warning (the check before installing)
        bool focus = false; // the row in focus (the versions of a game, 20A)
        int hit = -1;       // a row that answers to touch
        int tick = -1;      // a box to tick before it: 0 off, 1 on (15A of groups 3 and 4)
        bool key_y = false; // Y does the same: its button at the end of the row
    };
private:
    struct DialogContent {
        std::string title, body, note, primary, error;
        std::string warn; // a warning that is not an error: in orange, above the note (#4)
        std::vector<DialogLine> lines;
        int first = 0, total = 0; // a long list shows a few of its rows: from which one, of how many
        bool can = true, bar = false;
        bool bar_sd = false, over = false; // the bar is of the SD card; what goes does not fit there
        bool verify_bar = false, verify_running = false;
        bool tick = false;  // ConsoleRemove: the box of the saves (3A)
        bool tick2 = false; // ConsoleRemove: the box of its mods and its tickets (7A)
        std::string qr, qr_text; // a QR code and what it opens, beside it (5B)
        bool danger = false; // the action deletes: its button in red letters, not filled (2bA)
        std::string cancel_label;
        float verify_frac = 0;
        std::string verify_text;
        u64 size = 0;
    };
    // Not this area's dialog, filled, or nothing to draw (the dialog closed itself).
    enum class Fill { NotMine, Draw, Stop };
    Fill DialogInstallText(DialogContent& dc);
    Fill DialogConsoleText(DialogContent& dc);
    Fill DialogMoreText(DialogContent& dc);
    Fill DialogAppText(DialogContent& dc);
    void DumpNamesText(DialogContent& dc);
    void BatchText(DialogContent& dc);
    void RoomText(DialogContent& dc, unsigned long long sd);
    void UpdateDialog(u64 down, u64 held);
    void ConfirmDialog();
    // A third button some questions have between Cancel and the action (-1 none), and its use.
    int DialogExtra(u64& mask) const;
    void DialogExtraChosen();
    // Applies what a finished job installed, and the speed test to the downloads.
    void FollowQueue();
    void DrawSettings(NVGcontext* vg);
    void DrawSpeedPanel(NVGcontext* vg, float x, float y, float w, float h);
    // what the row in focus does, its value now in a pill of `tone`, and a few lines (S2 A of
    // 14/11); with `qr`, a QR of that address under them (Code and license)
    void DrawSettingHelp(NVGcontext* vg, float x, float y, float w, float h, const char* name, const char* value, NVGcolor tone,
                         const char* help, float alpha, const char* qr = nullptr);
    int m_help_row = -1, m_help_prev = -1; // the row the panel on the right is of, and the one before
    double m_help_at = -100;               // when it changed, for its fade
    // the four styles as cards with a small picture of each, while the row Style is in focus
    void DrawStylePanel(NVGcontext* vg, float x, float y, float w, float h);
    Theme m_style_from{}, m_style_to{};
    double m_style_at = -100;
    float m_style_x = 0, m_style_y = 0;
    void ActivateSetting(int row);
    void DrawTouchFeedback(NVGcontext* vg);

    // Repeats a held direction like the HOME menu does.
    bool Repeat(u64 down, u64 held, u64 mask);
    // for the lists that jump by letter: the d-pad, and the left stick only when it is pushed clearly
    // (past 80 % and along that axis); the right stick and a stick that drifts a little do nothing
    u64 ListDown(u64 down) const;
    u64 ListHeld(u64 held) const;
    // Library grid scrolling.
    void KeepFocusVisible();
    float MaxScroll() const;

    // The list on screen that a finger drags (set while drawing): each row dragged moves its focus
    // by one, as the pad does; taps keep working.
    void ListArea(float x, float y, float w, float h, float pitch) {
        m_list_area = {x, y, w, h, 0};
        m_list_pitch = pitch;
    }
    // A second list beside it (Cheats and mods): a drag that starts on it drags that one instead.
    void ListArea2(float x, float y, float w, float h, float pitch) {
        m_list_area2 = {x, y, w, h, 0};
        m_list_pitch2 = pitch;
    }
    ui::HitRect m_list_area2{};
    float m_list_pitch2 = 0;
    void ListDragStarts();
    ui::HitRect m_list_area{};
    float m_list_pitch = 0;
    bool m_list_drag = false;
    // the long list of the window on screen (set while drawing): its first row shown, its rows
    int m_dialog_first = 0, m_dialog_total = 0, m_drag_first0 = 0;
    int m_drag_steps = 0, m_drag_pending = 0;

    // r: the corner of what is drawn there, which the wave of a finger follows
    void AddHit(float x, float y, float w, float h, HitKind kind, int index = 0, float r = 10) {
        m_hits.push_back({{x, y, w, h, 0, r}, kind, index});
    }
    void AddHints(const std::vector<ui::HitRect>& rects);

    Gfx m_gfx;
    PadState m_pad{};
    Theme m_theme = DarkTheme();
    Tab m_tab = Tab::Library;
    int m_focus = 0;
    int m_filter = 0;
    int m_setting = 0; // row in focus in Settings
    Link m_link;
    Catalog m_catalog;
    Covers m_covers;
    std::vector<Game> m_games;
    std::vector<int> m_view;        // games shown: the filter and the search applied
    // counted again only when the games or what is installed change (RebuildView), not every frame
    int m_filter_counts[5] = {};
    size_t m_pending_updates = 0;
    bool m_letter_present[27] = {}; // the letters the view has, for the A-Z bar
    // the names in small letters and their letter, made once for each list of games (m_games_epoch
    // goes up when m_games is replaced), not at every filter, search or order
    unsigned m_games_epoch = 0, m_keys_epoch = ~0u;
    std::vector<std::string> m_lower_names;
    std::vector<unsigned char> m_letter_slots;
    std::vector<int> m_name_rank; // where each game is in A-Z: the orders compare numbers, not names
    unsigned m_games_version = 0;
    std::string m_loaded_url, m_loaded_key; // the library the catalog and covers come from
    std::string m_loaded_lang;      // the language its names and covers came in (#16)
    std::string m_lang_asked;       // asked again in this language, not come yet
    double m_lang_retry_at = 0;     // after a failure, or names still on their way, asked again from then
    int m_lang_tries = 0;
    std::string m_search;
    // the page of a game
    bool m_detail = false;
    int m_detail_game = -1;
    int m_detail_focus = 0;
    int m_detail_first = 0;          // the first row of its list in sight
    std::vector<char> m_detail_pick;
    // P4 of 01/12: the files picked that the library also has compressed to install as they are
    // (NCZSECT3 of NXPress), each with the one to take instead; empty when there are none
    std::vector<std::pair<int, int>> CompressedSwaps(const Game& g) const;
    void UseCompressed();
    bool m_to_nand = false;
    std::string m_sd_free;
    std::string m_nand_free; // the internal memory free, in the top bar (#20)
    s64 m_sd_free_bytes = -1;
    s64 m_nand_free_bytes = -1, m_nand_total_bytes = -1;
    double m_sd_checked = -100;
    // the free space is read on a thread of its own: on a large FAT32 card it takes tens of ms,
    // which held the frame; what it found is taken by the next frame
    struct SpaceRead {
        s64 sd_free = -1, sd_total = -1, nand_free = -1, nand_total = -1;
    };
    std::thread m_space_thread;
    std::atomic<bool> m_space_ready{false};
    bool m_space_running = false;
    SpaceRead m_space_read;
    std::string m_notice;
    double m_notice_until = 0;
    bool m_notice_ok = false, m_notice_busy = false, m_notice_err = false;
    bool m_notice_warn = false; // done, with something to tell: an orange "!" (#10)
    int m_pair_focus = 0; // row in focus on the pairing screen
    int m_pair_found = 0;      // the apps found the last frame, before the row of the cable
    bool m_pair_moved = false; // the focus was moved there
    std::string m_manual_url; // typed in Settings, until the key is typed too
    SpeedTest m_speed;
    bool m_speed_kept = false;      // the result of the last test went to install.ini
    InstallPrefs m_prefs;
    UiPrefs m_ui;
    Sound m_sound;
    // what is in focus anywhere, to hear a move when it changes
    u64 FocusSignature() const;
    void PlaySounds(u64 down, u64 before);
    float m_settings_scroll = 0;
    bool m_settings_jump = false;        // to a group: its title goes to the top of the list
    void StepSettingGroup(int by);       // ZL and ZR: the group before or after
    void JumpSettingGroup(int group);    // its icon, or ZL and ZR
    ui::Glide m_glide_set_group, m_glide_speed;
    // the battery in the top bar, read every few seconds
    void CheckBattery();
    bool m_psm = false;
    int m_battery = -1;
    bool m_charging = false;
    double m_battery_checked = -100;
    // the WiFi in the top bar (1A): its coverage read every few seconds; a tap or the right stick
    // opens a card with the network, the coverage and the addresses
    // the image of a game's cover; for one the library has none of, its icon on the console
    int CoverOf(const Game& g);
    // a menu of + growing out of its symbol in the bar (call between nvgSave and nvgRestore);
    // its alpha. Then each row coming in after the one before.
    float GrowFromPlus(NVGcontext* vg, double at, float x, float y, float w, float h);
    float RowComesIn(NVGcontext* vg, double at, int row, float alpha);
    // the line that says NXDock is left with the HOME button
    void HomeToLeave(NVGcontext* vg);
    // The Library shows no games and nothing is coming: no network, an error, or an empty
    // library. B leaves NXDock there (#19).
    bool LibraryStuck() const;
    // Leaves NXDock, asking first while something installs.
    void LeaveNxdock();
    void CoverLoading(NVGcontext* vg, float x, float y, float size, const std::string& path);
    void CheckWifi();
    void DrawWifiCard(NVGcontext* vg);
    bool m_nifm = false;
    int m_wifi = -2; // 0..3, -1 without network, -2 not read yet
    bool m_wifi_cable = false;
    std::string m_wifi_ssid;
    u32 m_wifi_ip = 0;
    double m_wifi_checked = -100;
    bool m_wifi_open = false;
    ui::HitRect m_wifi_rect{}, m_wifi_card{};
    // the cover in focus lifts and leans a little (1A); tabs slide in and the page of a game grows
    // out of its cover (1T-A)
    void DrawLiftedCover(NVGcontext* vg, const Game& g, float x, float y, float s);
    void DrawTransitions(NVGcontext* vg);
    int m_lift_focus = -1;
    double m_lift_at = -100;
    float m_lift_dx = 0, m_lift_dy = 0;
    Tab m_shown_tab = Tab::Library;
    double m_tab_at = -100;
    int m_tab_before = -1; // the tab shown before, the light of the top bar slides from it
    float m_tab_dir = 1;
    bool m_shown_detail = false;
    double m_detail_at = -100;
    // when the queue ends (2A): a soft blue glow with a tick, two gentle pulses of HD rumble, a sound
    void FollowFinish();
    void DrawFinish(NVGcontext* vg);
    void InitRumble();
    void SendRumble(bool on, float strength = 1.f);
    bool m_queue_was_busy = false;
    std::vector<int> m_counted_jobs;   // finished jobs already counted in a batch
    int m_batch_done = 0, m_batch_failed = 0;
    int m_batch_warned = 0; // installed with a warning: a file some tool changed (#10)
    u64 m_batch_bytes = 0;
    double m_finish_at = -100;
    HidVibrationDeviceHandle m_vib_handheld[2]{}, m_vib_dual[2]{}, m_vib_full[1]{};
    bool m_vib_ok[3] = {false, false, false};
    int m_rumble_step = -1;            // the pulse playing, -1 none
    double m_rumble_next = 0;
    std::unique_ptr<InstallQueue> m_queue;
    unsigned m_queue_version = 0;
    int m_queue_focus = 0;          // row in focus on the queue screen
    // where each job of the queue was drawn, and how far it still is from its new place: moved with
    // L/R, finished, or scrolled, it slides there (6A of the polish); only the rows drawn are kept
    struct RowSlide {
        float y = 0, off = 0;
        unsigned frame = 0;
    };
    std::map<int, RowSlide> m_queue_slide;
    unsigned m_queue_frame = 0;
    // the Installed tab
    int m_installed_view = 0;       // 0: in the console, 1: this session, 2: the history
    // In the console: every game installed, and the page of one with what it has
    unsigned long long m_console_app = 0; // the game whose page is open (0: the list)
    int m_console_focus = 0, m_console_item = 0;
    std::vector<char> m_console_marks;
    std::vector<InstalledApp::Content> m_console_remove; // what the question takes off
    std::set<unsigned long long> m_console_picked;       // games marked with X, to take off together
    std::set<unsigned long long> m_console_removing;     // games being taken off: dimmed meanwhile
    std::vector<HistoryEntry> m_console_done;             // what goes in the history when it is done
    std::vector<unsigned long long> m_console_done_ids;   // several games: the game of each entry above
    bool m_console_rm_stop = false;                       // Cancel asked: it stops before the next game
    std::string m_console_rm_stop_name;                   // the game it was at then, the last to go
    std::string m_console_done_text;                      // the green notice then
    void AskConsoleRemoveMany(const Space::View& v);
    void AskConsoleRemoveMarked();
    void PickedText(const Space::View& v, char* out, size_t size);
    std::vector<ui::Hint> ConsoleHints();
    unsigned m_console_scanned_for = ~0u;                 // the version of the queue last read for
    // In the console, group 2 (14/11): check and repair a game from its page (1A), play it (2A), the
    // order of the list (4A), the updates and DLC without their game (5C)
    bool m_console_orphans = false;                       // only those without their game
    bool m_console_hidden = false;                        // only those the HOME menu does not show (1A)
    double m_console_check_at = -100;                     // when that check was asked for
    bool m_console_check_focus = false;                   // the check ended with something to repair: Repair in focus
    std::vector<TicketId> m_ticket_delete;                // the tickets the question deletes
    double m_console_list_at = -100;                      // the rows come in again (a new order, a filter)
    int m_console_btn = 0;                                // the page of a game: 1 Play, 2 Repair in focus; 0 a row
    unsigned long long m_console_check = 0;               // the game whose check is on its page
    double m_launch_at = -100;                            // a game asked to open: NXDock closes after a moment
    std::string m_launch_name;
    std::string m_launch_text; // another app opens (22A): what is said meanwhile, without a cover
    void CheckConsoleGame();
    void RepairConsoleGame();
    void PlayConsoleGame(bool asked);
    void InstallConsoleBase();
    bool ConsoleCanPlay(const InstalledApp& a) const;
    bool LibraryBase(unsigned long long app) const; // the library has the game itself
    // why Repair from the library cannot be done (nullptr: it can)
    const char* ConsoleRepairBlock(unsigned long long app);
    void DrawLaunch(NVGcontext* vg);
    // Groups 3 and 4 (14/11, the recommended options of their visual test)
    // 12A: the SD card without room: an orange line under the cards, its button "Use the internal
    // memory" in focus when it appears, for that install only. `screen`: 0 the page of a game, 1 the
    // files, 2 the game card.
    bool NoRoomShown(unsigned long long need, bool nand) const;
    bool NoRoomAppears(int screen, unsigned long long need, bool nand); // true the first frame it shows
    float DrawNoRoom(NVGcontext* vg, float x, float y, float w, unsigned long long need, bool focused, int screen);
    void UseNandOnce(int screen);
    std::string m_noroom_key[3];
    double m_noroom_at[3] = {-100, -100, -100};
    bool m_files_noroom = false; // the files: the focus on that button
    // 13A: what the console has, from the scan of Space, for the explorer and for 15A
    void FollowConsoleHas();
    ConsoleHas m_has;
    bool m_has_ready = false;
    unsigned m_has_for = ~0u;
    double m_has_at = -100, m_has_polled = -100;
    // 14A: the game card, a tile of More while it is in, and its install screen
    void FollowCard();
    void OpenCard();
    void DrawCard(NVGcontext* vg);
    void UpdateCard(u64 down, u64 held);
    void InstallCard();
    void DrawCardTile(NVGcontext* vg, float x, float y, float w, float h);
    std::future<GameCard> m_card_read;
    GameCard m_card;
    bool m_card_in = false, m_card_nand = false;
    unsigned m_card_handle = 0; // of the card read: another one swapped in between two looks is read again
    double m_card_polled = -100, m_card_at = -100;
    std::vector<char> m_card_pick;
    bool m_card_matched = false; // marked as the console has it, once it was read
    int m_card_focus = 0;
    // 15A: the updates and DLC of a folder or a shop for the games installed, all ticked, to the queue
    void UpdateFromFolder(const std::string& folder);
    void UpdateFromShop(int shop);
    void FollowUpdateHere();
    std::vector<InstallJob> m_here_jobs; // every update and DLC found, before it is matched
    bool m_here_waiting = false;         // the scan of the console is not there yet
    std::string m_here_where;
    int m_update_shop = -1;              // the shop being opened to look for updates in
    // 20A: the text viewer of the explorer, read only
    void OpenViewer(const LocalEntry& e);
    // the picture viewer (12A of 01/12, more_image.cpp)
    void OpenImage(const LocalEntry& e);
    void LoadImage();
    void DrawImage(NVGcontext* vg);
    void UpdateImage(u64 down, u64 held);
    std::vector<std::string> m_img_list;
    int m_img_at = 0, m_img_handle = 0, m_img_w = 0, m_img_h = 0, m_img_src_w = 0, m_img_src_h = 0;
    std::vector<unsigned char> m_img_rgba;
    unsigned long long m_img_bytes = 0;
    bool m_img_fit = true, m_img_ready = false, m_img_dirty = false;
    double m_img_shown_at = -100;
    void DrawViewer(NVGcontext* vg);
    void UpdateViewer(u64 down, u64 held);
    TextFile m_text;
    std::string m_text_name, m_text_path;
    std::vector<TextRow> m_text_rows;
    int m_text_cols = 0, m_text_top = 0; // wrapping is kept in m_ui.text_wrap
    // 21A: a game at random, with a short roll of dice over the covers
    void RollRandom();
    void DrawDice(NVGcontext* vg);
    double m_dice_at = -100;
    std::vector<unsigned long long> m_dice_apps; // the covers that pass, the one chosen last
    // 22A: a .nro of the explorer opened after a question; the queue is kept to go on later
    void AskOpenNro(const LocalEntry& e);
    void OpenNro();
    std::string m_nro_path, m_nro_name;
    bool m_keep_queue = false;

    // the tickets of the console, in More › Space (6A)
    struct TicketRow {
        TicketId id;
        unsigned long long title = 0;
        std::string name;    // empty: no name known
        bool orphan = false; // its title is on the console in no way
    };
    std::vector<TicketRow> m_tickets;
    std::vector<char> m_ticket_marks;
    int m_ticket_focus = 0, m_ticket_first = 0;
    bool m_tickets_ok = true;
    void OpenTickets();
    void DrawTickets(NVGcontext* vg);
    void UpdateTickets(u64 down, u64 held);
    void AskDeleteTickets();
    void AskHomeBack();
    // what else of a game goes with it when asked (7A): its mods folder and its tickets
    void ConsoleRemoveExtras(const std::vector<unsigned long long>& apps);
    int m_installed_focus = 0;
    std::vector<HistoryEntry> m_history;
    unsigned m_history_version = ~0u;
    // the cover path of each entry of the history, from the games of the library (7A of the polish)
    std::vector<std::string> m_history_cover;
    unsigned m_history_cover_epoch = ~0u, m_history_cover_version = ~0u;
    void HistoryCovers();
    // Installed: the pill of the view that glides, and the view that comes in from its side
    ui::Glide m_inst_chip_x, m_inst_chip_w;
    int m_inst_view_shown = -1;
    float m_inst_view_dir = 1, m_view_alpha = 1;
    double m_inst_view_at = -100;
    // the question shown over everything, if any
    enum class DialogKind { None, Nand, Undo, ClearHistory, HistoryInfo, UpdateAll, Verify, Push, Share, Where, Risk, PreCheck, MtpNand, VaultRestore, VaultError, SaveCopyAsk, ModsAsk, Versions, Downgrade, WebCancel, Resume, CompressGo, CompressUndo, CompressInfo, CompressDone, CompressStop, SpaceClean, SpaceArchive, SpaceMove, SpaceCard, SpaceDump, ShopRemove, ConsoleRemove, Reinstall, Preflight, DlcNeeds, GameDlcNeeds, QueueCancel, Quit, Forget, ResumeDiscard, HomeAdd, HomeRemove,
                            FilesDelete, FilesWork, FilesProps, SelfUpdate, SelfBack, ContentDetails, SaveDelete, CopiesDelete, ModOver, ModOffBoth,
                            UpdateStops, CompressStopsOriginal, CompressStopsRemove, Play, TicketsDelete, HomeBack, UpdateHere, PlayRandom, OpenNro,
                            Usb3, Usb3Reboot, RemoveStopped, SigpatchInfo, PushRemove, CompressExperimental,
                            GameLanguage, HostsUnblock, CrashReports, Hekate, ShopFind, PushVerifyAll, PushRepair, HideHbl, DumpNames, Batch, CableLend, Leave };
    struct Dialog {
        DialogKind kind = DialogKind::None;
        int focus = 0;                  // 0: Cancel (or Close), 1: the action
        std::vector<InstallJob> jobs;   // Nand: what goes to the internal memory
        std::vector<int> undo;          // Undo: the jobs whose install goes; empty: all
        int entry = -1;                 // HistoryInfo: the row of the history
        int game = -1;                  // Verify: the game checked
        bool single = false;            // only Close (or Cancel): no action
        std::vector<std::string> push;  // Push: the ids of what the web sent, to answer
        std::string from;               // Push: who sent it
        PreCheck check;                 // PreCheck: the firmware, the keys and Atmosphère
        LibrarySave save;               // VaultRestore: the copy to bring back
        std::vector<unsigned long long> ids; // Space*: the games, or the content to dump
        std::string text;               // Space*: a name or a size to show; VaultError: its title
        bool to_nand = false;           // SpaceMove: the way it goes
        unsigned long long size = 0;    // SpaceMove: how much moves
        std::vector<UpdateCheck> checks; // UpdateStops: each job, read from the console once
        bool keep_saves = true;          // ConsoleRemove: the saves are copied first (3A); set from m_ui.save_copy
        bool remove_extra = false;       // ConsoleRemove: its mods and its tickets go too (7A)
        // the boxes to tick, reached with up and down too: the one in focus (0 the first, 1 the
        // second), -1 the buttons; which boxes there are, as last drawn. 2: the name of a dump
        int tick_focus = -1;
        bool has_tick = false, has_tick2 = false;
        int extra_mods = 0;              // ConsoleRemove: the folders of mods found
        int extra_common = 0, extra_personal = 0; // ConsoleRemove: the tickets found
        std::vector<char> marks;         // UpdateHere: the jobs ticked (15A); Batch: the games
        bool report = false;             // VaultError: the error can be sent in a report (4A)
        std::vector<int> langs;          // GameLanguage: -1 (as the console), then the languages of the game
        int region = 0;                  // GameLanguage: 0 as the console, 1.. jpn usa eur aus chn kor twn
        bool personal = false;           // SpaceDump: its only ticket is personal, made for this console
    };
    Dialog m_dump_back; // the question of a dump, under the window of the names
    // "Send to console" and the inventory (only when the user said yes)
    std::unique_ptr<Push> m_push;
    std::vector<PushItem> m_pushed;     // arrived, not asked about yet
    unsigned m_inventory_sent = ~0u;    // the queue version the last inventory was read at
    std::string m_inventory_url;
    void FollowPush();
    // The games the library asks to remove (2bA, app_remove.cpp): asked one by one, never while
    // the queue or Compress games is at work; taken off as In the console does, then answered.
    std::deque<PushItem> m_remove_asks;
    std::string m_remove_scanned; // the ask the console was last read again for
    struct PushRemoving {
        std::string id;
        unsigned long long app = 0;
        int finished = 0; // Space's count of tasks ended when it began
        bool on = false;
    };
    PushRemoving m_push_rm;
    void FollowRemoveAsks();
    void FollowPushRemoving();
    void ConfirmPushRemove();
    bool CompressAtWork() const;
    std::string LibraryName();
    // the saves of a game copied before it goes, as Settings › Saves says (3A); several games
    // whole, as In the console takes them off (false: it could not start)
    std::function<std::string(unsigned long long)> CopySavesFirst();
    bool RemoveWholeGames(const std::vector<unsigned long long>& apps, std::function<std::string(unsigned long long)> before,
                          std::function<void(unsigned long long)> after);
    void FollowQueueAsk(); // a copy of the saves that failed: go on? (18A)
    // the queue told to the library app (22A) and its end to the phone (21A)
    void FollowQueueWeb();
    std::string QueueJson();
    std::unique_ptr<QueueReport> m_report;
    double m_report_at = -100;
    bool m_report_busy = false;
    std::vector<int> m_report_jobs;
    std::vector<QueueCommand> m_web_cancels; // cancels the web asked for, asked about one by one
    // an install cut by the console going off, found when NXDock opens (23A)
    void CheckResume();
    bool m_resume_checked = false;
    std::unique_ptr<ResumeState> m_resume;
    // the versions of a game the library has, to go back to an older one (20A)
    void OpenVersions();
    std::vector<int> VersionRows(const Game& g) const; // its updates, the newest first
    unsigned long long m_mods_after = 0; // after its update ends, Cheats and mods opens for it (19A)
    std::string m_mods_after_name;
    // emuMMC and 90DNS, read once; the warning comes before the first install of a session
    std::unique_ptr<Safety> m_safety;
    forwarder::Status m_home; // where NXDock is and whether its HOME menu shortcut is there
    SystemInfo m_sysinfo;           // the firmware and Atmosphère, for the check before installing
    bool m_risk_ok = false;
    // 5B: no sigpatches found, while its option is on: an orange line on the page of a game, every
    // time, never in the way of installing. The SD card is read once and again when NXDock is back
    // in focus (they may have been put there meanwhile).
    bool SigpatchShown();
    float DrawSigpatchLine(NVGcontext* vg, float x, float y, float w, bool y_info);
    bool SigpatchByY(const Game& g); // Y opens its explanation (and not the check) on this page
    void OpenSigpatchInfo();
    void SigpatchesOff();
    SigpatchCache m_sigcache;
    int m_sig_game = -1;   // the game whose page last showed the line, for its entrance
    double m_sig_at = -100;
    AppletHookCookie m_focus_hook{};
    bool m_focus_hooked = false, m_focus_back = false;
    static void OnFocus(AppletHookType hook, void* param);
    std::string m_update_hint;
    // The study of installers of 01/12 (app_study.cpp): the language a game opens in (1A), the
    // Atmosphère too old for firmware 23 (5A), Nintendo blocked from the warning (6A).
    void ReadGameLocale(unsigned long long app); // its config.ini, read once for the page open
    std::string GameLocaleTag() const;           // "Opens in English", or empty
    void OpenGameLanguage(unsigned long long app, const std::string& name);
    bool WriteGameLocale(unsigned long long app, int language, int region);
    unsigned long long m_locale_app = 0;
    std::string m_locale_lang, m_locale_region;
    bool HostsBlocked(std::string* file = nullptr);
    void BlockNintendo();
    void UnblockNintendo();
    void FollowHostsCheck();
    bool m_hosts_check = false;
    bool AmsTooOldForFw23() const;
    std::string AmsVersionText() const;
    // what the library keeps of this console's games (the language, the cheats on): sent with the
    // inventory when the user said yes, or kept until then (P1, P2)
    void SharePref(unsigned long long app, const std::string& key, const std::string& value);
    bool PrefsShared(); // linked, and the user said yes to sharing what is installed
    void FollowPrefsRestore();
    void RestorePrefs(const std::string& url, const std::string& key, unsigned long long app, unsigned version); // on its thread
    unsigned m_prefs_seen = ~0u;
    std::set<int> m_prefs_done; // the jobs whose game was looked at
    std::vector<std::pair<unsigned long long, unsigned>> m_prefs_todo;
    std::thread m_prefs_thread;
    std::atomic<bool> m_prefs_busy{false};
    // what Settings shows of them, read again every few seconds while it is open
    void ReadStudyFacts();
    double m_study_read_at = -100;
    bool m_hosts_blocked = false, m_hekate_ok = false;
    // the crash reports of Atmosphère (10A)
    struct CrashReport {
        std::string path, name;
        long long when = 0;
        unsigned long long app = 0, bytes = 0;
        bool fatal = false;
    };
    std::vector<CrashReport> ReadCrashReports();
    void OpenCrashReports();
    void DeleteCrashReports();
    std::string CrashCountText() const;
    std::vector<CrashReport> m_crash;
    int m_crash_count = 0;
    // the time from the internet and hekate (12A)
    void SyncTime();
    void FollowTimeSync();
    std::thread m_ntp_thread;
    std::atomic<int> m_ntp_state{0}; // 0 nothing, 1 asking, 2 done, 3 no answer, 4 not allowed
    long long m_ntp_secs = 0;
    std::string m_ntp_result;
    bool RebootToHekate();
public:
    // P3 of 01/12: what another console of the user had (app_study2.cpp)
    struct PrepItem {
        unsigned long long title_id = 0;
        std::string type;
        unsigned version = 0;
    };
    struct PrepConsole {
        std::string id, name;
        long long when = 0;
        std::vector<PrepItem> items;
    };
private:
    struct PrepRow {
        unsigned long long app = 0, bytes = 0;
        std::string name, save_who;
        std::vector<int> files; // of the game in the library: the game, its update, its DLC
        unsigned update = 0;
        int dlc = 0;
        bool save = false;
        long long save_when = 0;
    };
    // what the library asks besides installing and removing: check all, repair, prepare
    std::deque<PushItem> m_study_asks;
    bool FollowStudyAsks();
    // P5: every game checked, one after another, the library told as it goes. One cut by closing
    // NXDock is kept on the microSD card: the library is told, and it goes on with the games left
    void OpenVerifyAll(std::vector<std::string> asks);
    void StartVerifyAll();
    void StopVerifyAll(const std::string& id);
    void PostVerifyAll(const char* stopped = nullptr);
    void KeepVerifyAll();
    void LookForVerifyAll(const std::string& url);
    void NoteVerified(unsigned long long app, const InstallQueue::VerifyView& v);
    void FollowVerifyAll();
    void RepairFromView(unsigned long long app);
    void RepairAsked(unsigned long long app);
    VerifyRound m_vall;
    std::map<unsigned long long, InstallQueue::VerifyView> m_vall_views; // checked since NXDock opened
    bool m_vall_running = false, m_vall_started = false;
    bool m_vall_kept = false;    // m_vall is one cut before, to go on with
    std::string m_vall_looked;   // the library whose cut one was looked for
    unsigned long long m_repair_after = 0;
    bool m_repair_started = false;
    // P3: get this console ready
    void OpenPrepare(const std::string& from);
    std::vector<PrepRow> PrepRows();
    void DrawPrepare(NVGcontext* vg);
    void UpdatePrepare(u64 down, u64 held);
    void FollowPrepareRestore();
    std::thread m_prep_thread;
    std::mutex m_prep_mutex;
    std::vector<PrepConsole> m_prep_consoles;
    std::atomic<bool> m_prep_ready{false};
    std::string m_prep_from;
    int m_prep_src = 0, m_prep_focus = 0;
    std::set<unsigned long long> m_prep_off, m_prep_restore;
    std::set<std::string> m_prep_restored;
    unsigned long long m_prep_restoring = 0;
    // how each restore of a save went: the count of ends of the vault when it started, and the
    // games with a save put back or with one that failed (only then is it said)
    int m_prep_finished = -1;
    std::set<unsigned long long> m_prep_ok, m_prep_bad;
    // P6: the mods of the library. Opening a game in Cheats and mods asks only for their list; each
    // one is downloaded when it is chosen (#17)
    struct LibraryMod {
        unsigned long long app = 0;
        std::string name, path, file; // its name in the library, its address, the zip on the SD card (#15)
        unsigned long long size = 0;
        std::string title, sub; // its name without .zip and the line under it, made once
    };
    void ListLibraryMods(unsigned long long app);
    void FollowLibraryMods();
    // A mod of the library downloaded: at once, or after the one coming down (2A of #13). A copy:
    // the one of the red card is cleared on the way.
    void WantLibraryMod(LibraryMod mod);
    // The row of the mods (after the red card) that is a mod still in the library, or -1.
    int CloudModRow(int row) const;
    // The row of the mods in focus, by what it is (the red card, a package, a mod of the library),
    // and the focus put back on it after the rows changed under it.
    std::string ModsFocusKey() const;
    void ModsRefocus(const std::string& key);
    // A mod of the library coming down or waiting its turn.
    bool ModQueued(const LibraryMod& mod) const;
    // a mod put in place or taken away, on a thread of its own (a mod of GBs held the screen, and
    // the HOME button, for minutes); its end is followed on every frame
    struct ModWork {
        std::thread thread;
        std::atomic<bool> running{false}, done{false};
        bool install = false, ok = false, over = false;
        std::string conflict, name;
        unsigned long long app = 0;
        ModPackage pkg;                // the one put in place or taken away
        ModConflict found;             // install: whose files it would go over (#14)
        std::vector<ModPackage> first; // remove: the ones on top of it, off first (3A of #14)
    };
    ModWork m_mod_work;
    void FollowModWork();
    void StartModWork(const ModPackage& p, bool install, bool over, std::vector<ModPackage> first);
    // #14: the package of the question «Turn on over it» or «Turn both off», and the ones on top
    ModPackage m_mod_ask;
    std::vector<ModPackage> m_mod_ask_first;
    // the mods of the library of the game open that are not on the SD card, a row each (#17); the
    // list is asked on a thread, read after the join, and kept only for the game still open
    std::vector<LibraryMod> m_mods_lib, m_mods_list_new;
    std::thread m_mods_list;
    std::atomic<bool> m_mods_listed{false}, m_mods_list_cancel{false};
    // the game the list on its way is for, and the one wanted: another game opened meanwhile stops
    // that one and is asked when it ends, the screen never waits for it
    unsigned long long m_mods_list_app = 0, m_mods_list_want = 0;
    void StartModsList(unsigned long long app);
    std::thread m_mods_fetch;
    std::atomic<bool> m_mods_fetched{false};
    // asks the download of the mods of the library to stop: it is waited for on the thread of the
    // screen when NXDock closes
    std::atomic<bool> m_mods_cancel{false};
    unsigned long long m_mods_fetch_app = 0;
    std::atomic<bool> m_mods_got{false};
    // #13: how the download goes, seen on the page of the game (1A). The thread writes the bytes
    // and the screen reads them without waiting for it; the zip coming down is set before it starts.
    void StartLibraryMod(const LibraryMod& mod);
    bool ModsDownloading() const { return m_mods_fetch.joinable() && !m_mods_fetched; }
    int ModsCard() const; // on the page of the game: 0 none, 1 downloading or waiting, 2 failed
    void DrawModsCard(NVGcontext* vg, float x, float y, float w, int card, bool focus);
    LibraryMod m_mods_going;
    std::atomic<unsigned long long> m_mods_bytes{0}, m_mods_total{0};
    // the mods chosen while another comes down: one download at a time, the one going on is not
    // cut (2A)
    std::deque<LibraryMod> m_mods_waiting;
    // a zip that could not be downloaded (3A): the thread fills m_mods_fail_new before it ends,
    // read after the join; nothing of it stays on the SD card. A on its card tries that zip again.
    struct ModsFail {
        unsigned long long app = 0, at = 0, total = 0;
        LibraryMod mod;
        long status = 0;
        bool write = false; // the SD card, not the library
    };
    ModsFail m_mods_fail_new, m_mods_fail;
    // the line of the card, made again twice a second; the mods that just arrived come in sliding
    double m_mods_card_at = 0, m_mods_text_at = -1, m_mods_rate = 0, m_mods_new_at = 0;
    unsigned long long m_mods_rate_bytes = 0;
    std::string m_mods_line;
    std::set<std::string> m_mods_new;
    unsigned long long m_self_app = 0; // the program NXDock runs as (its crash reports say NXDock)
    Fill DialogStudyText(DialogContent& dc);
    void DumpDestLines(DialogContent& dc); // where a dump goes, in its question (11A of 01/12)
    bool StudyDialogInput(u64 down, u64 held);
    bool ConfirmStudyDialog(); // true: the question was one of these
    Dialog m_dialog;
    // A dialog of this kind, with nothing left of the one before.
    void OpenDialog(DialogKind kind) {
        m_dialog = Dialog{};
        m_dialog.kind = kind;
    }
    DialogKind m_dialog_drawn = DialogKind::None; // to start its entrance
    double m_time = 0;
    double m_next_repeat = 0;
    double m_held_since = 0;
    u64 m_held_dir = 0;
    u64 m_stick_firm = 0, m_stick_firm_down = 0; // the left stick pushed clearly, this frame and since the last
    bool m_quit = false;
#ifdef NXDOCK_PERF
    u64 m_perf_held = 0; // the buttons the timing script held last frame
#endif

    // Library grid scroll, in pixels: drawn value eases toward the target.
    float m_scroll = 0, m_scroll_target = 0;

    // The new look (11/11, all the recommended options of the visual test)
    // 1A: the cover of the game in focus, made small and soft, behind everything
    void DrawBackdrop(NVGcontext* vg, const Game& g, bool at_once);
    int m_bd_img[3] = {0, 0, 0};         // three images: the one shown, the one fading out, a spare
    bool m_bd_has[3] = {false, false, false};
    unsigned m_bd_color[3] = {0, 0, 0}; // the colour of a cover without a picture
    int m_bd_front = -1, m_bd_back = -1;
    std::string m_bd_key, m_bd_want;     // the cover shown, and the one asked for
    double m_bd_want_at = -100, m_bd_at = -100;
    // 2A / 2B: the game in focus, in a band under the covers or in a panel on the right
    void DrawFocusBand(NVGcontext* vg, const Game& g, bool pill);
    void DrawFocusPanel(NVGcontext* vg, const Game& g, bool pill);
    void FocusPills(NVGcontext* vg, const Game& g, float x, float y, float right, bool wrap);
    // 3A: the queue at work, as a floating pill (nothing when the queue is empty)
    bool QueueAtWork() const;
    void DrawQueuePill(NVGcontext* vg, float x, float y, float w);
    double m_pill_at = -100;
    bool m_pill_shown = false;
    // 4A: the opening (the icon assembles itself, then the covers come in)
    void DrawBoot(NVGcontext* vg);
    double m_boot_at = -100;
    // 9A: the covers come in as a wave when the filter changes; the filter pill glides
    double m_wave_at = -100;
    ui::Glide m_chip_x, m_chip_w;
    // 10A: the last game installed falls into the dock
    std::string m_finish_cover, m_finish_key, m_finish_name;
    // 14A: the shape of the library while it is read the first time
    void DrawSkeleton(NVGcontext* vg, const char* line, float frac, bool known);
    // rows of a list being read (the console), as the skeleton of the Library, with `line` under them
    void DrawSkeletonRows(NVGcontext* vg, float top, float pitch, int rows, const char* line);
    // the short notice above the hint bar (Notice), in the tabs and in the wizard alike
    void DrawNotice(NVGcontext* vg);
    // 15A: what a finger presses sinks and a wave comes out of the finger
    ui::HitRect m_press_rect{};
    HitKind m_press_kind = HitKind::Button;
    int m_press_cover = -1;          // the cover pressed, in the view
    bool m_press_live = false;       // still under the finger and not dragged
    double m_press_at = -100, m_release_at = -100;
    // 16A: the grid goes on after the finger with its speed, and gives a little at its ends
    float m_fling_v = 0, m_drag_v = 0, m_touch_y_prev = 0, m_touch_x_prev = 0, m_drag_vx = 0;
    double m_touch_t_prev = 0, m_scroll_seen_at = -100;
    bool m_fling_end_told = false;
    float m_list_fling = 0, m_list_fling_d = 0, m_list_fling_pitch = 0;
    // 17A: a very short vibration when a touch does something
    void TouchTick();
    double m_tick_off_at = -1;
    // 18A: a cover held opens its quick menu
    std::vector<int> QuickRows() const; // 0 install to the SD card, 1 its page, 2 check, 3 cheats and mods, 4 mark several
    void OpenQuick(int view_index);
    void UpdateQuick(u64 down, u64 held);
    void ActivateQuick(int row);
    void DrawQuick(NVGcontext* vg);
    int m_quick = -1, m_quick_focus = 0;
    // the game of the quick menu: m_quick is its place in the view, which changes when the view is
    // made again (an install ends, the catalog comes); found again by this key
    std::string m_quick_key;
    double m_quick_at = -100;
    bool m_long_fired = false;
    // 19A: a cover tapped once shows a bubble that opens it
    bool m_touch_focus = false;
    double m_touch_focus_at = -100;
    // 20A: sliding sideways changes the tab (or goes back from a page)
    bool InSubScreen() const;
    bool m_swipe = false;
    float m_swipe_dx = 0, m_swipe_back = 0, m_tab_from = 0, m_tab_from_next = 0;
    double m_swipe_back_at = -100;
    // 21A: pulling the library down reads it again
    bool m_refreshing = false;
    double m_refresh_at = -100;
    s64 m_sd_total_bytes = -1;

    // Touch state.
    std::vector<Hit> m_hits;
    bool m_touching = false;
    bool m_dragging = false;
    float m_touch_x0 = 0, m_touch_y0 = 0, m_touch_x = 0, m_touch_y = 0;
    float m_drag_scroll0 = 0;
    std::vector<ui::HitRect> m_hint_rects;
};

} // namespace nxdock
