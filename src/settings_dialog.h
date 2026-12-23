#pragma once

#include "config.h"
#include "taskbar_tracker.h"
#include "ui_common.h"
#include "weather_renderer.h"

#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class SettingsDialog {
public:
    using ApplyCallback = std::function<void(const AppConfig& new_cfg, bool force_relocate)>;

    SettingsDialog(HINSTANCE hInstance, WeatherRenderer& renderer);
    ~SettingsDialog();

    SettingsDialog(const SettingsDialog&) = delete;
    SettingsDialog& operator=(const SettingsDialog&) = delete;

    void Open(const AppConfig& current_cfg,
              const std::vector<MonitorInfo>& monitors,
              ApplyCallback on_apply);
    void Close();
    bool IsOpen() const noexcept { return hwnd_ != nullptr && IsWindow(hwnd_); }
    HWND hwnd() const noexcept { return hwnd_; }

    void RefreshMonitors(const std::vector<MonitorInfo>& monitors);
    void SetTheme(bool light_theme);

    // Developer preview helper (renders a tab off-screen to PNG without creating a window)
    bool RenderToPng(const wchar_t* path,
                     UINT dpi,
                     int tab_index,
                     bool light_theme,
                     const AppConfig& cfg,
                     const std::vector<MonitorInfo>& monitors);

private:
    enum class HitKind {
        None,
        WinMin,
        WinClose,
        NavItem,
        ThemeSeg,
        StyleCard,
        OffsetSlider,
        MonModeSeg,
        MonRow,
        LocModeSeg,
        BtnSearch,
        ProviderCard,
        BtnToggleKey,
        RefreshPill,
        UnitSeg,
        WebCard,
        ToggleTray,
        ToggleAutostart,
        BtnOpenConfig,
        BtnCancel,
        BtnApply,
        BtnOk,
    };

    struct HitItem {
        D2D1_RECT_F rc{};
        HitKind kind = HitKind::None;
        int index = 0;
        bool enabled = true;
    };

    struct Palette {
        D2D1_COLOR_F window_bg;
        D2D1_COLOR_F sidebar_bg;
        D2D1_COLOR_F card_bg;
        D2D1_COLOR_F card_border;
        D2D1_COLOR_F input_bg;
        D2D1_COLOR_F input_disabled_bg;
        D2D1_COLOR_F input_border;
        D2D1_COLOR_F seg_bg;
        D2D1_COLOR_F seg_active;
        D2D1_COLOR_F text1;
        D2D1_COLOR_F text2;
        D2D1_COLOR_F text3;
        D2D1_COLOR_F divider;
        D2D1_COLOR_F hover;
        D2D1_COLOR_F press;
        D2D1_COLOR_F accent;
        D2D1_COLOR_F accent_hover;
        D2D1_COLOR_F accent_press;
        D2D1_COLOR_F accent_soft;
        D2D1_COLOR_F ok;
        D2D1_COLOR_F err;
        D2D1_COLOR_F close_hover;
    };

    static bool RegisterWindowClass(HINSTANCE hInstance);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                             UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    Palette GetPalette() const;
    void EnsureFonts();
    void RebuildEditBrushes();
    void DestroyEditBrushes();
    void RecreateEditFont();
    void CreateEditControls();
    void PopulateEditsFromDraft();
    void LayoutEditControls();
    void SyncDraftFromEdits();
    void UpdateDirtyState();
    void ApplyThemeFromDraft();

    void BuildHits();
    int HitTest(POINT client_pt) const;
    void HandleHitClick(const HitItem& item);
    void UpdateSliderFromPoint(float x_dip);
    void StartCitySearch();
    void ApplyChanges(bool close_after);
    void OpenConfigFolder();
    void Invalidate();

    bool RenderSurface(UINT dpi, bool for_preview);
    void Paint(ID2D1RenderTarget* rt, bool for_preview);
    void PaintSidebar(ID2D1RenderTarget* rt, const Palette& p);
    void PaintTitleBar(ID2D1RenderTarget* rt, const Palette& p);
    void PaintFooter(ID2D1RenderTarget* rt, const Palette& p);
    void PaintTabDisplay(ID2D1RenderTarget* rt, const Palette& p);
    void PaintTabLocation(ID2D1RenderTarget* rt, const Palette& p);
    void PaintTabRefresh(ID2D1RenderTarget* rt, const Palette& p);
    void PaintTabGeneral(ID2D1RenderTarget* rt, const Palette& p);

    void DrawCard(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc, const wchar_t* title = nullptr);
    void DrawSegmented(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                       const wchar_t* const* labels, int count, int active, HitKind kind, bool enabled = true);
    void DrawInputFrame(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                        int edit_id, bool enabled, const wchar_t* preview_text = nullptr, bool masked = false);
    void DrawButton(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                    const wchar_t* text, HitKind kind, int index, bool primary, bool subtle, bool enabled = true);
    void DrawToggle(ID2D1RenderTarget* rt, const Palette& p, float right_x, float center_y, bool on, bool hot);
    void DrawCheck(ID2D1RenderTarget* rt, const Palette& p, float x, float y, float sz, bool checked);
    void DrawNavIcon(ID2D1RenderTarget* rt, int index, float cx, float cy, ID2D1Brush* brush);
    void DrawEyeIcon(ID2D1RenderTarget* rt, float cx, float cy, bool revealed, ID2D1Brush* brush);

    int S(int dip) const noexcept;
    bool IsHot(HitKind kind, int index = 0) const;
    bool IsPressed(HitKind kind, int index = 0) const;
    bool IsMonitorChecked(const MonitorInfo& mon) const;
    void ToggleMonitor(const MonitorInfo& mon);
    void SetMonitorModePreset(MonitorMode mode);

    HINSTANCE hInstance_ = nullptr;
    WeatherRenderer& renderer_;
    HWND hwnd_ = nullptr;

    UINT dpi_ = 96;
    float scale_ = 1.0f;
    bool light_ = false;
    bool preview_mode_ = false;

    int active_tab_ = 0;
    int mon_scroll_ = 0;
    bool reveal_key_ = false;
    bool updating_ui_ = false;
    bool dirty_ = false;
    bool dragging_slider_ = false;
    int focused_edit_id_ = 0;
    int hot_idx_ = -1;
    int pressed_idx_ = -1;
    bool mouse_tracking_ = false;

    std::wstring search_status_;
    int search_status_kind_ = 0; // 0 = neutral, 1 = ok, -1 = error
    bool searching_ = false;
    std::wstring footer_status_;
    int footer_status_kind_ = 0; // 0 = neutral, 1 = ok

    AppConfig initial_cfg_;
    AppConfig draft_;
    std::vector<MonitorInfo> monitors_;
    ApplyCallback on_apply_;
    std::vector<HitItem> hits_;

    HFONT edit_font_ = nullptr;
    HBRUSH edit_bg_brush_ = nullptr;
    HBRUSH edit_dis_brush_ = nullptr;
    COLORREF edit_bg_col_ = 0;
    COLORREF edit_dis_col_ = 0;
    COLORREF edit_fg_col_ = 0;
    COLORREF edit_dis_fg_col_ = 0;

    ui::Surface surface_;
    ui::TextFormats fmts_;
    bool fonts_ready_ = false;
    std::wstring ui_font_;
    std::wstring num_font_;

    struct SearchState {
        std::atomic<bool> alive{true};
    };
    std::shared_ptr<SearchState> search_state_;
};
