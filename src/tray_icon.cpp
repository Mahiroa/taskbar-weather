#include "tray_icon.h"

#include "resource.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

TrayIcon::TrayIcon() = default;

TrayIcon::~TrayIcon() {
    Hide();
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
}

HICON TrayIcon::CreateWeatherTrayIcon() {
    constexpr int kSize = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC dc = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP color_bmp = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!color_bmp || !bits) {
        if (color_bmp) DeleteObject(color_bmp);
        return nullptr;
    }

    auto* px = static_cast<uint32_t*>(bits);
    auto blend_pixel = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, float a) {
        if (x < 0 || x >= kSize || y < 0 || y >= kSize || a <= 0.0f) return;
        a = std::clamp(a, 0.0f, 1.0f);
        uint32_t dst = px[y * kSize + x];
        float da = ((dst >> 24) & 0xFF) / 255.0f;
        float dr = ((dst >> 16) & 0xFF) / 255.0f;
        float dg = ((dst >> 8) & 0xFF) / 255.0f;
        float db = (dst & 0xFF) / 255.0f;

        float oa = a + da * (1.0f - a);
        if (oa <= 0.0f) return;
        float or_ = (r / 255.0f * a + dr * da * (1.0f - a)) / oa;
        float og  = (g / 255.0f * a + dg * da * (1.0f - a)) / oa;
        float ob  = (b / 255.0f * a + db * da * (1.0f - a)) / oa;

        auto to_u8 = [](float v) { return static_cast<uint32_t>(std::clamp(std::lround(v * 255.0f), 0L, 255L)); };
        px[y * kSize + x] = (to_u8(oa) << 24) | (to_u8(or_) << 16) | (to_u8(og) << 8) | to_u8(ob);
    };

    auto fill_circle = [&](float cx, float cy, float radius, uint8_t r, uint8_t g, uint8_t b) {
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                float dx = (x + 0.5f) - cx;
                float dy = (y + 0.5f) - cy;
                float dist = std::sqrt(dx * dx + dy * dy);
                float alpha = std::clamp(radius - dist + 0.6f, 0.0f, 1.0f);
                if (alpha > 0.0f) blend_pixel(x, y, r, g, b, alpha);
            }
        }
    };

    // Soft sun in upper-left
    fill_circle(11.5f, 11.5f, 7.2f, 255, 186, 36);
    // Fluffy white/sky cloud in front
    fill_circle(12.5f, 20.5f, 6.2f, 240, 246, 252);
    fill_circle(18.5f, 17.5f, 7.4f, 245, 250, 255);
    fill_circle(23.5f, 21.0f, 5.8f, 232, 242, 252);
    for (int y = 20; y <= 26; ++y) {
        for (int x = 11; x <= 25; ++x) {
            float alpha = (y == 26) ? 0.65f : 1.0f;
            blend_pixel(x, y, 238, 246, 255, alpha);
        }
    }

    HBITMAP mask_bmp = CreateBitmap(kSize, kSize, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = mask_bmp;
    ii.hbmColor = color_bmp;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(color_bmp);
    DeleteObject(mask_bmp);
    return hIcon;
}

bool TrayIcon::Show(HWND owner_hwnd, const std::wstring& tooltip) {
    owner_hwnd_ = owner_hwnd;
    if (!icon_) {
        icon_ = CreateWeatherTrayIcon();
        if (!icon_) icon_ = LoadIconW(nullptr, IDI_INFORMATION);
    }

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = icon_;
    wcsncpy_s(nid.szTip, tooltip.c_str(), _TRUNCATE);

    if (visible_) {
        return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
    }
    visible_ = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
    return visible_;
}

void TrayIcon::Hide() {
    if (!visible_ || !owner_hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_hwnd_;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    visible_ = false;
}

void TrayIcon::UpdateTooltip(const std::wstring& tooltip) {
    if (!visible_ || !owner_hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_TIP;
    wcsncpy_s(nid.szTip, tooltip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}
