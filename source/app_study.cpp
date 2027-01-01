// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The study of installers of 01/12 (all the recommended options of its visual test): the language
// a game opens in (1A), the Atmosphère too old for firmware 23 (5A) and the servers of Nintendo
// blocked from the warning before installing (6A). What is written for Atmosphère is worked out in
// atmos.cpp and written with sdfile.
#include "app_shared.hpp"

#include "atmos.hpp"
#include "dump_name.hpp"
#include "errors.hpp"
#include "log.hpp"
#include "sdfile.hpp"
#include "http.hpp"

#include <yyjson.h>

#include "draw.hpp"
#include "i18n.hpp"
#include "i18n_more.hpp"
#include "i18n_tools.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <ctime>
#include <cstring>
#include <cstdlib>
#include <map>
#include <set>
#include <dirent.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <unistd.h>

// libnx opens time:u unless told otherwise; setting the clock needs time:s for a moment
extern "C" TimeServiceType __nx_time_service_type;

namespace nxdock {

using namespace appui;

namespace {

constexpr const char* kSection = "override_config";
constexpr const char* kHostsDir = "sdmc:/atmosphere/hosts";
const char* const kRegions[] = {"", "jpn", "usa", "eur", "aus", "chn", "kor", "twn"};
constexpr int kRegionCount = 8;

std::string ConfigIni(unsigned long long app) {
    return ContentsDir(app) + "/config.ini";
}

const char* RegionName(int r) {
    const Tools& tt = TrT();
    const char* names[] = {tt.lg_r_console, tt.lg_r_jpn, tt.lg_r_usa, tt.lg_r_eur, tt.lg_r_aus, tt.lg_r_chn, tt.lg_r_kor, tt.lg_r_twn};
    return names[std::clamp(r, 0, kRegionCount - 1)];
}

int RegionIndex(const std::string& code) {
    for (int i = 1; i < kRegionCount; i++) {
        if (code.size() == 3 && std::equal(code.begin(), code.end(), kRegions[i], [](char a, char b) { return std::tolower((unsigned char)a) == b; })) {
            return i;
        }
    }
    return 0;
}

// The bits of the languages a game has, from its control data (0: not known).
unsigned SupportedLanguages(unsigned long long app) {
    unsigned flags = 0;
    if (R_FAILED(nsInitialize())) return 0;
    auto control = std::make_unique<NsApplicationControlData>();
    u64 size = 0;
    for (const auto source : {NsApplicationControlSource_CacheOnly, NsApplicationControlSource_Storage}) {
        if (R_SUCCEEDED(nsGetApplicationControlData(source, app, control.get(), sizeof(*control), &size)) && size >= sizeof(control->nacp)) {
            flags = control->nacp.supported_language_flag;
            break;
        }
    }
    nsExit();
    return flags;
}

// The hosts file this console reads, and the one NXDock writes.
atmos::HostsFiles HostsNow(bool emummc) {
    std::string ini;
    const int id = sdfile::Read("sdmc:/emuMMC/emummc.ini", ini) ? atmos::EmummcId(ini) : -1;
    return atmos::PickHosts(kHostsDir, emummc, id, sdfile::Exists);
}

// sfdnsres 65000: Atmosphère reads its hosts file again, so a block works without a reboot.
bool ReloadHosts() {
    Service srv;
    if (R_FAILED(smGetService(&srv, "sfdnsres"))) return false;
    const Result rc = serviceDispatch(&srv, 65000);
    serviceClose(&srv);
    return R_SUCCEEDED(rc);
}

} // namespace

// ---- 1A: the language a game opens in ----

void App::ReadGameLocale(unsigned long long app) {
    if (m_locale_app == app) return;
    m_locale_app = app;
    std::string ini;
    sdfile::Read(ConfigIni(app), ini);
    m_locale_lang = atmos::IniGet(ini, kSection, "override_language");
    m_locale_region = atmos::IniGet(ini, kSection, "override_region");
}

std::string App::GameLocaleTag() const {
    const atmos::Language* l = atmos::LanguageByCode(m_locale_lang);
    if (!l) return {};
    char text[160];
    std::snprintf(text, sizeof(text), TrT().lg_tag_fmt, l->name);
    return text;
}

void App::OpenGameLanguage(unsigned long long app, const std::string& name) {
    ReadGameLocale(app);
    OpenDialog(DialogKind::GameLanguage);
    m_dialog.ids = {app};
    m_dialog.text = name;
    m_dialog.focus = 1;
    m_dialog.langs = {-1};
    for (const int i : atmos::GameLanguages(SupportedLanguages(app))) m_dialog.langs.push_back(i);
    // the focus on the one in use
    m_dialog.entry = 0;
    const atmos::Language* now = atmos::LanguageByCode(m_locale_lang);
    for (int r = 0; r < int(m_dialog.langs.size()); r++) {
        if (now && m_dialog.langs[size_t(r)] == now->index) m_dialog.entry = r;
    }
    m_dialog.region = RegionIndex(m_locale_region);
}

bool App::WriteGameLocale(unsigned long long app, int language, int region) {
    const std::string path = ConfigIni(app);
    std::string ini;
    const bool had = sdfile::Read(path, ini);
    if (!had && sdfile::Exists(path)) return false;
    const atmos::Language* l = nullptr;
    for (const auto& x : atmos::Languages()) {
        if (x.index == language) l = &x;
    }
    std::string next = l ? atmos::IniSet(ini, kSection, "override_language", l->code) : atmos::IniRemove(ini, kSection, "override_language");
    next = region > 0 ? atmos::IniSet(next, kSection, "override_region", kRegions[region]) : atmos::IniRemove(next, kSection, "override_region");
    bool ok;
    if (atmos::IniEmpty(next)) ok = !had || sdfile::Remove(path); // nothing of ours, nothing else: the file goes
    else ok = sdfile::Write(path, next, false);
    if (ok) {
        m_locale_app = 0; // read again
        log_write("[NXDock] %016llX opens in %s, region %s\n", app, l ? l->code : "(console)", region > 0 ? kRegions[region] : "(console)");
        SharePref(app, "language", l ? l->code : "");
        SharePref(app, "region", region > 0 ? kRegions[region] : "");
    }
    return ok;
}

// ---- 6A: the servers of Nintendo blocked ----

bool App::HostsBlocked(std::string* file) {
    const bool emummc = !m_safety || m_safety->EmuMmc() != Safety::Answer::No;
    const auto f = HostsNow(emummc);
    std::string text;
    if (f.read.empty() || !sdfile::Read(f.read, text)) return false;
    if (file) *file = f.read.substr(f.read.rfind('/') + 1);
    return atmos::HostsHasBlock(text);
}

void App::BlockNintendo() {
    const Tools& tt = TrT();
    const bool emummc = !m_safety || m_safety->EmuMmc() != Safety::Answer::No;
    const auto f = HostsNow(emummc);
    std::string text;
    if (!f.read.empty() && !sdfile::Read(f.read, text)) {
        NoticeError(tt.hb_failed);
        return;
    }
    // a new file for this console starts as a copy of default.txt, so nothing it had is lost
    if (!sdfile::Write(f.write, atmos::HostsWithBlock(text), true)) {
        NoticeError(tt.hb_failed);
        return;
    }
    log_write("[NXDock] Nintendo blocked in %s (read from %s)\n", f.write.c_str(), f.read.empty() ? "nothing" : f.read.c_str());
    ReloadHosts();
    NoticeBusy(tt.hb_blocking);
    // checked again as when NXDock opens: the warning sees the new answer
    m_safety = std::make_unique<Safety>();
    m_hosts_check = true;
}

void App::FollowHostsCheck() {
    if (!m_hosts_check || !m_safety || !m_safety->Done()) return;
    m_hosts_check = false;
    const Tools& tt = TrT();
    if (m_safety->NintendoBlocked() == Safety::Answer::Yes) NoticeOk(tt.hb_done);
    else Notice(tt.hb_done_unchecked);
}

void App::UnblockNintendo() {
    const Tools& tt = TrT();
    const bool emummc = !m_safety || m_safety->EmuMmc() != Safety::Answer::No;
    const auto f = HostsNow(emummc);
    std::string text;
    if (f.read.empty() || !sdfile::Read(f.read, text) || !atmos::HostsHasBlock(text)) return;
    if (!sdfile::Write(f.read, atmos::HostsWithoutBlock(text), false)) {
        NoticeError(tt.hb_failed);
        return;
    }
    log_write("[NXDock] the block of Nintendo taken away from %s\n", f.read.c_str());
    ReloadHosts();
    m_safety = std::make_unique<Safety>();
    m_risk_ok = false; // the warning comes again before the next install
    NoticeOk(tt.hb_unblocked);
}

// ---- 5A: an Atmosphère too old for firmware 23 ----

bool App::AmsTooOldForFw23() const {
    return m_sysinfo.atmosphere && atmos::MissesFirmware23Fixes(m_sysinfo.firmware, m_sysinfo.ams_major, m_sysinfo.ams_minor, m_sysinfo.ams_micro);
}

std::string App::AmsVersionText() const {
    char v[24];
    std::snprintf(v, sizeof(v), "%u.%u.%u", m_sysinfo.ams_major, m_sysinfo.ams_minor, m_sysinfo.ams_micro);
    return v;
}

// ---- the questions of the study ----

App::Fill App::DialogStudyText(DialogContent& dc) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    char text[400];
    switch (m_dialog.kind) {
        case DialogKind::GameLanguage: {
            std::snprintf(text, sizeof(text), tt.lg_title_fmt, m_dialog.text.c_str());
            dc.title = text;
            dc.body = tt.lg_body;
            const int n = int(m_dialog.langs.size());
            m_dialog.entry = std::clamp(m_dialog.entry, 0, std::max(0, n - 1));
            const atmos::Language* now = atmos::LanguageByCode(m_locale_lang);
            // a window of five around the focus
            const int first = std::clamp(m_dialog.entry - 2, 0, std::max(0, n - 5));
            dc.first = first, dc.total = n;
            for (int r = first; r < n && r < first + 5; r++) {
                const int idx = m_dialog.langs[size_t(r)];
                std::string name = tt.lg_console;
                for (const auto& l : atmos::Languages()) {
                    if (l.index == idx) name = l.name;
                }
                const bool here = idx < 0 ? !now : now && now->index == idx;
                DialogLine l{name, here ? tt.lg_now : "", "", t.text};
                l.focus = r == m_dialog.entry;
                l.hit = r;
                dc.lines.push_back(l);
            }
            std::snprintf(text, sizeof(text), tt.lg_region_fmt, RegionName(m_dialog.region));
            dc.note = std::string(text) + "\n" + (PrefsShared() ? tt.lg_note_lib : tt.lg_note_sd);
            dc.primary = tt.lg_choose;
            return Fill::Draw;
        }
        case DialogKind::DumpNames: DumpNamesText(dc); return Fill::Draw;
        case DialogKind::HostsUnblock: {
            dc.title = tt.hb_unblock_title;
            std::snprintf(text, sizeof(text), tt.hb_unblock_body_fmt, m_dialog.text.c_str());
            dc.body = text;
            dc.primary = tt.hb_unblock_go;
            dc.danger = true;
            return Fill::Draw;
        }
        case DialogKind::HideHbl:
            // without its shortcut on the HOME menu NXDock itself is reached only by holding the button
            dc.title = tt.ch_hbl_row;
            dc.body = tt.ch_hbl_body;
            dc.note = m_home.installed ? std::string() : std::string(tt.ch_hbl_home);
            dc.primary = tt.ch_hbl_go;
            return Fill::Draw;
        case DialogKind::CrashReports: {
            dc.title = tt.cr_row;
            dc.body = tt.cr_body;
            const int n = int(m_crash.size());
            m_dialog.entry = std::clamp(m_dialog.entry, 0, std::max(0, n - 1));
            const int first = std::clamp(m_dialog.entry - 2, 0, std::max(0, n - 5));
            dc.first = first, dc.total = n;
            for (int r = first; r < n && r < first + 5; r++) {
                const auto& c = m_crash[size_t(r)];
                std::string right = WhenText(c.when) + " \xC2\xB7 " + draw::Size(c.bytes);
                DialogLine l{c.name, c.fatal ? tt.cr_fatal : "", right, t.text};
                l.focus = r == m_dialog.entry;
                l.hit = r;
                dc.lines.push_back(l);
            }
            dc.primary = tt.cr_send;
            dc.can = CanSendReport() && !m_lib_report_running;
            return Fill::Draw;
        }
        case DialogKind::ShopFind: {
            // those that answered on the network, then typing the address (7A of 01/12)
            dc.title = tt.sf_title;
            dc.body = tt.sf_body;
            const auto found = m_shop_finder ? m_shop_finder->Found() : std::vector<FoundShop>{};
            const bool done = !m_shop_finder || m_shop_finder->Done();
            const int n = int(found.size()) + 1;
            m_dialog.entry = std::clamp(m_dialog.entry, 0, n - 1);
            const int first = std::clamp(m_dialog.entry - 2, 0, std::max(0, n - 5));
            dc.first = first, dc.total = n;
            for (int r = first; r < n && r < first + 5; r++) {
                DialogLine l;
                if (r < int(found.size())) {
                    const auto& f = found[size_t(r)];
                    const std::string host = f.url.substr(7, f.url.size() - 8);
                    l = {f.name + (f.version.empty() ? "" : " " + f.version), f.needs_login ? tt.sf_login : "", host, t.text};
                } else {
                    l = {tt.sf_type, "", "", t.work};
                }
                l.focus = r == m_dialog.entry;
                l.hit = r;
                dc.lines.push_back(l);
            }
            dc.note = std::string(found.empty() ? (done ? tt.sf_none : tt.sf_looking) : (done ? "" : tt.sf_looking));
            if (!dc.note.empty()) dc.note += "\n";
            dc.note += tt.sf_auto;
            dc.primary = tt.lg_choose;
            return Fill::Draw;
        }
        case DialogKind::PushVerifyAll:
            if (m_vall_kept) {
                dc.title = tt.va_on_title;
                std::snprintf(text, sizeof(text), tt.va_on_body_fmt, int(m_vall.at), int(m_vall.apps.size()));
                dc.body = text;
                dc.primary = TrM().rs_go;
                dc.cancel_label = TrM().rs_later;
                return Fill::Draw;
            }
            dc.title = tt.va_title;
            std::snprintf(text, sizeof(text), tt.va_body_fmt, m_dialog.entry);
            dc.body = text;
            dc.primary = tt.va_go;
            return Fill::Draw;
        case DialogKind::PushRepair:
            std::snprintf(text, sizeof(text), tt.vr_title_fmt, m_dialog.text.c_str());
            dc.title = text;
            dc.body = tt.vr_body;
            dc.primary = tt.vr_go;
            return Fill::Draw;
        case DialogKind::Hekate:
            dc.title = tt.hk_title;
            dc.body = tt.hk_body;
            dc.primary = tt.hk_go;
            return Fill::Draw;
        default: return Fill::NotMine;
    }
}

