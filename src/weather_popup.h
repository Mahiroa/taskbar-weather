#pragma once

#include "ui_common.h"
#include "weather_renderer.h"
#include "weather_types.h"

#include <windows.h>

#include <string>
#include <vector>

// Custom-drawn rich weather flyout shown when hovering the taskbar widget.
// One instance is shared by all widgets (one per monitor).
class WeatherPopup {
public:
    WeatherPopup(HINSTANCE hInstance, HWND controller_hwnd, WeatherRenderer& renderer);
    ~WeatherPopup();

    WeatherPopup(const WeatherPopup&) = delete;
    WeatherPopup& operator=(const WeatherPopup&) = delete;

    bool Create();
    void Destroy();

    void SetData(const WeatherData& data, bool use_fahrenheit);
    void SetTheme(bool light_theme);
    void SetRefreshing(bool refreshing);

    // Called by widgets
    void AnchorEnter(HWND anchor);
    void AnchorLeave(HWND anchor);
    void AnchorGone(HWND anchor);
    void HideNow();
    bool IsShown() const noexcept { return phase_ != Phase::Hidden; }

    // Developer preview (renders without a window)
    bool RenderToPng(const wchar_t* path, UINT dpi, float max_height_dip);

private:
    enum class Phase { Hidden, FadingIn, Shown, FadingOut };
    enum class BtnIcon { External, Refresh, Settings };

    struct Button {
        D2D1_RECT_F rc{};
        UINT cmd = 0;
        std::wstring text;
        BtnIcon icon = BtnIcon::External;
    };

    struct Palette {
        D2D1_COLOR_F bg_top, bg_bottom, border, text1, text2, text3, divider, hover, press, track, rain;
        float shadow_alpha;
    };

    static bool RegisterWindowClass(HINSTANCE hInstance);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    Palette GetPalette() const;
    void EnsureFonts();
    float BuildLayout(float max_height_dip);
    bool RenderSurface(UINT dpi);
    void Paint(ID2D1RenderTarget* rt);
    void PaintHeader(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintHero(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintMessage(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintHourly(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintStats(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintDaily(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintFooter(ID2D1RenderTarget* rt, const Palette& p, float y);
    void PaintButtonIcon(ID2D1RenderTarget* rt, BtnIcon icon, float x, float y, ID2D1Brush* brush);

    bool ComputeGeometry(HWND anchor);
    void Present(BYTE alpha, int offset_px);
    void BeginShow(HWND anchor);
    void BeginHide();
    void HideImmediate();
    void ResumeFadeIn();
    void RefreshIfShown();
    void OnAnimTick();
    void OnPollTick();
    int HitButton(POINT client_pt) const;
    std::wstring TempNum(double c) const;

    HINSTANCE hInstance_ = nullptr;
    HWND controller_hwnd_ = nullptr;
    WeatherRenderer& renderer_;
    HWND hwnd_ = nullptr;

    WeatherData data_;
    bool use_f_ = false;
    bool light_ = false;
    bool refreshing_ = false;

    // Hover tracking
    HWND anchor_ = nullptr;          // anchor currently shown for
    HWND pending_anchor_ = nullptr;  // anchor waiting for show delay
    bool anchor_hovered_ = false;
    bool mouse_inside_ = false;
    int outside_ms_ = 0;
    int hot_btn_ = -1;
    int pressed_btn_ = -1;

    // Animation
    Phase phase_ = Phase::Hidden;
    ULONGLONG anim_start_ = 0;
    BYTE alpha_ = 0;
    int offset_px_ = 0;
    bool above_anchor_ = true;

    // Geometry
    UINT dpi_ = 96;
    float scale_ = 1.0f;
    POINT win_pos_{};
    SIZE win_size_{};
    float card_h_ = 0.0f;
    float max_h_dip_ = 2000.0f;

    // Layout result
    bool show_hourly_ = false;
    bool show_stats_ = false;
    int daily_rows_ = 0;
    std::vector<Button> buttons_;

    ui::Surface surface_;
    ui::TextFormats fmts_;
    bool fonts_ready_ = false;
    std::wstring ui_font_;
    std::wstring num_display_;
    std::wstring num_text_;
};
