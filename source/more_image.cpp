// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The picture viewer (12A of 01/12): A on a .jpg or .png of the explorer opens it on the whole
// screen; L and R go to the one before or after in its folder, X changes between fitting the screen
// and its real size, B goes back. A tap on the left or the right half goes back or on too. Read only.
#include "app_shared.hpp"

#include "covers.hpp"

#include <sys/stat.h>

namespace nxdock {

bool IsImageName(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string e = AsciiLower(name.substr(dot + 1));
    return e == "jpg" || e == "jpeg" || e == "png";
}

void App::OpenImage(const LocalEntry& e) {
    m_img_list.clear();
    for (const auto& x : m_entries) {
        if (!x.dir && IsImageName(x.name)) m_img_list.push_back(x.path);
    }
    m_img_at = 0;
    for (int i = 0; i < int(m_img_list.size()); i++) {
        if (m_img_list[size_t(i)] == e.path) m_img_at = i;
    }
    m_img_fit = true;
    LoadImage();
    m_more = MoreScreen::Image;
    m_more_at = m_time;
}

void App::LoadImage() {
    m_img_ready = false;
    m_img_dirty = true;
    m_img_rgba.clear();
    if (m_img_at < 0 || m_img_at >= int(m_img_list.size())) return;
    const std::string& path = m_img_list[size_t(m_img_at)];
    struct stat st{};
    m_img_bytes = stat(path.c_str(), &st) == 0 ? (unsigned long long)st.st_size : 0;
    // as large as the screen at most: the GPU keeps one picture, never a photo of 12 megapixels
    if (!DecodePicture(path, 1280, 720, m_img_rgba, m_img_w, m_img_h, m_img_src_w, m_img_src_h)) {
        Notice(TrT().iv_failed);
        return;
    }
    m_img_ready = true;
    m_img_shown_at = m_time;
}

void App::DrawImage(NVGcontext* vg) {
    const Theme& t = m_theme;
    const Tools& tt = TrT();
    // black under it, as a picture is seen best
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, kWidth, kHeight);
    nvgFillColor(vg, nvgRGB(0, 0, 0));
    nvgFill(vg);
    if (m_img_dirty) {
        if (m_img_handle) nvgDeleteImage(vg, m_img_handle);
        m_img_handle = m_img_ready ? nvgCreateImageRGBA(vg, m_img_w, m_img_h, 0, m_img_rgba.data()) : 0;
        m_img_dirty = false;
        m_img_rgba.clear();
        m_img_rgba.shrink_to_fit();
    }
    const float area_h = kHeight - 56 - 40;
    if (m_img_handle) {
        float w = float(m_img_w), h = float(m_img_h);
        if (m_img_fit) {
            const float k = std::min(kWidth / w, area_h / h);
            w *= k;
            h *= k;
        }
        // it grows in a little when it comes, unless the animations are off
        const float in = ui::EaseOut(ui::Appear(m_img_shown_at, 0.3f));
        const float s = ui::Lively() ? 0.94f + 0.06f * in : 1.f;
        w *= s;
        h *= s;
        const float x = (kWidth - w) / 2, y = (area_h - h) / 2;
        nvgSave(vg);
        nvgGlobalAlpha(vg, in);
        nvgBeginPath(vg);
        nvgRect(vg, x, y, w, h);
        nvgFillPaint(vg, nvgImagePattern(vg, x, y, w, h, 0, m_img_handle, 1));
        nvgFill(vg);
        nvgRestore(vg);
    }
    AddHit(0, 0, kWidth / 2, area_h, HitKind::ImageSide, -1);
    AddHit(kWidth / 2, 0, kWidth / 2, area_h, HitKind::ImageSide, 1);
    // its name, its size in pixels and in bytes, which of how many
    if (m_img_at >= 0 && m_img_at < int(m_img_list.size())) {
        const std::string& path = m_img_list[size_t(m_img_at)];
        char line[400];
        char count[64];
        std::snprintf(count, sizeof(count), tt.iv_count_fmt, m_img_at + 1, int(m_img_list.size()));
        std::snprintf(line, sizeof(line), "%s \xC2\xB7 %d \xC3\x97 %d \xC2\xB7 %s \xC2\xB7 %s", path.substr(path.rfind('/') + 1).c_str(), m_img_src_w, m_img_src_h,
                      draw::Size(m_img_bytes).c_str(), count);
        ui::Text(vg, 36, kHeight - 56 - 20, 15, nvgRGB(0xe8, 0xed, 0xf3), line);
    }
    std::vector<ui::Hint> hints = {{ui::glyph::X, m_img_fit ? tt.iv_real : tt.iv_fit, HidNpadButton_X}};
    if (m_img_list.size() > 1) hints.insert(hints.begin(), {ui::glyph::L, tt.iv_prev_next, HidNpadButton_L});
    hints.push_back({ui::glyph::B, Tr().close, HidNpadButton_B});
    ui::HintBar(vg, t, nullptr, hints, m_hint_rects);
}

void App::UpdateImage(u64 down, u64 held) {
    (void)held;
    if (down & HidNpadButton_B) {
        m_more = MoreScreen::Files;
        return;
    }
    if (down & HidNpadButton_X) m_img_fit = !m_img_fit;
    const int n = int(m_img_list.size());
    if (n > 1 && (down & (HidNpadButton_L | HidNpadButton_R | HidNpadButton_AnyLeft | HidNpadButton_AnyRight))) {
        const bool back = down & (HidNpadButton_L | HidNpadButton_AnyLeft);
        m_img_at = (m_img_at + (back ? n - 1 : 1)) % n;
        LoadImage();
    }
}

} // namespace nxdock