bool App::StudyDialogInput(u64 down, u64 held) {
    if (m_dialog.kind == DialogKind::SpaceDump || m_dialog.kind == DialogKind::SpaceCard) {
        // where the dump goes (11A of 01/12)
        const int n = int(DumpDests().size());
        if (Repeat(down, held, HidNpadButton_AnyUp)) {
            if (m_dialog.tick_focus == 2) m_dialog.tick_focus = -1; // back from the name to the places
            else if (m_dump_dest > 0) m_dump_dest--;
        }
        if (Repeat(down, held, HidNpadButton_AnyDown)) {
            if (m_dump_dest < n - 1) m_dump_dest++;
            else if (DumpNamed()) m_dialog.tick_focus = 2; // the last row: its name
        }
        m_dialog.entry = m_dump_dest;
    }
    if (m_dialog.kind == DialogKind::GameLanguage || m_dialog.kind == DialogKind::CrashReports || m_dialog.kind == DialogKind::ShopFind ||
        m_dialog.kind == DialogKind::DumpNames) {
        const int n = m_dialog.kind == DialogKind::GameLanguage   ? int(m_dialog.langs.size())
                      : m_dialog.kind == DialogKind::DumpNames    ? kDumpNameCount + 1
                      : m_dialog.kind == DialogKind::CrashReports ? int(m_crash.size())
                                                                  : int(m_shop_finder ? m_shop_finder->Found().size() : 0) + 1;
        if (Repeat(down, held, HidNpadButton_AnyUp) && m_dialog.entry > 0) {
            m_dialog.entry--;
            m_dialog.focus = 1;
        }
        if (Repeat(down, held, HidNpadButton_AnyDown) && m_dialog.entry < n - 1) {
            m_dialog.entry++;
            m_dialog.focus = 1;
        }
    }
    return false;
}

