// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
#include "config.hpp"
#include "cable_http.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace nxdock {
namespace {

constexpr const char* kDir = "sdmc:/config/NXDock";
constexpr const char* kPath = "sdmc:/config/NXDock/config.ini";
constexpr const char* kTemp = "sdmc:/config/NXDock/config.ini.tmp";
constexpr const char* kInstallPath = "sdmc:/config/NXDock/install.ini";
constexpr const char* kInstallTemp = "sdmc:/config/NXDock/install.ini.tmp";
constexpr const char* kUiPath = "sdmc:/config/NXDock/ui.ini";
constexpr const char* kUiTemp = "sdmc:/config/NXDock/ui.ini.tmp";

std::string Trim(const char* s) {
    std::string out(s);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return out;
}

// a line of the file, "name=value"
bool ReadLink(LinkConfig& link, const char* line) {
    const struct { const char* name; std::string* to; } fields[] = {
        {"url=", &link.url}, {"key=", &link.key}, {"id=", &link.id}, {"name=", &link.name}, {"app=", &link.app}, {"pin=", &link.pin}, {"wake=", &link.wake}};
    for (const auto& f : fields) {
        const size_t n = std::strlen(f.name);
        if (std::strncmp(line, f.name, n) != 0) continue;
        *f.to = Trim(line + n);
        return true;
    }
    return false;
}

} // namespace

void Config::Prefer(bool cable) {
    // with none in use, only what is kept tells
    if (url.empty() ? !other.url.empty() && cable::Over(other.url) == cable : cable::Over(url) != cable) {
        std::swap(static_cast<LinkConfig&>(*this), other);
    }
}

Config Config::Load() {
    Config c;
    FILE* f = std::fopen(kPath, "r");
    // saved when the console went off: the old file deleted, the new one whole in its .tmp
    if (!f) f = std::fopen(kTemp, "r");
    if (!f) {
        return c;
    }
    char line[1024];
    while (std::fgets(line, sizeof(line), f)) {
        if (!std::strncmp(line, "theme=", 6)) c.light = Trim(line + 6) == "light";
        else if (!std::strncmp(line, "other_", 6)) ReadLink(c.other, line + 6);
        else ReadLink(c, line);
    }
    std::fclose(f);
    return c;
}

bool Config::Save() const {
    mkdir("sdmc:/config", 0777);
    mkdir(kDir, 0777);
    // written whole to a new file and then put in place: a power cut never leaves half of it
    FILE* f = std::fopen(kTemp, "w");
    if (!f) {
        return false;
    }
    // a value from the server never adds a line of its own
    const auto line = [](const std::string& v) {
        std::string out;
        for (char c : v) {
            if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) out += c;
        }
        return out;
    };
    std::fprintf(f, "url=%s\nkey=%s\nid=%s\nname=%s\ntheme=%s\n", line(url).c_str(), line(key).c_str(), line(id).c_str(), line(name).c_str(),
                 light ? "light" : "dark");
    if (!app.empty()) {
        std::fprintf(f, "app=%s\n", line(app).c_str());
    }
    if (!pin.empty()) {
        std::fprintf(f, "pin=%s\n", line(pin).c_str());
    }
    if (!wake.empty()) {
        std::fprintf(f, "wake=%s\n", line(wake).c_str());
    }
    if (other.Linked()) {
        std::fprintf(f, "other_url=%s\nother_key=%s\nother_id=%s\nother_name=%s\nother_app=%s\nother_pin=%s\nother_wake=%s\n", line(other.url).c_str(),
                     line(other.key).c_str(), line(other.id).c_str(), line(other.name).c_str(), line(other.app).c_str(), line(other.pin).c_str(), line(other.wake).c_str());
    }
    const bool ok = std::fclose(f) == 0;
    if (!ok) {
        std::remove(kTemp);
        return false;
    }
    std::remove(kPath);
    return std::rename(kTemp, kPath) == 0;
}

InstallPrefs InstallPrefs::Load() {
    InstallPrefs p;
    FILE* f = std::fopen(kInstallPath, "r");
    // saved when the console went off: the old file deleted, the new one whole in its .tmp
    if (!f) f = std::fopen(kInstallTemp, "r");
    if (!f) {
        return p;
    }
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        if (!std::strncmp(line, "connections=", 12)) p.connections = std::atoi(line + 12);
        else if (!std::strncmp(line, "download_test=", 14)) p.download_test = std::atoi(line + 14) != 0;
        else if (!std::strncmp(line, "share_installed=", 16)) p.share_installed = std::atoi(line + 16);
        else if (!std::strncmp(line, "modified=", 9)) p.modified = std::clamp(std::atoi(line + 9), 0, 2);
    }
    std::fclose(f);
    return p;
}

bool InstallPrefs::Save() const {
    mkdir("sdmc:/config", 0777);
    mkdir(kDir, 0777);
    FILE* f = std::fopen(kInstallTemp, "w");
    if (!f) {
        return false;
    }
    std::fprintf(f, "connections=%d\n", connections);
    if (download_test) {
        std::fprintf(f, "download_test=1\n");
    }
    if (share_installed >= 0) {
        std::fprintf(f, "share_installed=%d\n", share_installed);
    }
    if (modified != 1) {
        std::fprintf(f, "modified=%d\n", modified);
    }
    const bool ok = std::fclose(f) == 0;
    if (!ok) {
        std::remove(kInstallTemp);
        return false;
    }
    std::remove(kInstallPath);
    return std::rename(kInstallTemp, kInstallPath) == 0;
}

