#pragma once

// Shared Direct2D / DirectWrite helpers for the custom-drawn popup and settings UI.

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <initializer_list>
#include <map>
#include <string>
#include <tuple>

namespace ui {

inline D2D1_COLOR_F Rgba(int r, int g, int b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

inline D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float a) {
    c.a = a;
    return c;
}

inline D2D1_COLOR_F Lerp(D2D1_COLOR_F a, D2D1_COLOR_F b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                        a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

inline float EaseOutCubic(float t) {
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

inline bool PtIn(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

// Smooth temperature palette: blue (cold) -> teal -> yellow -> orange -> red (hot)
D2D1_COLOR_F TemperatureColor(double temp_c);

// Accent tint associated with a weather condition (used for hero glow)
D2D1_COLOR_F ConditionTint(int weather_icon);

// Whether Windows "app mode" is light (AppsUseLightTheme)
bool IsAppsLightTheme();

// Returns the first installed family from the candidate list (fallback = last one)
std::wstring PickFontFamily(IDWriteFactory* factory, std::initializer_list<const wchar_t*> candidates);

// Off-screen 32bpp top-down DIB + memory DC used for layered windows and double buffering
class Surface {
public:
    Surface() = default;
    ~Surface();
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;

    bool Ensure(int width, int height);
    void Release();

    HDC dc() const noexcept { return mem_dc_; }
    void* bits() const noexcept { return bits_; }
    int width() const noexcept { return w_; }
    int height() const noexcept { return h_; }

private:
    HDC mem_dc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ old_bmp_ = nullptr;
    void* bits_ = nullptr;
    int w_ = 0;
    int h_ = 0;
};

// Lazily creates and caches DirectWrite text formats
class TextFormats {
public:
    void Init(IDWriteFactory* factory) { factory_ = factory; }

    IDWriteTextFormat* Get(const std::wstring& family,
                           float size,
                           DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_REGULAR,
                           DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                           DWRITE_PARAGRAPH_ALIGNMENT para = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                           bool wrap = false);

    float Measure(IDWriteTextFormat* fmt, const std::wstring& text, float max_width = 2000.0f) const;
    float MeasureHeight(IDWriteTextFormat* fmt, const std::wstring& text, float max_width) const;

private:
    using Key = std::tuple<std::wstring, int, int, int, int, bool>;
    IDWriteFactory* factory_ = nullptr;
    std::map<Key, Microsoft::WRL::ComPtr<IDWriteTextFormat>> cache_;
};

// Convenience draw call (no clipping, honours the format alignment)
void DrawTextIn(ID2D1RenderTarget* rt, IDWriteTextFormat* fmt, const std::wstring& text,
                const D2D1_RECT_F& rc, ID2D1Brush* brush);

// Build a horizontal/vertical linear gradient brush quickly
Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> MakeLinearBrush(
    ID2D1RenderTarget* rt, D2D1_POINT_2F p0, D2D1_POINT_2F p1,
    const D2D1_GRADIENT_STOP* stops, UINT32 count);

// Saves a premultiplied BGRA buffer as PNG (used by the --preview developer mode)
bool SaveBgraToPng(const wchar_t* path, const void* bits, int width, int height, bool premultiplied);

} // namespace ui