bool App::ConfirmStudyDialog() {
    const Tools& tt = TrT();
    switch (m_dialog.kind) {
        case DialogKind::GameLanguage: {
            if (m_dialog.ids.empty()) return true;
            const unsigned long long app = m_dialog.ids[0];
            const int idx = m_dialog.langs.empty() ? -1 : m_dialog.langs[size_t(std::clamp(m_dialog.entry, 0, int(m_dialog.langs.size()) - 1))];
            const std::string name = m_dialog.text;
            if (!WriteGameLocale(app, idx, m_dialog.region)) {
                NoticeError(tt.lg_failed);
                return true;
            }
            char text[300];
            const char* lname = nullptr;
            for (const auto& l : atmos::Languages()) {
                if (l.index == idx) lname = l.name;
            }
            if (lname) std::snprintf(text, sizeof(text), tt.lg_done_fmt, name.c_str(), lname);
            else std::snprintf(text, sizeof(text), tt.lg_done_console_fmt, name.c_str());
            NoticeOk(text);
            return true;
        }
        case DialogKind::HideHbl:
            WriteHbl(false);
            return true;
        case DialogKind::HostsUnblock:
            UnblockNintendo();
            return true;
        case DialogKind::CrashReports:
            SendReport(); // the logs and the newest crash reports, as Settings › Help sends them
            return true;
        case DialogKind::Hekate:
            if (!RebootToHekate()) NoticeError(tt.hk_failed);
            return true;
        case DialogKind::PushVerifyAll:
            for (const auto& id : m_dialog.push) m_push->Answer(id, true);
            m_dialog = Dialog{};
            StartVerifyAll();
            return true;
        case DialogKind::PushRepair: {
            for (const auto& id : m_dialog.push) m_push->Answer(id, true);
            const unsigned long long app = m_dialog.ids.empty() ? 0 : m_dialog.ids[0];
            m_dialog = Dialog{};
            if (app) RepairAsked(app);
            return true;
        }
        case DialogKind::ShopFind: {
            const int entry = m_dialog.entry;
            m_dialog = Dialog{}; // the keyboard comes next
            AddShopFound(entry);
            return true;
        }
        default: return false;
    }
}