UiPrefs UiPrefs::Load() {
    UiPrefs p;
    FILE* f = std::fopen(kUiPath, "r");
    // saved when the console went off: the old file deleted, the new one whole in its .tmp
    if (!f) f = std::fopen(kUiTemp, "r");
    if (!f) {
        return p;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        const char* eq = std::strchr(line, '=');
        if (!eq) {
            continue;
        }
        const std::string key(line, eq - line);
        const std::string value = Trim(eq + 1);
        const int n = std::atoi(value.c_str());
        if (key == "wizard_done") p.wizard_done = n != 0;
        else if (key == "wizard_music") p.wizard_music = n != 0;
        else if (key == "sounds") p.sounds = n != 0;
        else if (key == "finish_effect") p.finish_effect = n != 0;
        else if (key == "battery_notice") p.battery_notice = n != 0;
        else if (key == "battery_level") p.battery_level = n >= 5 && n <= 50 ? n : 15;
        else if (key == "sigpatch_notice") p.sigpatch_notice = n != 0;
        else if (key == "compress_warned") p.compress_warned = n != 0;
        else if (key == "check_updates") p.check_updates = n != 0;
        else if (key == "connect") p.connect = n != 0;
        else if (key == "saver") p.saver = n != 0;
        else if (key == "screen_off_auto") p.screen_off_auto = n != 0;
        else if (key == "anim") p.anim = int(n);
        else if (key == "save_copy") p.save_copy = n != 0;
        else if (key == "notify_done") p.notify_done = n != 0;
        else if (key == "language") p.language = n;
        else if (key == "theme_auto") p.theme_auto = n != 0;
        else if (key == "style") p.style = n >= 0 && n <= 3 ? int(n) : 0;
        else if (key == "dest") p.dest = n >= 0 && n <= 2 ? n : 0;
        else if (key == "pick") p.pick = n >= 0 && n <= 2 ? n : 0;
        else if (key == "library_size") p.library_size = n >= 0 && n <= 2 ? int(n) : 0;
        else if (key == "console_size") p.console_size = n >= 0 && n <= 2 ? int(n) : 0;
        else if (key == "show_shortcuts") p.show_shortcuts = n ? 1 : 0;
        else if (key == "console_sort") p.console_sort = n >= 0 && n <= 4 ? int(n) : 0;
        else if (key == "sort") p.sort = n >= 0 && n <= 3 ? n : 0;
        else if (key == "focus_view") p.focus_view = n == 1 ? 1 : 0;
        else if (key == "touch_rumble") p.touch_rumble = n != 0;
        else if (key == "focus") p.focus = value;
        else if (key == "self_update_notice") p.self_update_notice = n != 0;
        else if (key == "self_update_checked") p.self_update_checked = std::atoll(value.c_str());
        else if (key == "versions_list") p.versions_list = n != 0;
        else if (key == "mtp_units") p.mtp_units = n & 15;
        else if (key == "save_auto_days") p.save_auto_days = n >= 0 && n <= 90 ? n : 0;
        else if (key == "save_auto_last") p.save_auto_last = std::atoll(value.c_str());
        else if (key == "save_auto_from") p.save_auto_from = value;
        else if (key == "text_wrap") p.text_wrap = n != 0;
        else if (key == "dump_name" && DumpNameValid(value)) p.dump_name = CleanDumpText(value);
    }
    std::fclose(f);
    return p;
}

bool UiPrefs::Save() const {
    mkdir("sdmc:/config", 0777);
    mkdir(kDir, 0777);
    FILE* f = std::fopen(kUiTemp, "w");
    if (!f) {
        return false;
    }
    std::fprintf(f,
                 "wizard_done=%d\nwizard_music=%d\nsounds=%d\nfinish_effect=%d\nbattery_notice=%d\nbattery_level=%d\n"
                 "check_updates=%d\nsaver=%d\nlanguage=%d\ntheme_auto=%d\ndest=%d\npick=%d\nsort=%d\nfocus=%s\nscreen_off_auto=%d\nanim=%d\nsave_copy=%d\nnotify_done=%d\nconsole_size=%d\nlibrary_size=%d\n"
                 "focus_view=%d\ntouch_rumble=%d\nstyle=%d\nconsole_sort=%d\n"
                 "self_update_notice=%d\nself_update_checked=%lld\nversions_list=%d\nmtp_units=%d\nsave_auto_days=%d\nsave_auto_last=%lld\nsave_auto_from=%s\ntext_wrap=%d\n"
                 "show_shortcuts=%d\nsigpatch_notice=%d\ncompress_warned=%d\nconnect=%d\ndump_name=%s\n",
                 wizard_done, wizard_music, sounds, finish_effect, battery_notice, battery_level, check_updates, saver,
                 language, theme_auto, dest, pick, sort, focus.c_str(), screen_off_auto, anim, save_copy, notify_done, console_size, library_size,
                 focus_view, touch_rumble, style, console_sort,
                 self_update_notice, self_update_checked, versions_list, mtp_units, save_auto_days, save_auto_last, save_auto_from.c_str(), text_wrap,
                 show_shortcuts, sigpatch_notice, compress_warned, connect, dump_name.c_str());
    const bool ok = std::fclose(f) == 0;
    if (!ok) {
        std::remove(kUiTemp);
        return false;
    }
    std::remove(kUiPath);
    return std::rename(kUiTemp, kUiPath) == 0;
}

} // namespace nxdock