// ---- what Settings shows ----

void App::ReadStudyFacts() {
    if (m_time - m_study_read_at < 3) return;
    m_study_read_at = m_time;
    m_hosts_blocked = HostsBlocked();
    ReadHbl();
    m_hekate_ok = sdfile::Exists("sdmc:/bootloader/update.bin");
    m_crash = ReadCrashReports();
    m_crash_count = int(m_crash.size());
}

// ---- 10A: the crash reports of Atmosphère ----

std::vector<App::CrashReport> App::ReadCrashReports() {
    std::vector<CrashReport> out;
    std::map<unsigned long long, std::string> names;
    if (m_space) {
        for (const auto& a : m_space->Snapshot().apps) names[a.app_id] = a.name;
    }
    const std::pair<const char*, bool> dirs[] = {{"sdmc:/atmosphere/crash_reports", false}, {"sdmc:/atmosphere/fatal_reports", true}};
    for (const auto& [dir, fatal] : dirs) {
        DIR* d = opendir(dir);
        if (!d) continue;
        while (dirent* e = readdir(d)) {
            // <seconds>_<program id>.log, as creport and fatal name them
            const std::string n = e->d_name;
            if (n.size() < 5 || n.compare(n.size() - 4, 4, ".log") != 0) continue;
            const size_t us = n.find('_');
            if (us == std::string::npos) continue;
            CrashReport c;
            c.path = std::string(dir) + "/" + n;
            c.fatal = fatal;
            c.when = std::strtoll(n.substr(0, us).c_str(), nullptr, 10);
            c.app = std::strtoull(n.substr(us + 1, n.size() - 4 - us - 1).c_str(), nullptr, 16);
            struct stat st{};
            if (stat(c.path.c_str(), &st) == 0) c.bytes = (unsigned long long)st.st_size;
            // the game of an update or a DLC is its base
            const unsigned long long base = c.app & ~0xFFFULL;
            const auto it = names.find(base);
            c.name = it != names.end() ? it->second : (m_self_app && c.app == m_self_app ? std::string("NXDock") : std::string(TrT().cr_system));
            out.push_back(c);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end(), [](const CrashReport& a, const CrashReport& b) { return a.when > b.when; });
    return out;
}

std::string App::CrashCountText() const {
    return m_crash_count > 0 ? std::to_string(m_crash_count) : std::string{};
}

void App::OpenCrashReports() {
    m_crash = ReadCrashReports();
    m_crash_count = int(m_crash.size());
    if (m_crash.empty()) return;
    OpenDialog(DialogKind::CrashReports);
    m_dialog.focus = CanSendReport() ? 1 : 0;
}

void App::DeleteCrashReports() {
    // those older than 30 days; when none is, all of them
    const long long now = std::time(nullptr), month = 30LL * 86400;
    const bool any_old = std::any_of(m_crash.begin(), m_crash.end(), [&](const CrashReport& c) { return c.when > 0 && now - c.when > month; });
    int gone = 0;
    for (const auto& c : m_crash) {
        if (any_old && !(c.when > 0 && now - c.when > month)) continue;
        if (std::remove(c.path.c_str()) == 0) gone++;
    }
    m_crash = ReadCrashReports();
    m_crash_count = int(m_crash.size());
    char text[120];
    std::snprintf(text, sizeof(text), TrT().cr_deleted_fmt, gone);
    NoticeOk(text);
    if (m_crash.empty()) m_dialog = Dialog{};
}

// ---- 12A: the time from the internet ----

void App::SyncTime() {
    if (m_ntp_state == 1) return;
    if (m_ntp_thread.joinable()) m_ntp_thread.join();
    m_ntp_state = 1;
    NoticeBusy(TrT().nt_busy);
    m_ntp_thread = std::thread([this] {
        // SNTP: one packet to pool.ntp.org, its transmit time back
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo* res = nullptr;
        if (getaddrinfo("pool.ntp.org", "123", &hints, &res) != 0 || !res) {
            m_ntp_state = 3;
            return;
        }
        const int sock = socket(AF_INET, SOCK_DGRAM, 0);
        long long secs = 0;
        if (sock >= 0) {
            timeval tv{3, 0};
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            unsigned char packet[48] = {0x1B};
            if (sendto(sock, packet, sizeof(packet), 0, res->ai_addr, res->ai_addrlen) == ssize_t(sizeof(packet)) &&
                recv(sock, packet, sizeof(packet), 0) == ssize_t(sizeof(packet))) {
                const unsigned long long t = (unsigned long long)packet[40] << 24 | (unsigned long long)packet[41] << 16 |
                                             (unsigned long long)packet[42] << 8 | packet[43];
                if (t > 2208988800ULL) secs = (long long)(t - 2208988800ULL);
            }
            close(sock);
        }
        freeaddrinfo(res);
        if (secs <= 0) {
            m_ntp_state = 3;
            return;
        }
        // the clocks are set with time:s, as the tools that set the time do; then back to time:u
        timeExit();
        __nx_time_service_type = TimeServiceType_System;
        bool ok = R_SUCCEEDED(timeInitialize());
        if (ok) {
            const bool net = R_SUCCEEDED(timeSetCurrentTime(TimeType_NetworkSystemClock, u64(secs)));
            const bool user = R_SUCCEEDED(timeSetCurrentTime(TimeType_UserSystemClock, u64(secs)));
            ok = net || user;
            timeExit();
        }
        __nx_time_service_type = TimeServiceType_User;
        timeInitialize();
        m_ntp_secs = secs;
        m_ntp_state = ok ? 2 : 4;
    });
}

void App::FollowTimeSync() {
    const int st = m_ntp_state;
    if (st < 2) return;
    m_ntp_state = 0;
    if (m_ntp_thread.joinable()) m_ntp_thread.join();
    const Tools& tt = TrT();
    if (st == 2) {
        char text[120];
        m_ntp_result = WhenText(m_ntp_secs);
        std::snprintf(text, sizeof(text), tt.nt_done_fmt, m_ntp_result.c_str());
        NoticeOk(text);
    } else {
        NoticeError(st == 3 ? tt.nt_failed : tt.nt_denied);
    }
}

// ---- 12A: restart to hekate ----

bool App::RebootToHekate() {
    // bpc:ams 65001 keeps the payload; the reboot then goes into it, as hekate's own tools do
    constexpr size_t kMax = 0x24000; // what fits in IRAM
    void* buf = aligned_alloc(0x1000, kMax);
    if (!buf) return false;
    std::memset(buf, 0, kMax);
    FILE* f = std::fopen("sdmc:/bootloader/update.bin", "rb");
    const size_t n = f ? std::fread(buf, 1, kMax, f) : 0;
    if (f) std::fclose(f);
    bool ok = n > 0;
    if (ok) {
        Service srv;
        ok = R_SUCCEEDED(smGetService(&srv, "bpc:ams"));
        if (ok) {
            ok = R_SUCCEEDED(serviceDispatch(&srv, 65001,
                                             .buffer_attrs = {SfBufferAttr_In | SfBufferAttr_HipcMapAlias | SfBufferAttr_HipcMapTransferAllowsNonSecure},
                                             .buffers = {{buf, kMax}}, ));
            serviceClose(&srv);
        }
    }
    std::free(buf);
    if (!ok) return false;
    log_write("[NXDock] restarting to hekate (bootloader/update.bin, %zu bytes)\n", n);
    RebootWhenIdle(); // waits for the queue
    return true;
}

// ---- P1, P2: the language and the cheats kept in the library ----

bool App::PrefsShared() {
    return m_link.CurrentConfig().Linked() && m_prefs.share_installed == 1;
}

void App::SharePref(unsigned long long app, const std::string& key, const std::string& value) {
    if (!PrefsShared() || !m_push) return;
    char id[20];
    std::snprintf(id, sizeof(id), "%016llX", app);
    m_push->Post("/install/prefs", std::string("{\"titleId\":\"") + id + "\",\"key\":" + http::JsonQuote(key) + ",\"value\":" + http::JsonQuote(value) + "}");
}

// After a game installs (here, or on another console paired with the same library): its language
// and the cheats it had on come back by themselves, as the library kept them.
void App::FollowPrefsRestore() {
    if (!m_queue || !PrefsShared() || LibraryDown()) return; // put down: once it is back
    if (m_prefs_seen == m_queue->Version()) return;
    m_prefs_seen = m_queue->Version();
    const auto installed = m_queue->Installed();
    for (const auto& j : m_queue->Jobs()) {
        if (j.state != InstallJob::State::Done || m_prefs_done.count(j.id)) continue;
        m_prefs_done.insert(j.id);
        const unsigned long long app = j.title_id & ~0x1FFFULL;
        if (!j.title_id || TitleKind(j.title_id) == 2) continue; // a DLC changes neither
        const auto it = installed.find(app);
        if (it == installed.end() || !it->second.base) continue;
        if (std::find(m_prefs_todo.begin(), m_prefs_todo.end(), std::make_pair(app, it->second.Version())) == m_prefs_todo.end()) {
            m_prefs_todo.push_back({app, it->second.Version()});
        }
    }
    if (m_prefs_todo.empty() || m_prefs_busy) return;
    if (m_prefs_thread.joinable()) m_prefs_thread.join();
    const Config c = m_link.CurrentConfig();
    auto todo = std::move(m_prefs_todo);
    m_prefs_todo.clear();
    m_prefs_busy = true;
    m_prefs_thread = std::thread([this, todo, url = c.url, key = c.key] {
        for (const auto& [app, version] : todo) RestorePrefs(url, key, app, version);
        m_prefs_busy = false;
    });
}

void App::RestorePrefs(const std::string& url, const std::string& key, unsigned long long app, unsigned version) {
    char id[20];
    std::snprintf(id, sizeof(id), "%016llX", app);
    const auto r = http::GetLarge(url + "/install/prefs/" + id, key, 8000, 256 * 1024);
    if (r.status != 200) return;
    yyjson_doc* doc = yyjson_read(r.body.data(), r.body.size(), 0);
    if (!doc) return;
    yyjson_val* root = yyjson_doc_get_root(doc);
    const char* lang = yyjson_get_str(yyjson_obj_get(root, "language"));
    const char* region = yyjson_get_str(yyjson_obj_get(root, "region"));
    std::vector<std::string> on;
    size_t i, n;
    yyjson_val* v;
    yyjson_arr_foreach(yyjson_obj_get(root, "cheats"), i, n, v) {
        if (yyjson_get_str(v)) on.push_back(yyjson_get_str(v));
    }
    const bool has_cheats = yyjson_obj_get(root, "cheats") != nullptr;
    // a field the library does not send is not known there: what this console has stays
    const bool has_language = yyjson_obj_get(root, "language") != nullptr;
    const bool has_region = yyjson_obj_get(root, "region") != nullptr;
    const std::string language = lang ? lang : "", reg = region ? region : "";
    yyjson_doc_free(doc);

    // the language and the region, in its config.ini, the rest of the file kept
    const std::string path = ContentsDir(app) + "/config.ini";
    std::string ini;
    const bool had = sdfile::Read(path, ini);
    std::string next = ini;
    if (has_language) {
        next = !language.empty() && atmos::LanguageByCode(language) ? atmos::IniSet(next, kSection, "override_language", language)
                                                                    : atmos::IniRemove(next, kSection, "override_language");
    }
    if (has_region) {
        next = RegionIndex(reg) > 0 ? atmos::IniSet(next, kSection, "override_region", kRegions[RegionIndex(reg)]) : atmos::IniRemove(next, kSection, "override_region");
    }
    if (next != ini && !(had == false && atmos::IniEmpty(next))) {
        if (atmos::IniEmpty(next)) sdfile::Remove(path);
        else sdfile::Write(path, next, false);
        log_write("[NXDock] %s: its language from the library (%s)\n", id, language.empty() ? "as the console" : language.c_str());
    }
    // the cheats it had on, by their names, in the file of cheats of this version
    if (!has_cheats || on.empty()) return;
    const auto c = http::GetLarge(url + "/install/cheats/" + id + "?version=" + std::to_string(version), key, 10000, 4 * 1024 * 1024);
    if (c.status != 200) return;
    yyjson_doc* cd = yyjson_read(c.body.data(), c.body.size(), 0);
    if (!cd) return;
    yyjson_val* croot = yyjson_doc_get_root(cd);
    const char* build = yyjson_get_str(yyjson_obj_get(croot, "build_id"));
    const char* text = yyjson_get_str(yyjson_obj_get(croot, "text"));
    // the build ID becomes part of a path on the SD card: 16 hexadecimal digits or nothing
    const std::string b = build ? CheatBuild(build) : std::string();
    if (!b.empty() && text) {
        const std::string t = text;
        const auto names = atmos::CheatNames(t);
        std::vector<std::pair<std::string, bool>> list;
        bool any = false;
        for (const auto& nm : names) {
            const bool o = std::find(on.begin(), on.end(), nm) != on.end();
            any |= o;
            list.push_back({nm, o});
        }
        // a file of cheats of the user's own for this build is not written over
        const std::string file = ContentsDir(app) + "/cheats/" + b + ".txt";
        std::string have;
        if (any && sdfile::Read(file, have) && have != t) {
            log_write("[NXDock] %s: a file of cheats of its own is there, kept\n", id);
        } else if (any && sdfile::Write(file, t, false)) {
            const std::string toggles = ContentsDir(app) + "/cheats/toggles.txt";
            std::string old;
            sdfile::Read(toggles, old);
            sdfile::Write(toggles, atmos::MergeToggles(old, list), true);
            log_write("[NXDock] %s: its cheats from the library\n", id);
        }
    }
    yyjson_doc_free(cd);
}


// ---- 11A: where a dump goes ----

std::vector<App::DumpDest> App::DumpDests() {
    const Tools& tt = TrT();
    std::vector<DumpDest> out;
    if (m_link.CurrentConfig().Linked()) out.push_back({tt.dd_lib, "", 0, false, true});
    DumpDest sd{tt.dd_sd, "sdmc:/NXDock dumps", m_sd_free_bytes > 0 ? (unsigned long long)m_sd_free_bytes : 0, false, false};
    out.push_back(sd);
    for (const auto& d : UsbDisks()) {
        DumpDest u;
        u.label = d.label.empty() ? d.mount : d.label;
        u.folder = d.mount + "NXDock dumps";
        u.fat32 = d.fat32;
        out.push_back(u);
    }
    return out;
}

void App::DumpDestLines(DialogContent& dc) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    const auto dests = DumpDests();
    m_dump_dest = std::clamp(m_dump_dest, 0, std::max(0, int(dests.size()) - 1));
    for (int i = 0; i < int(dests.size()); i++) {
        const auto& d = dests[size_t(i)];
        std::string right = d.library ? tt.dd_lib_sub : d.folder;
        if (!d.library && d.free) right = draw::Size(d.free) + " \xC2\xB7 " + right;
        DialogLine l{d.label, "", right, t.text};
        l.tick = i == m_dump_dest ? 1 : 0;
        l.focus = i == m_dump_dest && m_dialog.tick_focus != 2;
        l.hit = i;
        dc.lines.push_back(l);
    }
    if (DumpNamed()) {
        // its name, whole under the finger: A, Y or a tap chooses another
        std::string name = DumpFileName();
        name.erase(name.size() - 4); // the format is on its button
        DialogLine l{tt.dn_row + std::string(": ") + name, "", "", t.text};
        l.focus = m_dialog.tick_focus == 2;
        l.hit = int(dests.size());
        l.key_y = true;
        dc.lines.push_back(l);
    }
    const bool lib = !dests.empty() && dests[size_t(m_dump_dest)].library;
    if (m_dump_nsz && !lib) m_dump_nsz = false; // NSZ only to the library, which makes it
    dc.note = lib ? (m_dump_nsz ? tt.dd_nsz_note : tt.dd_nsp_note) : tt.dd_files_note;
    dc.can = !dests.empty();
}

} // namespace nxdock
