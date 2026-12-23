#include "settings_dialog.h"

#include "resource.h"
#include "weather_service.h"
#include "weather_types.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using Microsoft::WRL::ComPtr;
using ui::Rgba;
using ui::WithAlpha;

namespace {

constexpr wchar_t kSettingsWndClass[] = L"TaskbarWeatherSettingsClass";
constexpr int kRefreshOptions[] = {5, 10, 15, 30, 60, 120};
constexpr const wchar_t* kRefreshLabels[] = {L"5 分钟", L"10 分钟", L"15 分钟", L"30 分钟", L"60 分钟", L"120 分钟"};
constexpr const wchar_t* kNavTitles[] = {L"显示与外观", L"城市与数据源", L"刷新与交互", L"系统与通用"};
constexpr const wchar_t* kPageSubtitles[] = {
    L"调整弹窗与设置主题、任务栏组件外观及多显示器布局",
    L"配置城市位置与天气预报数据来源",
    L"管理自动刷新周期、温度单位及左键点击跳转目标",
    L"系统托盘、开机自启与本地配置文件管理"
};

// Window & layout constants (DIPs)
constexpr float kWinW = 760.0f;
constexpr float kWinH = 560.0f;
constexpr float kSidebarW = 190.0f;
constexpr float kTitleH = 54.0f;
constexpr float kFooterH = 58.0f;
constexpr float kFooterTop = kWinH - kFooterH;
constexpr float kContentX = 216.0f;
constexpr float kContentR = kWinW - 26.0f;   // 734
constexpr float kInnerX = kContentX + 16.0f; // 232
constexpr float kInnerR = kContentR - 16.0f; // 718
constexpr float kSliderMin = 0.0f;
constexpr float kSliderMax = 300.0f;
constexpr float kSliderL = 340.0f;
constexpr float kSliderR = 612.0f;
constexpr float kSliderY = 238.0f;
constexpr int kMonVisibleRows = 4;
constexpr float kMonRowH = 36.0f;
constexpr float kMonListTop = 330.0f;

constexpr float kPi = 3.14159265358979323846f;

constexpr UINT_PTR kEditSubclassId = 42;

COLORREF ToColorRef(D2D1_COLOR_F c) {
    int r = std::clamp(static_cast<int>(std::lround(c.r * 255.0f)), 0, 255);
    int g = std::clamp(static_cast<int>(std::lround(c.g * 255.0f)), 0, 255);
    int b = std::clamp(static_cast<int>(std::lround(c.b * 255.0f)), 0, 255);
    return RGB(r, g, b);
}

ComPtr<ID2D1StrokeStyle> MakeRoundStroke(ID2D1Factory* f) {
    ComPtr<ID2D1StrokeStyle> s;
    if (f) {
        f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                         D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                             nullptr, 0, s.GetAddressOf());
    }
    return s;
}

std::wstring GetCtrlText(HWND parent, int id) {
    HWND ctrl = GetDlgItem(parent, id);
    if (!ctrl) return {};
    int len = GetWindowTextLengthW(ctrl);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len), L'\0');
    GetWindowTextW(ctrl, buf.data(), len + 1);
    return buf;
}

void SetCtrlText(HWND parent, int id, const std::wstring& text) {
    HWND ctrl = GetDlgItem(parent, id);
    if (ctrl) SetWindowTextW(ctrl, text.c_str());
}

struct SearchResultPayload {
    std::vector<GeoLocation> results;
    std::wstring error;
};

D2D1_RECT_F RectOffsetX() { return D2D1::RectF(624.0f, 224.0f, 692.0f, 252.0f); }
D2D1_RECT_F RectCity()    { return D2D1::RectF(316.0f, 134.0f, 616.0f, 166.0f); }
D2D1_RECT_F RectLat()     { return D2D1::RectF(316.0f, 204.0f, 462.0f, 236.0f); }
D2D1_RECT_F RectLon()     { return D2D1::RectF(572.0f, 204.0f, 718.0f, 236.0f); }
D2D1_RECT_F RectQwHost()  { return D2D1::RectF(316.0f, 390.0f, 718.0f, 422.0f); }
D2D1_RECT_F RectQwKey()   { return D2D1::RectF(316.0f, 430.0f, 676.0f, 462.0f); }
D2D1_RECT_F RectCustomUrl() { return D2D1::RectF(kInnerX, 404.0f, kInnerR, 436.0f); }

bool ConfigDiffers(const AppConfig& a, const AppConfig& b) {
    return a.provider != b.provider ||
           a.location_mode != b.location_mode ||
           a.city_name != b.city_name ||
           std::fabs(a.latitude - b.latitude) > 1e-6 ||
           std::fabs(a.longitude - b.longitude) > 1e-6 ||
           a.refresh_minutes != b.refresh_minutes ||
           a.use_fahrenheit != b.use_fahrenheit ||
           a.web_target != b.web_target ||
           a.custom_url != b.custom_url ||
           a.qweather_host != b.qweather_host ||
           a.qweather_key != b.qweather_key ||
           a.monitor_mode != b.monitor_mode ||
           a.selected_monitors != b.selected_monitors ||
           a.offset_x != b.offset_x ||
           a.visual_style != b.visual_style ||
           a.ui_theme != b.ui_theme ||
           a.show_tray_icon != b.show_tray_icon ||
           a.auto_start != b.auto_start;
}

} // namespace

SettingsDialog::SettingsDialog(HINSTANCE hInstance, WeatherRenderer& renderer)
    : hInstance_(hInstance), renderer_(renderer) {}

SettingsDialog::~SettingsDialog() {
    Close();
    DestroyEditBrushes();
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
}

int SettingsDialog::S(int dip) const noexcept {
    return MulDiv(dip, static_cast<int>(dpi_), 96);
}

bool SettingsDialog::RegisterWindowClass(HINSTANCE hInstance) {
    static bool registered = false;
    if (registered) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = SettingsDialog::WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kSettingsWndClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    registered = true;
    return true;
}

SettingsDialog::Palette SettingsDialog::GetPalette() const {
    Palette p{};
    if (light_) {
        p.window_bg = Rgba(244, 246, 250);
        p.sidebar_bg = Rgba(235, 238, 245);
        p.card_bg = Rgba(255, 255, 255);
        p.card_border = Rgba(0, 0, 0, 0.08f);
        p.input_bg = Rgba(255, 255, 255);
        p.input_disabled_bg = Rgba(240, 242, 246);
        p.input_border = Rgba(0, 0, 0, 0.14f);
        p.seg_bg = Rgba(231, 234, 242);
        p.seg_active = Rgba(255, 255, 255);
        p.text1 = Rgba(22, 24, 30);
        p.text2 = Rgba(86, 92, 106);
        p.text3 = Rgba(132, 138, 152);
        p.divider = Rgba(0, 0, 0, 0.07f);
        p.hover = Rgba(0, 0, 0, 0.045f);
        p.press = Rgba(0, 0, 0, 0.085f);
        p.accent = Rgba(22, 118, 232);
        p.accent_hover = Rgba(36, 132, 244);
        p.accent_press = Rgba(14, 98, 200);
        p.accent_soft = Rgba(22, 118, 232, 0.12f);
        p.ok = Rgba(24, 150, 92);
        p.err = Rgba(214, 58, 58);
        p.close_hover = Rgba(224, 56, 62);
    } else {
        p.window_bg = Rgba(25, 27, 33);
        p.sidebar_bg = Rgba(20, 22, 27);
        p.card_bg = Rgba(34, 37, 45);
        p.card_border = Rgba(255, 255, 255, 0.075f);
        p.input_bg = Rgba(26, 28, 35);
        p.input_disabled_bg = Rgba(30, 32, 39);
        p.input_border = Rgba(255, 255, 255, 0.12f);
        p.seg_bg = Rgba(23, 25, 31);
        p.seg_active = Rgba(49, 54, 66);
        p.text1 = Rgba(240, 242, 247);
        p.text2 = Rgba(166, 173, 188);
        p.text3 = Rgba(116, 123, 138);
        p.divider = Rgba(255, 255, 255, 0.07f);
        p.hover = Rgba(255, 255, 255, 0.055f);
        p.press = Rgba(255, 255, 255, 0.095f);
        p.accent = Rgba(58, 158, 255);
        p.accent_hover = Rgba(80, 172, 255);
        p.accent_press = Rgba(40, 134, 232);
        p.accent_soft = Rgba(58, 158, 255, 0.16f);
        p.ok = Rgba(74, 206, 140);
        p.err = Rgba(246, 102, 102);
        p.close_hover = Rgba(214, 58, 64);
    }
    return p;
}

void SettingsDialog::EnsureFonts() {
    if (fonts_ready_) return;
    fmts_.Init(renderer_.dwrite());
    ui_font_ = ui::PickFontFamily(renderer_.dwrite(), {L"Microsoft YaHei UI", L"Segoe UI"});
    num_font_ = ui::PickFontFamily(renderer_.dwrite(), {L"Segoe UI Variable Text", L"Segoe UI"});
    fonts_ready_ = true;
}

void SettingsDialog::DestroyEditBrushes() {
    if (edit_bg_brush_) { DeleteObject(edit_bg_brush_); edit_bg_brush_ = nullptr; }
    if (edit_dis_brush_) { DeleteObject(edit_dis_brush_); edit_dis_brush_ = nullptr; }
}

void SettingsDialog::RebuildEditBrushes() {
    DestroyEditBrushes();
    const Palette p = GetPalette();
    edit_bg_col_ = ToColorRef(p.input_bg);
    edit_dis_col_ = ToColorRef(p.input_disabled_bg);
    edit_fg_col_ = ToColorRef(p.text1);
    edit_dis_fg_col_ = ToColorRef(p.text3);
    edit_bg_brush_ = CreateSolidBrush(edit_bg_col_);
    edit_dis_brush_ = CreateSolidBrush(edit_dis_col_);
}

void SettingsDialog::RecreateEditFont() {
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
    int px = -MulDiv(13, static_cast<int>(dpi_), 96);
    edit_font_ = CreateFontW(px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
}

void SettingsDialog::ApplyThemeFromDraft() {
    bool target_light = light_;
    if (draft_.ui_theme == UiTheme::Light) target_light = true;
    else if (draft_.ui_theme == UiTheme::Dark) target_light = false;
    else target_light = ui::IsAppsLightTheme();
    SetTheme(target_light);
}

void SettingsDialog::SetTheme(bool light_theme) {
    if (light_ == light_theme && edit_bg_brush_) return;
    light_ = light_theme;
    RebuildEditBrushes();
    if (hwnd_ && IsWindow(hwnd_)) {
        BOOL dark = !light_;
        DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        int ids[] = {IDC_OFFSET_X, IDC_CITY_NAME, IDC_LATITUDE, IDC_LONGITUDE,
                     IDC_QW_HOST, IDC_QW_KEY, IDC_CUSTOM_URL};
        for (int id : ids) {
            if (HWND c = GetDlgItem(hwnd_, id)) InvalidateRect(c, nullptr, TRUE);
        }
        Invalidate();
    }
}

void SettingsDialog::Open(const AppConfig& current_cfg,
                          const std::vector<MonitorInfo>& monitors,
                          ApplyCallback on_apply) {
    initial_cfg_ = current_cfg;
    draft_ = current_cfg;
    monitors_ = monitors;
    on_apply_ = std::move(on_apply);
    dirty_ = false;
    footer_status_.clear();
    footer_status_kind_ = 0;
    search_status_.clear();
    search_status_kind_ = 0;
    searching_ = false;
    mon_scroll_ = 0;

    ApplyThemeFromDraft();

    if (IsOpen()) {
        PopulateEditsFromDraft();
        LayoutEditControls();
        BuildHits();
        Invalidate();
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
        return;
    }

    if (!RegisterWindowClass(hInstance_)) return;

    dpi_ = 96;
    for (const auto& m : monitors_) {
        if (m.is_primary) {
            dpi_ = m.dpi;
            break;
        }
    }
    scale_ = dpi_ / 96.0f;

    RecreateEditFont();
    RebuildEditBrushes();
    search_state_ = std::make_shared<SearchState>();

    int w = S(static_cast<int>(kWinW));
    int h = S(static_cast<int>(kWinH));
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (!monitors_.empty()) {
        const auto& ref = monitors_[0].work_rect;
        x = ref.left + ((ref.right - ref.left) - w) / 2;
        y = ref.top + ((ref.bottom - ref.top) - h) / 2;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    hwnd_ = CreateWindowExW(0, kSettingsWndClass, L"TaskbarWeather 设置",
                            style, x, y, w, h,
                            nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return;

    // Trigger WM_NCCALCSIZE so the client fills the entire window cleanly
    SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);

    // Native Windows 11 drop shadow & rounded corners
    MARGINS margins{0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(hwnd_, &margins);
    BOOL dark = !light_;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2 /* DWMWCP_ROUND */;
    DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

    BuildHits();
    LayoutEditControls();
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void SettingsDialog::Close() {
    if (search_state_) {
        search_state_->alive.store(false);
        search_state_.reset();
    }
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
}

void SettingsDialog::RefreshMonitors(const std::vector<MonitorInfo>& monitors) {
    monitors_ = monitors;
    int max_scroll = std::max(0, static_cast<int>(monitors_.size()) - kMonVisibleRows);
    mon_scroll_ = std::clamp(mon_scroll_, 0, max_scroll);
    if (IsOpen()) {
        BuildHits();
        Invalidate();
    }
}

void SettingsDialog::CreateEditControls() {
    auto make = [&](int id, DWORD extra) -> HWND {
        HWND c = CreateWindowExW(0, L"EDIT", L"",
                                 WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | extra,
                                 0, 0, 100, 20, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInstance_, nullptr);
        if (c) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), FALSE);
            SetWindowSubclass(c, SettingsDialog::EditSubclassProc, kEditSubclassId,
                              reinterpret_cast<DWORD_PTR>(this));
        }
        return c;
    };

    make(IDC_OFFSET_X, ES_NUMBER | ES_CENTER);
    make(IDC_CITY_NAME, 0);
    make(IDC_LATITUDE, 0);
    make(IDC_LONGITUDE, 0);
    make(IDC_QW_HOST, 0);
    make(IDC_QW_KEY, ES_PASSWORD);
    make(IDC_CUSTOM_URL, 0);

    SendDlgItemMessageW(hwnd_, IDC_CITY_NAME, EM_SETCUEBANNER, FALSE,
                        reinterpret_cast<LPARAM>(L"输入城市名，如 北京 / Shanghai"));
    SendDlgItemMessageW(hwnd_, IDC_QW_HOST, EM_SETCUEBANNER, FALSE,
                        reinterpret_cast<LPARAM>(L"例如 xxx.qweatherapi.com"));
    SendDlgItemMessageW(hwnd_, IDC_QW_KEY, EM_SETCUEBANNER, FALSE,
                        reinterpret_cast<LPARAM>(L"输入和风 API Key"));
    SendDlgItemMessageW(hwnd_, IDC_CUSTOM_URL, EM_SETCUEBANNER, FALSE,
                        reinterpret_cast<LPARAM>(L"https://www.msn.com/zh-cn/weather/search?q={lat},{lon}"));
}

void SettingsDialog::PopulateEditsFromDraft() {
    if (!hwnd_) return;
    updating_ui_ = true;
    SetCtrlText(hwnd_, IDC_OFFSET_X, std::to_wstring(draft_.offset_x));
    SetCtrlText(hwnd_, IDC_CITY_NAME, draft_.city_name);
    SetCtrlText(hwnd_, IDC_LATITUDE, FormatCoord(draft_.latitude, 4));
    SetCtrlText(hwnd_, IDC_LONGITUDE, FormatCoord(draft_.longitude, 4));
    SetCtrlText(hwnd_, IDC_QW_HOST, draft_.qweather_host);
    SetCtrlText(hwnd_, IDC_QW_KEY, draft_.qweather_key);
    SetCtrlText(hwnd_, IDC_CUSTOM_URL, draft_.custom_url);
    updating_ui_ = false;
}

void SettingsDialog::LayoutEditControls() {
    if (!hwnd_) return;
    auto place = [&](int id, const D2D1_RECT_F& outer, int tab, bool enabled, float pad_x = 10.0f) {
        HWND c = GetDlgItem(hwnd_, id);
        if (!c) return;
        const bool show = (active_tab_ == tab);
        if (!show) {
            ShowWindow(c, SW_HIDE);
            return;
        }
        int h = std::max(16, S(18));
        int x = static_cast<int>(std::lround((outer.left + pad_x) * scale_));
        int w = static_cast<int>(std::lround((outer.right - outer.left - pad_x * 2.0f) * scale_));
        int y = static_cast<int>(std::lround(((outer.top + outer.bottom) * 0.5f) * scale_)) - h / 2;
        MoveWindow(c, x, y, w, h, TRUE);
        EnableWindow(c, enabled ? TRUE : FALSE);
        ShowWindow(c, SW_SHOW);
    };

    const bool manual = (draft_.location_mode == LocationMode::Manual);
    const bool qw = (draft_.provider == WeatherProvider::QWeather);
    const bool custom_url = (draft_.web_target == WebTarget::Custom);

    place(IDC_OFFSET_X, RectOffsetX(), 0, true, 4.0f);
    place(IDC_CITY_NAME, RectCity(), 1, manual, 10.0f);
    place(IDC_LATITUDE, RectLat(), 1, manual, 10.0f);
    place(IDC_LONGITUDE, RectLon(), 1, manual, 10.0f);
    place(IDC_QW_HOST, RectQwHost(), 1, qw, 10.0f);
    place(IDC_QW_KEY, RectQwKey(), 1, qw, 10.0f);
    place(IDC_CUSTOM_URL, RectCustomUrl(), 2, custom_url, 10.0f);

    if (HWND key_edit = GetDlgItem(hwnd_, IDC_QW_KEY)) {
        SendMessageW(key_edit, EM_SETPASSWORDCHAR, reveal_key_ ? 0 : L'•', 0);
        InvalidateRect(key_edit, nullptr, TRUE);
    }
}

void SettingsDialog::SyncDraftFromEdits() {
    if (!hwnd_ || updating_ui_) return;
    std::wstring ox = GetCtrlText(hwnd_, IDC_OFFSET_X);
    if (!ox.empty()) {
        draft_.offset_x = std::clamp(static_cast<int>(std::wcstol(ox.c_str(), nullptr, 10)), 0, 1000);
    }
    draft_.city_name = GetCtrlText(hwnd_, IDC_CITY_NAME);

    std::wstring lat_s = GetCtrlText(hwnd_, IDC_LATITUDE);
    std::wstring lon_s = GetCtrlText(hwnd_, IDC_LONGITUDE);
    if (!lat_s.empty()) draft_.latitude = std::wcstod(lat_s.c_str(), nullptr);
    if (!lon_s.empty()) draft_.longitude = std::wcstod(lon_s.c_str(), nullptr);

    draft_.qweather_host = NormalizeQWeatherHost(GetCtrlText(hwnd_, IDC_QW_HOST));
    draft_.qweather_key = GetCtrlText(hwnd_, IDC_QW_KEY);
    draft_.custom_url = GetCtrlText(hwnd_, IDC_CUSTOM_URL);
    UpdateDirtyState();
}

void SettingsDialog::UpdateDirtyState() {
    dirty_ = ConfigDiffers(draft_, initial_cfg_);
    if (dirty_ && footer_status_kind_ == 1) {
        footer_status_.clear();
        footer_status_kind_ = 0;
    }
}

bool SettingsDialog::IsMonitorChecked(const MonitorInfo& mon) const {
    bool has_sec = false;
    for (const auto& m : monitors_) {
        if (!m.is_primary) { has_sec = true; break; }
    }
    return ShouldShowOnMonitor(draft_, mon, monitors_.size(), has_sec);
}

void SettingsDialog::SetMonitorModePreset(MonitorMode mode) {
    draft_.monitor_mode = mode;
    if (mode != MonitorMode::Custom) {
        bool has_sec = false;
        for (const auto& m : monitors_) {
            if (!m.is_primary) { has_sec = true; break; }
        }
        draft_.selected_monitors.clear();
        for (const auto& m : monitors_) {
            if (ShouldShowOnMonitor(draft_, m, monitors_.size(), has_sec)) {
                draft_.selected_monitors.push_back(m.stable_id);
            }
        }
    }
}

void SettingsDialog::ToggleMonitor(const MonitorInfo& mon) {
    if (draft_.monitor_mode != MonitorMode::Custom) {
        bool has_sec = false;
        for (const auto& m : monitors_) {
            if (!m.is_primary) { has_sec = true; break; }
        }
        draft_.selected_monitors.clear();
        for (const auto& m : monitors_) {
            if (ShouldShowOnMonitor(draft_, m, monitors_.size(), has_sec)) {
                draft_.selected_monitors.push_back(m.stable_id);
            }
        }
        draft_.monitor_mode = MonitorMode::Custom;
    }
    auto it = std::find_if(draft_.selected_monitors.begin(), draft_.selected_monitors.end(),
                           [&](const std::wstring& id) {
                               return _wcsicmp(id.c_str(), mon.stable_id.c_str()) == 0 ||
                                      _wcsicmp(id.c_str(), mon.device_name.c_str()) == 0;
                           });
    if (it != draft_.selected_monitors.end()) {
        draft_.selected_monitors.erase(it);
    } else {
        draft_.selected_monitors.push_back(mon.stable_id);
    }
}

// ---------------------------------------------------------------------------
// Hit map

void SettingsDialog::BuildHits() {
    hits_.clear();
    auto add = [&](const D2D1_RECT_F& rc, HitKind kind, int index = 0, bool enabled = true) {
        hits_.push_back({rc, kind, index, enabled});
    };

    // Title bar window buttons
    add(D2D1::RectF(kWinW - 92.0f, 0.0f, kWinW - 46.0f, 36.0f), HitKind::WinMin);
    add(D2D1::RectF(kWinW - 46.0f, 0.0f, kWinW, 36.0f), HitKind::WinClose);

    // Sidebar nav items
    for (int i = 0; i < 4; ++i) {
        float ny = 92.0f + i * 42.0f;
        add(D2D1::RectF(12.0f, ny, kSidebarW - 12.0f, ny + 36.0f), HitKind::NavItem, i);
    }

    auto add_seg = [&](const D2D1_RECT_F& rc, int count, HitKind kind, bool enabled = true) {
        float sw = (rc.right - rc.left - 6.0f) / static_cast<float>(count);
        for (int i = 0; i < count; ++i) {
            float l = rc.left + 3.0f + i * sw;
            add(D2D1::RectF(l, rc.top + 3.0f, l + sw, rc.bottom - 3.0f), kind, i, enabled);
        }
    };

    if (active_tab_ == 0) {
        // Theme segmented control: 深色(0) / 浅色(1) / 跟随系统(2)
        add_seg(D2D1::RectF(452.0f, 96.0f, kInnerR, 128.0f), 3, HitKind::ThemeSeg);
        // Style preview cards: 0 = Card, 1 = Transparent
        add(D2D1::RectF(368.0f, 138.0f, 538.0f, 212.0f), HitKind::StyleCard, 0);
        add(D2D1::RectF(548.0f, 138.0f, kInnerR, 212.0f), HitKind::StyleCard, 1);
        // Offset slider
        add(D2D1::RectF(kSliderL - 8.0f, kSliderY - 14.0f, kSliderR + 8.0f, kSliderY + 14.0f), HitKind::OffsetSlider);
        // Monitor mode segmented control
        add_seg(D2D1::RectF(418.0f, 290.0f, kInnerR, 320.0f), 4, HitKind::MonModeSeg);
        // Monitor rows
        int visible = std::min(kMonVisibleRows, std::max(0, static_cast<int>(monitors_.size()) - mon_scroll_));
        for (int i = 0; i < visible; ++i) {
            float ry = kMonListTop + i * kMonRowH;
            add(D2D1::RectF(kInnerX, ry, kInnerR, ry + kMonRowH - 2.0f), HitKind::MonRow, mon_scroll_ + i);
        }
    } else if (active_tab_ == 1) {
        bool manual = (draft_.location_mode == LocationMode::Manual);
        bool qw = (draft_.provider == WeatherProvider::QWeather);
        add_seg(D2D1::RectF(478.0f, 70.0f, kInnerR, 100.0f), 2, HitKind::LocModeSeg);
        add(D2D1::RectF(626.0f, 134.0f, kInnerR, 166.0f), HitKind::BtnSearch, 0, manual && !searching_);
        add(D2D1::RectF(232.0f, 314.0f, 388.0f, 374.0f), HitKind::ProviderCard, 0);
        add(D2D1::RectF(397.0f, 314.0f, 553.0f, 374.0f), HitKind::ProviderCard, 1);
        add(D2D1::RectF(562.0f, 314.0f, kInnerR, 374.0f), HitKind::ProviderCard, 2);
        add(D2D1::RectF(682.0f, 430.0f, kInnerR, 462.0f), HitKind::BtnToggleKey, 0, qw);
    } else if (active_tab_ == 2) {
        const float pw = 74.0f;
        const float gap = 8.0f;
        for (int i = 0; i < 6; ++i) {
            float x = kInnerX + i * (pw + gap);
            add(D2D1::RectF(x, 104.0f, x + pw, 138.0f), HitKind::RefreshPill, i);
        }
        add_seg(D2D1::RectF(478.0f, 166.0f, kInnerR, 198.0f), 2, HitKind::UnitSeg);
        add(D2D1::RectF(kInnerX, 272.0f, 470.0f, 318.0f), HitKind::WebCard, 0);
        add(D2D1::RectF(480.0f, 272.0f, kInnerR, 318.0f), HitKind::WebCard, 1);
        add(D2D1::RectF(kInnerX, 326.0f, 470.0f, 372.0f), HitKind::WebCard, 2);
        add(D2D1::RectF(480.0f, 326.0f, kInnerR, 372.0f), HitKind::WebCard, 3);
    } else if (active_tab_ == 3) {
        add(D2D1::RectF(kInnerX, 94.0f, kInnerR, 154.0f), HitKind::ToggleTray);
        add(D2D1::RectF(kInnerX, 162.0f, kInnerR, 222.0f), HitKind::ToggleAutostart);
        add(D2D1::RectF(608.0f, 286.0f, kInnerR, 318.0f), HitKind::BtnOpenConfig);
    }

    // Footer buttons
    add(D2D1::RectF(492.0f, kFooterTop + 13.0f, 564.0f, kFooterTop + 45.0f), HitKind::BtnCancel);
    add(D2D1::RectF(574.0f, kFooterTop + 13.0f, 646.0f, kFooterTop + 45.0f), HitKind::BtnApply, 0, dirty_);
    add(D2D1::RectF(656.0f, kFooterTop + 13.0f, kContentR, kFooterTop + 45.0f), HitKind::BtnOk);
}

int SettingsDialog::HitTest(POINT client_pt) const {
    float x = client_pt.x / scale_;
    float y = client_pt.y / scale_;
    for (int i = static_cast<int>(hits_.size()) - 1; i >= 0; --i) {
        if (ui::PtIn(hits_[i].rc, x, y)) return i;
    }
    return -1;
}

bool SettingsDialog::IsHot(HitKind kind, int index) const {
    if (hot_idx_ < 0 || hot_idx_ >= static_cast<int>(hits_.size())) return false;
    const auto& h = hits_[hot_idx_];
    return h.enabled && h.kind == kind && h.index == index;
}

bool SettingsDialog::IsPressed(HitKind kind, int index) const {
    if (pressed_idx_ < 0 || pressed_idx_ >= static_cast<int>(hits_.size())) return false;
    const auto& h = hits_[pressed_idx_];
    return h.enabled && h.kind == kind && h.index == index;
}

void SettingsDialog::UpdateSliderFromPoint(float x_dip) {
    float t = std::clamp((x_dip - kSliderL) / (kSliderR - kSliderL), 0.0f, 1.0f);
    int val = static_cast<int>(std::lround(kSliderMin + t * (kSliderMax - kSliderMin)));
    if (val != draft_.offset_x) {
        draft_.offset_x = val;
        updating_ui_ = true;
        SetCtrlText(hwnd_, IDC_OFFSET_X, std::to_wstring(val));
        updating_ui_ = false;
        UpdateDirtyState();
        BuildHits();
        Invalidate();
    }
}

void SettingsDialog::HandleHitClick(const HitItem& item) {
    if (!item.enabled) return;
    switch (item.kind) {
        case HitKind::WinMin:
            ShowWindow(hwnd_, SW_MINIMIZE);
            return;
        case HitKind::WinClose:
        case HitKind::BtnCancel:
            Close();
            return;
        case HitKind::NavItem:
            if (active_tab_ != item.index) {
                SyncDraftFromEdits();
                active_tab_ = item.index;
                focused_edit_id_ = 0;
                BuildHits();
                LayoutEditControls();
                SetFocus(hwnd_);
                Invalidate();
            }
            return;
        case HitKind::ThemeSeg:
            if (item.index == 0) draft_.ui_theme = UiTheme::Dark;
            else if (item.index == 1) draft_.ui_theme = UiTheme::Light;
            else draft_.ui_theme = UiTheme::Auto;
            ApplyThemeFromDraft();
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::StyleCard:
            draft_.visual_style = (item.index == 0) ? VisualStyle::Card : VisualStyle::Transparent;
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::MonModeSeg:
            SetMonitorModePreset(static_cast<MonitorMode>(item.index));
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::MonRow:
            if (item.index >= 0 && item.index < static_cast<int>(monitors_.size())) {
                ToggleMonitor(monitors_[item.index]);
                UpdateDirtyState();
                BuildHits();
                Invalidate();
            }
            return;
        case HitKind::LocModeSeg:
            draft_.location_mode = (item.index == 0) ? LocationMode::AutoIp : LocationMode::Manual;
            UpdateDirtyState();
            BuildHits();
            LayoutEditControls();
            Invalidate();
            return;
        case HitKind::BtnSearch:
            StartCitySearch();
            return;
        case HitKind::ProviderCard:
            if (item.index == 0) draft_.provider = WeatherProvider::Msn;
            else if (item.index == 1) draft_.provider = WeatherProvider::OpenMeteo;
            else draft_.provider = WeatherProvider::QWeather;
            UpdateDirtyState();
            BuildHits();
            LayoutEditControls();
            Invalidate();
            return;
        case HitKind::BtnToggleKey:
            reveal_key_ = !reveal_key_;
            LayoutEditControls();
            Invalidate();
            return;
        case HitKind::RefreshPill:
            if (item.index >= 0 && item.index < static_cast<int>(std::size(kRefreshOptions))) {
                draft_.refresh_minutes = kRefreshOptions[item.index];
                UpdateDirtyState();
                BuildHits();
                Invalidate();
            }
            return;
        case HitKind::UnitSeg:
            draft_.use_fahrenheit = (item.index == 1);
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::WebCard:
            draft_.web_target = static_cast<WebTarget>(item.index);
            UpdateDirtyState();
            BuildHits();
            LayoutEditControls();
            Invalidate();
            return;
        case HitKind::ToggleTray:
            draft_.show_tray_icon = !draft_.show_tray_icon;
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::ToggleAutostart:
            draft_.auto_start = !draft_.auto_start;
            UpdateDirtyState();
            BuildHits();
            Invalidate();
            return;
        case HitKind::BtnOpenConfig:
            OpenConfigFolder();
            return;
        case HitKind::BtnApply:
            ApplyChanges(false);
            return;
        case HitKind::BtnOk:
            ApplyChanges(true);
            return;
        default:
            return;
    }
}

void SettingsDialog::StartCitySearch() {
    if (searching_) return;
    SyncDraftFromEdits();
    std::wstring query = draft_.city_name;
    if (query.empty()) {
        search_status_ = L"请先输入城市名称";
        search_status_kind_ = -1;
        Invalidate();
        return;
    }
    searching_ = true;
    search_status_ = L"正在搜索城市…";
    search_status_kind_ = 0;
    BuildHits();
    Invalidate();

    HWND target = hwnd_;
    auto guard = search_state_;
    std::thread([target, guard, query]() {
        auto* payload = new SearchResultPayload();
        payload->results = SearchCity(query, payload->error, nullptr);
        if (guard && guard->alive.load() && IsWindow(target)) {
            if (!PostMessageW(target, WM_APP_SEARCH_DONE, 0, reinterpret_cast<LPARAM>(payload))) {
                delete payload;
            }
        } else {
            delete payload;
        }
    }).detach();
}

void SettingsDialog::OpenConfigFolder() {
    std::wstring path = GetConfigFilePath();
    std::wstring args = L"/select,\"" + path + L"\"";
    ShellExecuteW(hwnd_, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

void SettingsDialog::ApplyChanges(bool close_after) {
    SyncDraftFromEdits();
    AppConfig next = draft_;
    ClampConfig(next);
    bool force_relocate = (next.location_mode == LocationMode::AutoIp &&
                           initial_cfg_.location_mode != LocationMode::AutoIp);
    initial_cfg_ = next;
    draft_ = next;
    dirty_ = false;
    footer_status_ = L"更改已应用";
    footer_status_kind_ = 1;
    if (on_apply_) {
        on_apply_(next, force_relocate);
    }
    if (close_after) {
        Close();
    } else if (hwnd_) {
        PopulateEditsFromDraft();
        BuildHits();
        Invalidate();
    }
}

void SettingsDialog::Invalidate() {
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// ---------------------------------------------------------------------------
// Drawing helpers

void SettingsDialog::DrawCard(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc, const wchar_t* title) {
    ComPtr<ID2D1SolidColorBrush> bg, bd, tb;
    rt->CreateSolidColorBrush(p.card_bg, bg.GetAddressOf());
    rt->CreateSolidColorBrush(p.card_border, bd.GetAddressOf());
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, 10.0f, 10.0f);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                               10.0f, 10.0f),
                             bd.Get(), 1.0f);
    if (title) {
        rt->CreateSolidColorBrush(p.text1, tb.GetAddressOf());
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD), title,
                       D2D1::RectF(rc.left + 16.0f, rc.top + 12.0f, rc.right - 16.0f, rc.top + 32.0f), tb.Get());
    }
}

void SettingsDialog::DrawSegmented(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                                   const wchar_t* const* labels, int count, int active, HitKind kind, bool enabled) {
    ComPtr<ID2D1SolidColorBrush> bg, fg, bd;
    rt->CreateSolidColorBrush(p.seg_bg, bg.GetAddressOf());
    rt->CreateSolidColorBrush(p.text2, fg.GetAddressOf());
    rt->CreateSolidColorBrush(p.card_border, bd.GetAddressOf());
    rt->FillRoundedRectangle(D2D1::RoundedRect(rc, 7.0f, 7.0f), bg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                               7.0f, 7.0f),
                             bd.Get(), 1.0f);

    float sw = (rc.right - rc.left - 6.0f) / static_cast<float>(count);
    for (int i = 0; i < count; ++i) {
        D2D1_RECT_F seg = D2D1::RectF(rc.left + 3.0f + i * sw, rc.top + 3.0f,
                                      rc.left + 3.0f + (i + 1) * sw, rc.bottom - 3.0f);
        bool is_sel = (i == active);
        bool hot = enabled && IsHot(kind, i);
        if (is_sel) {
            bg->SetColor(p.seg_active);
            rt->FillRoundedRectangle(D2D1::RoundedRect(seg, 5.0f, 5.0f), bg.Get());
            if (light_) {
                bd->SetColor(Rgba(0, 0, 0, 0.08f));
                rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(seg.left + 0.5f, seg.top + 0.5f,
                                                                       seg.right - 0.5f, seg.bottom - 0.5f),
                                                           5.0f, 5.0f),
                                         bd.Get(), 1.0f);
            }
        } else if (hot) {
            bg->SetColor(p.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(seg, 5.0f, 5.0f), bg.Get());
        }
        fg->SetColor(!enabled ? p.text3 : (is_sel ? p.text1 : p.text2));
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f, is_sel ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                                     DWRITE_TEXT_ALIGNMENT_CENTER),
                       labels[i], seg, fg.Get());
    }
}

void SettingsDialog::DrawInputFrame(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                                    int edit_id, bool enabled, const wchar_t* preview_text, bool masked) {
    bool focused = enabled && (focused_edit_id_ == edit_id);
    ComPtr<ID2D1SolidColorBrush> bg, bd;
    rt->CreateSolidColorBrush(enabled ? p.input_bg : p.input_disabled_bg, bg.GetAddressOf());
    rt->CreateSolidColorBrush(focused ? p.accent : p.input_border, bd.GetAddressOf());
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, 6.0f, 6.0f);
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                               6.0f, 6.0f),
                             bd.Get(), focused ? 1.5f : 1.0f);
    if (preview_mode_ && preview_text) {
        std::wstring show = masked && preview_text[0] ? std::wstring(std::min<size_t>(12, wcslen(preview_text)), L'•') : preview_text;
        ComPtr<ID2D1SolidColorBrush> fg;
        rt->CreateSolidColorBrush(enabled ? (show.empty() ? p.text3 : p.text1) : p.text3, fg.GetAddressOf());
        if (edit_id == IDC_OFFSET_X) {
            ui::DrawTextIn(rt, fmts_.Get(num_font_, 12.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER),
                           show, rc, fg.Get());
        } else {
            ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f), show,
                           D2D1::RectF(rc.left + 10.0f, rc.top, rc.right - 10.0f, rc.bottom), fg.Get());
        }
    }
}

void SettingsDialog::DrawButton(ID2D1RenderTarget* rt, const Palette& p, const D2D1_RECT_F& rc,
                                const wchar_t* text, HitKind kind, int index, bool primary, bool subtle, bool enabled) {
    bool hot = enabled && IsHot(kind, index);
    bool down = enabled && IsPressed(kind, index);
    D2D1_COLOR_F fill{};
    D2D1_COLOR_F stroke{};
    D2D1_COLOR_F ink{};
    bool has_border = false;

    if (primary) {
        fill = !enabled ? WithAlpha(p.accent, 0.35f) : (down ? p.accent_press : (hot ? p.accent_hover : p.accent));
        ink = !enabled ? WithAlpha(Rgba(255, 255, 255), 0.55f) : Rgba(255, 255, 255);
    } else if (subtle) {
        fill = down ? p.press : (hot ? p.hover : Rgba(0, 0, 0, 0.0f));
        ink = !enabled ? p.text3 : (hot ? p.text1 : p.text2);
    } else {
        fill = down ? p.press : (hot ? p.hover : p.card_bg);
        stroke = p.input_border;
        ink = !enabled ? p.text3 : p.text1;
        has_border = true;
    }

    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(fill, b.GetAddressOf());
    rt->FillRoundedRectangle(D2D1::RoundedRect(rc, 6.0f, 6.0f), b.Get());
    if (has_border) {
        b->SetColor(stroke);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                                   6.0f, 6.0f),
                                 b.Get(), 1.0f);
    }
    b->SetColor(ink);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, primary ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                                 DWRITE_TEXT_ALIGNMENT_CENTER),
                   text, rc, b.Get());
}

void SettingsDialog::DrawToggle(ID2D1RenderTarget* rt, const Palette& p, float right_x, float center_y, bool on, bool hot) {
    const float w = 44.0f, h = 24.0f;
    D2D1_RECT_F rc = D2D1::RectF(right_x - w, center_y - h * 0.5f, right_x, center_y + h * 0.5f);
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(on ? (hot ? p.accent_hover : p.accent) : p.seg_bg, b.GetAddressOf());
    rt->FillRoundedRectangle(D2D1::RoundedRect(rc, h * 0.5f, h * 0.5f), b.Get());
    if (!on) {
        b->SetColor(hot ? p.text3 : p.input_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                                   h * 0.5f, h * 0.5f),
                                 b.Get(), 1.2f);
    }
    float kx = on ? (rc.right - 12.0f) : (rc.left + 12.0f);
    b->SetColor(on ? Rgba(255, 255, 255) : (light_ ? Rgba(120, 128, 144) : Rgba(175, 182, 198)));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, center_y), 8.2f, 8.2f), b.Get());
}

void SettingsDialog::DrawCheck(ID2D1RenderTarget* rt, const Palette& p, float x, float y, float sz, bool checked) {
    ComPtr<ID2D1SolidColorBrush> b;
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + sz, y + sz), 5.0f, 5.0f);
    if (checked) {
        rt->CreateSolidColorBrush(p.accent, b.GetAddressOf());
        rt->FillRoundedRectangle(rr, b.Get());
        auto round = MakeRoundStroke(renderer_.factory());
        b->SetColor(Rgba(255, 255, 255));
        rt->DrawLine(D2D1::Point2F(x + sz * 0.24f, y + sz * 0.52f),
                     D2D1::Point2F(x + sz * 0.44f, y + sz * 0.72f), b.Get(), 1.9f, round.Get());
        rt->DrawLine(D2D1::Point2F(x + sz * 0.44f, y + sz * 0.72f),
                     D2D1::Point2F(x + sz * 0.78f, y + sz * 0.30f), b.Get(), 1.9f, round.Get());
    } else {
        rt->CreateSolidColorBrush(p.input_border, b.GetAddressOf());
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + 0.6f, y + 0.6f, x + sz - 0.6f, y + sz - 0.6f), 5.0f, 5.0f),
                                 b.Get(), 1.2f);
    }
}

void SettingsDialog::DrawNavIcon(ID2D1RenderTarget* rt, int index, float cx, float cy, ID2D1Brush* brush) {
    ID2D1Factory* f = renderer_.factory();
    auto round = MakeRoundStroke(f);
    ComPtr<ID2D1PathGeometry> g;
    f->CreatePathGeometry(g.GetAddressOf());
    ComPtr<ID2D1GeometrySink> s;
    if (!g || FAILED(g->Open(s.GetAddressOf()))) return;
    const float w = 1.4f;
    switch (index) {
        case 0: // Monitor
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(cx - 7.0f, cy - 5.5f, cx + 7.0f, cy + 3.5f), 1.8f, 1.8f), brush, w);
            s->BeginFigure(D2D1::Point2F(cx, cy + 3.5f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(cx, cy + 6.5f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            s->BeginFigure(D2D1::Point2F(cx - 4.0f, cy + 6.5f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(cx + 4.0f, cy + 6.5f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            break;
        case 1: // Map pin
            s->BeginFigure(D2D1::Point2F(cx, cy + 7.0f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(cx - 4.6f, cy + 1.0f));
            s->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + 4.6f, cy + 1.0f), D2D1::SizeF(5.2f, 5.2f), 0.0f,
                                       D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 1.5f), 2.0f, 2.0f), brush, w);
            break;
        case 2: // Refresh arc
            {
                const float r = 5.6f;
                const float a0 = 20.0f * kPi / 180.0f;
                const float a1 = 310.0f * kPi / 180.0f;
                D2D1_POINT_2F p0{cx + r * std::cos(a0), cy + r * std::sin(a0)};
                D2D1_POINT_2F p1{cx + r * std::cos(a1), cy + r * std::sin(a1)};
                s->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(r, r), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
                const float ta = 40.0f * kPi / 180.0f;
                const float bx = -std::cos(ta), by = -std::sin(ta);
                const float nx = -std::sin(ta), ny = std::cos(ta);
                s->BeginFigure(D2D1::Point2F(p1.x + 3.4f * bx + 2.6f * nx, p1.y + 3.4f * by + 2.6f * ny), D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddLine(p1);
                s->AddLine(D2D1::Point2F(p1.x + 3.4f * bx - 2.6f * nx, p1.y + 3.4f * by - 2.6f * ny));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
            }
            break;
        case 3: // Gear
            for (int i = 0; i < 8; ++i) {
                float a = i * kPi / 4.0f;
                s->BeginFigure(D2D1::Point2F(cx + 4.8f * std::cos(a), cy + 4.8f * std::sin(a)), D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddLine(D2D1::Point2F(cx + 6.9f * std::cos(a), cy + 6.9f * std::sin(a)));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
            }
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.4f, 4.4f), brush, w);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.7f, 1.7f), brush, w);
            break;
    }
    s->Close();
    rt->DrawGeometry(g.Get(), brush, w, round.Get());
}

void SettingsDialog::DrawEyeIcon(ID2D1RenderTarget* rt, float cx, float cy, bool revealed, ID2D1Brush* brush) {
    ID2D1Factory* f = renderer_.factory();
    auto round = MakeRoundStroke(f);
    ComPtr<ID2D1PathGeometry> g;
    f->CreatePathGeometry(g.GetAddressOf());
    ComPtr<ID2D1GeometrySink> s;
    if (!g || FAILED(g->Open(s.GetAddressOf()))) return;
    s->BeginFigure(D2D1::Point2F(cx - 7.0f, cy), D2D1_FIGURE_BEGIN_HOLLOW);
    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx - 3.5f, cy - 4.8f), D2D1::Point2F(cx + 3.5f, cy - 4.8f),
                                     D2D1::Point2F(cx + 7.0f, cy)));
    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx + 3.5f, cy + 4.8f), D2D1::Point2F(cx - 3.5f, cy + 4.8f),
                                     D2D1::Point2F(cx - 7.0f, cy)));
    s->EndFigure(D2D1_FIGURE_END_OPEN);
    if (!revealed) {
        s->BeginFigure(D2D1::Point2F(cx - 5.5f, cy + 5.2f), D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddLine(D2D1::Point2F(cx + 5.5f, cy - 5.2f));
        s->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    s->Close();
    rt->DrawGeometry(g.Get(), brush, 1.3f, round.Get());
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.9f, 1.9f), brush);
}

// ---------------------------------------------------------------------------
// Painting

void SettingsDialog::Paint(ID2D1RenderTarget* rt, bool for_preview) {
    preview_mode_ = for_preview;
    EnsureFonts();
    const Palette p = GetPalette();

    ComPtr<ID2D1SolidColorBrush> bg, div;
    rt->CreateSolidColorBrush(p.window_bg, bg.GetAddressOf());
    rt->FillRectangle(D2D1::RectF(0, 0, kWinW, kWinH), bg.Get());

    PaintSidebar(rt, p);
    PaintTitleBar(rt, p);

    switch (active_tab_) {
        case 0: PaintTabDisplay(rt, p); break;
        case 1: PaintTabLocation(rt, p); break;
        case 2: PaintTabRefresh(rt, p); break;
        case 3: PaintTabGeneral(rt, p); break;
    }

    PaintFooter(rt, p);

    // Subtle 1px outer frame border for crisp edge separation on dark/light wallpapers
    rt->CreateSolidColorBrush(p.card_border, div.GetAddressOf());
    rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, kWinW - 0.5f, kWinH - 0.5f), div.Get(), 1.0f);
    preview_mode_ = false;
}

void SettingsDialog::PaintSidebar(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.sidebar_bg, b.GetAddressOf());
    rt->FillRectangle(D2D1::RectF(0, 0, kSidebarW, kWinH), b.Get());

    // Vertical divider
    b->SetColor(p.divider);
    rt->DrawLine(D2D1::Point2F(kSidebarW - 0.5f, 0), D2D1::Point2F(kSidebarW - 0.5f, kWinH), b.Get(), 1.0f);

    // Brand badge
    D2D1_RECT_F badge = D2D1::RectF(15.0f, 24.0f, 49.0f, 58.0f);
    D2D1_GRADIENT_STOP stops[] = {
        {0.0f, Rgba(56, 152, 255)},
        {1.0f, Rgba(28, 98, 224)}
    };
    auto gb = ui::MakeLinearBrush(rt, D2D1::Point2F(badge.left, badge.top), D2D1::Point2F(badge.right, badge.bottom), stops, 2);
    if (gb) rt->FillRoundedRectangle(D2D1::RoundedRect(badge, 9.0f, 9.0f), gb.Get());
    renderer_.DrawWeatherIcon(rt, WeatherIcon::PartlyCloudyDay, 32.0f, 41.0f, 11.5f, false);

    b->SetColor(p.text1);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD), L"TaskbarWeather",
                   D2D1::RectF(56.0f, 23.0f, kSidebarW - 8.0f, 42.0f), b.Get());
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.0f), L"任务栏天气组件",
                   D2D1::RectF(56.0f, 42.0f, kSidebarW - 8.0f, 58.0f), b.Get());

    // Navigation items
    for (int i = 0; i < 4; ++i) {
        float ny = 92.0f + i * 42.0f;
        D2D1_RECT_F nr = D2D1::RectF(12.0f, ny, kSidebarW - 12.0f, ny + 36.0f);
        bool active = (i == active_tab_);
        bool hot = IsHot(HitKind::NavItem, i);
        if (active) {
            b->SetColor(p.accent_soft);
            rt->FillRoundedRectangle(D2D1::RoundedRect(nr, 7.0f, 7.0f), b.Get());
            b->SetColor(p.accent);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(12.0f, ny + 9.0f, 15.0f, ny + 27.0f), 1.5f, 1.5f), b.Get());
        } else if (hot) {
            b->SetColor(p.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(nr, 7.0f, 7.0f), b.Get());
        }
        b->SetColor(active ? p.accent : p.text2);
        DrawNavIcon(rt, i, 31.0f, ny + 18.0f, b.Get());
        b->SetColor(active ? p.text1 : p.text2);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 13.0f, active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR),
                       kNavTitles[i], D2D1::RectF(48.0f, ny, nr.right - 8.0f, ny + 36.0f), b.Get());
    }

    // Footer version label in sidebar
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(num_font_, 11.0f), L"v2.0 · Direct2D",
                   D2D1::RectF(20.0f, kWinH - 36.0f, kSidebarW - 12.0f, kWinH - 16.0f), b.Get());
}

void SettingsDialog::PaintTitleBar(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text1, b.GetAddressOf());

    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 17.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), kNavTitles[active_tab_],
                   D2D1::RectF(kContentX, 9.0f, kWinW - 110.0f, 33.0f), b.Get());
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f), kPageSubtitles[active_tab_],
                   D2D1::RectF(kContentX, 33.0f, kWinW - 110.0f, 51.0f), b.Get());

    // Minimize button
    D2D1_RECT_F min_rc = D2D1::RectF(kWinW - 92.0f, 0.0f, kWinW - 46.0f, 36.0f);
    if (IsHot(HitKind::WinMin)) {
        b->SetColor(IsPressed(HitKind::WinMin) ? p.press : p.hover);
        rt->FillRectangle(min_rc, b.Get());
    }
    b->SetColor(IsHot(HitKind::WinMin) ? p.text1 : p.text2);
    rt->DrawLine(D2D1::Point2F(min_rc.left + 17.5f, 18.5f), D2D1::Point2F(min_rc.right - 17.5f, 18.5f), b.Get(), 1.2f);

    // Close button
    D2D1_RECT_F cls_rc = D2D1::RectF(kWinW - 46.0f, 0.0f, kWinW, 36.0f);
    bool cls_hot = IsHot(HitKind::WinClose);
    if (cls_hot) {
        b->SetColor(IsPressed(HitKind::WinClose) ? Rgba(185, 42, 48) : p.close_hover);
        rt->FillRectangle(cls_rc, b.Get());
    }
    b->SetColor(cls_hot ? Rgba(255, 255, 255) : p.text2);
    float ccx = (cls_rc.left + cls_rc.right) * 0.5f;
    float ccy = (cls_rc.top + cls_rc.bottom) * 0.5f;
    rt->DrawLine(D2D1::Point2F(ccx - 5.0f, ccy - 5.0f), D2D1::Point2F(ccx + 5.0f, ccy + 5.0f), b.Get(), 1.2f);
    rt->DrawLine(D2D1::Point2F(ccx + 5.0f, ccy - 5.0f), D2D1::Point2F(ccx - 5.0f, ccy + 5.0f), b.Get(), 1.2f);
}

void SettingsDialog::PaintFooter(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.divider, b.GetAddressOf());
    rt->DrawLine(D2D1::Point2F(kSidebarW, kFooterTop + 0.5f), D2D1::Point2F(kWinW, kFooterTop + 0.5f), b.Get(), 1.0f);

    std::wstring st = footer_status_;
    D2D1_COLOR_F st_col = p.ok;
    if (st.empty() && dirty_) {
        st = L"● 有未保存的更改";
        st_col = p.accent;
    }
    if (!st.empty()) {
        b->SetColor(st_col);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f), st,
                       D2D1::RectF(kContentX, kFooterTop, 480.0f, kWinH), b.Get());
    }

    DrawButton(rt, p, D2D1::RectF(492.0f, kFooterTop + 13.0f, 564.0f, kFooterTop + 45.0f), L"取消", HitKind::BtnCancel, 0, false, true);
    DrawButton(rt, p, D2D1::RectF(574.0f, kFooterTop + 13.0f, 646.0f, kFooterTop + 45.0f), L"应用", HitKind::BtnApply, 0, false, false, dirty_);
    DrawButton(rt, p, D2D1::RectF(656.0f, kFooterTop + 13.0f, kContentR, kFooterTop + 45.0f), L"确定", HitKind::BtnOk, 0, true, false);
}

void SettingsDialog::PaintTabDisplay(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text2, b.GetAddressOf());

    // Card 1: Theme & Widget Style
    DrawCard(rt, p, D2D1::RectF(kContentX, 58.0f, kContentR, 266.0f), L"界面主题与任务栏样式");

    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"弹窗与设置主题",
                   D2D1::RectF(kInnerX, 96.0f, 440.0f, 128.0f), b.Get());
    static const wchar_t* kThemeLabels[] = {L"深色", L"浅色", L"跟随系统"};
    int theme_idx = (draft_.ui_theme == UiTheme::Dark) ? 0 : (draft_.ui_theme == UiTheme::Light ? 1 : 2);
    DrawSegmented(rt, p, D2D1::RectF(452.0f, 96.0f, kInnerR, 128.0f), kThemeLabels, 3, theme_idx, HitKind::ThemeSeg);

    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"任务栏组件样式",
                   D2D1::RectF(kInnerX, 146.0f, 360.0f, 168.0f), b.Get());
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.0f), L"实时贴合 Win11 任务栏",
                   D2D1::RectF(kInnerX, 168.0f, 360.0f, 186.0f), b.Get());

    // Visual style preview cards
    struct StyleOpt { D2D1_RECT_F rc; const wchar_t* title; bool card; int idx; };
    StyleOpt opts[2] = {
        {D2D1::RectF(368.0f, 138.0f, 538.0f, 212.0f), L"柔和圆角卡片", true, 0},
        {D2D1::RectF(548.0f, 138.0f, kInnerR, 212.0f), L"纯透明 · 悬停高亮", false, 1},
    };
    for (const auto& o : opts) {
        bool sel = (o.card ? draft_.visual_style == VisualStyle::Card : draft_.visual_style == VisualStyle::Transparent);
        bool hot = IsHot(HitKind::StyleCard, o.idx);
        b->SetColor(sel ? p.accent_soft : (hot ? p.hover : p.input_bg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(o.rc, 8.0f, 8.0f), b.Get());
        b->SetColor(sel ? p.accent : p.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(o.rc.left + 0.5f, o.rc.top + 0.5f, o.rc.right - 0.5f, o.rc.bottom - 0.5f),
                                                   8.0f, 8.0f),
                                 b.Get(), sel ? 1.5f : 1.0f);

        // Mini taskbar strip preview
        D2D1_RECT_F pill = D2D1::RectF(o.rc.left + 32.0f, o.rc.top + 13.0f, o.rc.right - 32.0f, o.rc.top + 45.0f);
        if (o.card) {
            b->SetColor(light_ ? Rgba(236, 234, 228, 0.90f) : Rgba(255, 255, 255, 0.11f));
            rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 6.0f, 6.0f), b.Get());
            b->SetColor(light_ ? Rgba(0, 0, 0, 0.10f) : Rgba(255, 255, 255, 0.16f));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(pill, 6.0f, 6.0f), b.Get(), 0.8f);
        } else {
            b->SetColor(light_ ? Rgba(0, 0, 0, 0.08f) : Rgba(255, 255, 255, 0.12f));
            rt->DrawRoundedRectangle(D2D1::RoundedRect(pill, 6.0f, 6.0f), b.Get(), 0.8f);
        }
        renderer_.DrawWeatherIcon(rt, WeatherIcon::PartlyCloudyDay, pill.left + 20.0f, (pill.top + pill.bottom) * 0.5f, 8.5f, light_);
        b->SetColor(p.text1);
        ui::DrawTextIn(rt, fmts_.Get(num_font_, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), L"18°",
                       D2D1::RectF(pill.left + 34.0f, pill.top + 2.0f, pill.right - 6.0f, pill.top + 17.0f), b.Get());
        b->SetColor(p.text2);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 9.5f), L"多云",
                       D2D1::RectF(pill.left + 34.0f, pill.top + 15.0f, pill.right - 6.0f, pill.bottom - 2.0f), b.Get());

        b->SetColor(sel ? p.text1 : p.text2);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f, sel ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                                     DWRITE_TEXT_ALIGNMENT_CENTER),
                       o.title, D2D1::RectF(o.rc.left, o.rc.top + 48.0f, o.rc.right, o.rc.bottom - 4.0f), b.Get());
    }

    // Offset slider row
    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"左侧偏移量",
                   D2D1::RectF(kInnerX, 224.0f, 330.0f, 252.0f), b.Get());

    float t = std::clamp((draft_.offset_x - kSliderMin) / (kSliderMax - kSliderMin), 0.0f, 1.0f);
    float kx = kSliderL + t * (kSliderR - kSliderL);
    b->SetColor(p.seg_bg);
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(kSliderL, kSliderY - 2.5f, kSliderR, kSliderY + 2.5f), 2.5f, 2.5f), b.Get());
    b->SetColor(p.accent);
    rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(kSliderL, kSliderY - 2.5f, kx, kSliderY + 2.5f), 2.5f, 2.5f), b.Get());
    bool s_hot = IsHot(HitKind::OffsetSlider) || dragging_slider_;
    float kr = s_hot ? 8.2f : 7.2f;
    b->SetColor(Rgba(255, 255, 255));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, kSliderY), kr, kr), b.Get());
    b->SetColor(light_ ? Rgba(0, 0, 0, 0.16f) : Rgba(0, 0, 0, 0.25f));
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(kx, kSliderY), kr, kr), b.Get(), 1.0f);
    b->SetColor(p.accent);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, kSliderY), s_hot ? 4.4f : 3.6f, s_hot ? 4.4f : 3.6f), b.Get());

    std::wstring ox_str = std::to_wstring(draft_.offset_x);
    DrawInputFrame(rt, p, RectOffsetX(), IDC_OFFSET_X, true, ox_str.c_str());
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(num_font_, 12.0f), L"px",
                   D2D1::RectF(698.0f, 224.0f, kInnerR, 252.0f), b.Get());

    // Card 2: Multi-monitor display
    DrawCard(rt, p, D2D1::RectF(kContentX, 278.0f, kContentR, 488.0f), L"多显示器显示位置");
    static const wchar_t* kMonLabels[] = {L"仅副屏", L"仅主屏", L"全部", L"自定义"};
    DrawSegmented(rt, p, D2D1::RectF(418.0f, 290.0f, kInnerR, 320.0f), kMonLabels, 4,
                  static_cast<int>(draft_.monitor_mode), HitKind::MonModeSeg);

    if (monitors_.empty()) {
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER),
                       L"未检测到显示器", D2D1::RectF(kInnerX, kMonListTop, kInnerR, kMonListTop + 80.0f), b.Get());
    } else {
        int visible = std::min(kMonVisibleRows, std::max(0, static_cast<int>(monitors_.size()) - mon_scroll_));
        for (int i = 0; i < visible; ++i) {
            const int idx = mon_scroll_ + i;
            const auto& m = monitors_[idx];
            float ry = kMonListTop + i * kMonRowH;
            D2D1_RECT_F rr = D2D1::RectF(kInnerX, ry, kInnerR, ry + kMonRowH - 2.0f);
            bool checked = IsMonitorChecked(m);
            bool hot = IsHot(HitKind::MonRow, idx);

            b->SetColor(hot ? p.hover : (checked ? WithAlpha(p.accent, light_ ? 0.06f : 0.08f) : p.input_bg));
            rt->FillRoundedRectangle(D2D1::RoundedRect(rr, 7.0f, 7.0f), b.Get());
            b->SetColor(checked ? WithAlpha(p.accent, 0.30f) : p.card_border);
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rr.left + 0.5f, rr.top + 0.5f, rr.right - 0.5f, rr.bottom - 0.5f),
                                                       7.0f, 7.0f),
                                     b.Get(), 1.0f);

            DrawCheck(rt, p, rr.left + 11.0f, ry + 8.0f, 18.0f, checked);

            // Primary / secondary pill badge
            D2D1_RECT_F badge = D2D1::RectF(rr.left + 38.0f, ry + 8.0f, rr.left + 64.0f, ry + 26.0f);
            b->SetColor(m.is_primary ? p.accent_soft : p.seg_bg);
            rt->FillRoundedRectangle(D2D1::RoundedRect(badge, 4.0f, 4.0f), b.Get());
            b->SetColor(m.is_primary ? p.accent : p.text2);
            ui::DrawTextIn(rt, fmts_.Get(ui_font_, 10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER),
                           m.is_primary ? L"主" : L"副", badge, b.Get());

            b->SetColor(p.text1);
            ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), m.friendly_name,
                           D2D1::RectF(rr.left + 72.0f, ry, rr.right - 135.0f, ry + kMonRowH - 2.0f), b.Get());

            int mw = m.monitor_rect.right - m.monitor_rect.left;
            int mh = m.monitor_rect.bottom - m.monitor_rect.top;
            int scale_pct = static_cast<int>((m.dpi * 100 + 48) / 96);
            wchar_t info[64]{};
            std::swprintf(info, ARRAYSIZE(info), L"%d×%d  ·  %d%%", mw, mh, scale_pct);
            b->SetColor(p.text3);
            ui::DrawTextIn(rt, fmts_.Get(num_font_, 11.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                           info, D2D1::RectF(rr.right - 136.0f, ry, rr.right - 12.0f, ry + kMonRowH - 2.0f), b.Get());
        }
        if (static_cast<int>(monitors_.size()) > kMonVisibleRows) {
            b->SetColor(p.text3);
            ui::DrawTextIn(rt, fmts_.Get(ui_font_, 10.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                           L"滚轮查看更多显示器", D2D1::RectF(kInnerX, 470.0f, kInnerR, 486.0f), b.Get());
        }
    }
}

void SettingsDialog::PaintTabLocation(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text2, b.GetAddressOf());

    const bool manual = (draft_.location_mode == LocationMode::Manual);
    const bool qw = (draft_.provider == WeatherProvider::QWeather);

    // Card 1: City & Location
    DrawCard(rt, p, D2D1::RectF(kContentX, 58.0f, kContentR, 260.0f), L"城市定位");
    static const wchar_t* kLocLabels[] = {L"自动 IP 定位", L"手动指定城市"};
    DrawSegmented(rt, p, D2D1::RectF(478.0f, 70.0f, kInnerR, 100.0f), kLocLabels, 2,
                  manual ? 1 : 0, HitKind::LocModeSeg);

    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f),
                   manual ? L"输入城市名点击「搜索定位」，也可直接填写经纬度坐标" : L"当前使用 IP 自动定位，无需手动配置城市坐标",
                   D2D1::RectF(kInnerX, 104.0f, kInnerR, 124.0f), b.Get());

    b->SetColor(manual ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"城市名称",
                   D2D1::RectF(kInnerX, 134.0f, 310.0f, 166.0f), b.Get());
    DrawInputFrame(rt, p, RectCity(), IDC_CITY_NAME, manual, draft_.city_name.c_str());
    DrawButton(rt, p, D2D1::RectF(626.0f, 134.0f, kInnerR, 166.0f),
               searching_ ? L"搜索中…" : L"搜索定位", HitKind::BtnSearch, 0, true, false, manual && !searching_);

    if (!search_status_.empty()) {
        b->SetColor(search_status_kind_ > 0 ? p.ok : (search_status_kind_ < 0 ? p.err : p.text3));
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f), search_status_,
                       D2D1::RectF(316.0f, 171.0f, kInnerR, 193.0f), b.Get());
    }

    b->SetColor(manual ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"纬度 (Lat)",
                   D2D1::RectF(kInnerX, 204.0f, 310.0f, 236.0f), b.Get());
    DrawInputFrame(rt, p, RectLat(), IDC_LATITUDE, manual, FormatCoord(draft_.latitude, 4).c_str());

    b->SetColor(manual ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"经度 (Lon)",
                   D2D1::RectF(488.0f, 204.0f, 566.0f, 236.0f), b.Get());
    DrawInputFrame(rt, p, RectLon(), IDC_LONGITUDE, manual, FormatCoord(draft_.longitude, 4).c_str());

    // Card 2: Weather Provider
    DrawCard(rt, p, D2D1::RectF(kContentX, 276.0f, kContentR, 478.0f), L"天气数据源");

    struct ProvOpt { D2D1_RECT_F rc; const wchar_t* title; const wchar_t* sub; int idx; WeatherProvider prov; };
    ProvOpt provs[3] = {
        {D2D1::RectF(232.0f, 314.0f, 388.0f, 374.0f), L"MSN 天气",   L"微软实况 · 推荐",   0, WeatherProvider::Msn},
        {D2D1::RectF(397.0f, 314.0f, 553.0f, 374.0f), L"Open-Meteo", L"免 Key · 开源模型", 1, WeatherProvider::OpenMeteo},
        {D2D1::RectF(562.0f, 314.0f, kInnerR, 374.0f), L"和风天气",  L"需专属 Host/Key",   2, WeatherProvider::QWeather},
    };
    for (const auto& o : provs) {
        bool sel = (draft_.provider == o.prov);
        bool hot = IsHot(HitKind::ProviderCard, o.idx);
        b->SetColor(sel ? p.accent_soft : (hot ? p.hover : p.input_bg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(o.rc, 8.0f, 8.0f), b.Get());
        b->SetColor(sel ? p.accent : p.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(o.rc.left + 0.5f, o.rc.top + 0.5f, o.rc.right - 0.5f, o.rc.bottom - 0.5f),
                                                   8.0f, 8.0f),
                                 b.Get(), sel ? 1.5f : 1.0f);

        // Radio dot on left
        float rcx = o.rc.left + 15.0f, rcy = (o.rc.top + o.rc.bottom) * 0.5f;
        b->SetColor(sel ? p.accent : p.input_border);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), 6.2f, 6.2f), b.Get(), 1.4f);
        if (sel) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), 3.1f, 3.1f), b.Get());

        b->SetColor(p.text1);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), o.title,
                       D2D1::RectF(o.rc.left + 29.0f, o.rc.top + 11.0f, o.rc.right - 8.0f, o.rc.top + 32.0f), b.Get());
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 10.5f), o.sub,
                       D2D1::RectF(o.rc.left + 29.0f, o.rc.top + 32.0f, o.rc.right - 8.0f, o.rc.bottom - 8.0f), b.Get());
    }

    b->SetColor(qw ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"API Host",
                   D2D1::RectF(kInnerX, 390.0f, 310.0f, 422.0f), b.Get());
    DrawInputFrame(rt, p, RectQwHost(), IDC_QW_HOST, qw, draft_.qweather_host.c_str());

    b->SetColor(qw ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"API Key",
                   D2D1::RectF(kInnerX, 430.0f, 310.0f, 462.0f), b.Get());
    DrawInputFrame(rt, p, RectQwKey(), IDC_QW_KEY, qw, draft_.qweather_key.c_str(), !reveal_key_);

    // Eye reveal toggle button
    D2D1_RECT_F eye = D2D1::RectF(682.0f, 430.0f, kInnerR, 462.0f);
    bool eye_hot = qw && IsHot(HitKind::BtnToggleKey);
    b->SetColor(eye_hot ? p.hover : (qw ? p.input_bg : p.input_disabled_bg));
    rt->FillRoundedRectangle(D2D1::RoundedRect(eye, 6.0f, 6.0f), b.Get());
    b->SetColor(p.input_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(eye.left + 0.5f, eye.top + 0.5f, eye.right - 0.5f, eye.bottom - 0.5f),
                                               6.0f, 6.0f),
                             b.Get(), 1.0f);
    b->SetColor(qw ? (eye_hot ? p.text1 : p.text2) : p.text3);
    DrawEyeIcon(rt, (eye.left + eye.right) * 0.5f, (eye.top + eye.bottom) * 0.5f, reveal_key_, b.Get());
}

void SettingsDialog::PaintTabRefresh(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text2, b.GetAddressOf());

    // Card 1: Refresh interval & Unit
    DrawCard(rt, p, D2D1::RectF(kContentX, 58.0f, kContentR, 214.0f), L"更新频率与温度单位");
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                   L"后台自动拉取最新天气与 24 小时 / 7 日预报",
                   D2D1::RectF(390.0f, 70.0f, kInnerR, 90.0f), b.Get());

    const float pw = 74.0f, gap = 8.0f;
    for (int i = 0; i < 6; ++i) {
        float x = kInnerX + i * (pw + gap);
        D2D1_RECT_F pr = D2D1::RectF(x, 104.0f, x + pw, 138.0f);
        bool sel = (draft_.refresh_minutes == kRefreshOptions[i]);
        bool hot = IsHot(HitKind::RefreshPill, i);
        b->SetColor(sel ? p.accent_soft : (hot ? p.hover : p.input_bg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(pr, 7.0f, 7.0f), b.Get());
        b->SetColor(sel ? p.accent : p.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pr.left + 0.5f, pr.top + 0.5f, pr.right - 0.5f, pr.bottom - 0.5f),
                                                   7.0f, 7.0f),
                                 b.Get(), sel ? 1.5f : 1.0f);
        b->SetColor(sel ? p.accent : p.text2);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f, sel ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR,
                                     DWRITE_TEXT_ALIGNMENT_CENTER),
                       kRefreshLabels[i], pr, b.Get());
    }

    b->SetColor(p.divider);
    rt->DrawLine(D2D1::Point2F(kInnerX, 154.5f), D2D1::Point2F(kInnerR, 154.5f), b.Get(), 1.0f);

    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f), L"温度显示单位",
                   D2D1::RectF(kInnerX, 166.0f, 440.0f, 198.0f), b.Get());
    static const wchar_t* kUnitLabels[] = {L"摄氏度 (°C)", L"华氏度 (°F)"};
    DrawSegmented(rt, p, D2D1::RectF(478.0f, 166.0f, kInnerR, 198.0f), kUnitLabels, 2,
                  draft_.use_fahrenheit ? 1 : 0, HitKind::UnitSeg);

    // Card 2: Click Web Target
    DrawCard(rt, p, D2D1::RectF(kContentX, 232.0f, kContentR, 456.0f), L"点击任务栏组件跳转网页");
    struct WebOpt { float x, y; const wchar_t* title; const wchar_t* sub; int idx; };
    WebOpt webs[4] = {
        {kInnerX, 272.0f, L"MSN 天气", L"中文实时预报网页（推荐）", 0},
        {480.0f,  272.0f, L"Windy",    L"交互式全球气象雷达图层", 1},
        {kInnerX, 326.0f, L"和风天气", L"打开和风提供的 fxLink 页面", 2},
        {480.0f,  326.0f, L"自定义 URL", L"支持 {lat} {lon} {city} 占位符", 3},
    };
    for (const auto& o : webs) {
        D2D1_RECT_F rc = D2D1::RectF(o.x, o.y, o.x + 238.0f, o.y + 46.0f);
        bool sel = (static_cast<int>(draft_.web_target) == o.idx);
        bool hot = IsHot(HitKind::WebCard, o.idx);
        b->SetColor(sel ? p.accent_soft : (hot ? p.hover : p.input_bg));
        rt->FillRoundedRectangle(D2D1::RoundedRect(rc, 8.0f, 8.0f), b.Get());
        b->SetColor(sel ? p.accent : p.card_border);
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rc.left + 0.5f, rc.top + 0.5f, rc.right - 0.5f, rc.bottom - 0.5f),
                                                   8.0f, 8.0f),
                                 b.Get(), sel ? 1.5f : 1.0f);

        float rcx = rc.left + 18.0f, rcy = (rc.top + rc.bottom) * 0.5f;
        b->SetColor(sel ? p.accent : p.input_border);
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), 6.2f, 6.2f), b.Get(), 1.4f);
        if (sel) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rcx, rcy), 3.1f, 3.1f), b.Get());

        b->SetColor(p.text1);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), o.title,
                       D2D1::RectF(rc.left + 32.0f, rc.top + 6.0f, rc.right - 10.0f, rc.top + 25.0f), b.Get());
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 10.5f), o.sub,
                       D2D1::RectF(rc.left + 32.0f, rc.top + 24.0f, rc.right - 10.0f, rc.bottom - 4.0f), b.Get());
    }

    const bool custom = (draft_.web_target == WebTarget::Custom);
    b->SetColor(custom ? p.text2 : p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f), L"自定义 URL 模板",
                   D2D1::RectF(kInnerX, 382.0f, kInnerR, 400.0f), b.Get());
    DrawInputFrame(rt, p, RectCustomUrl(), IDC_CUSTOM_URL, custom, draft_.custom_url.c_str());
}

void SettingsDialog::PaintTabGeneral(ID2D1RenderTarget* rt, const Palette& p) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text1, b.GetAddressOf());

    // Card 1: System integration
    DrawCard(rt, p, D2D1::RectF(kContentX, 58.0f, kContentR, 226.0f), L"系统集成");

    auto draw_row = [&](float top, const wchar_t* title, const wchar_t* sub, bool on, HitKind kind) {
        bool hot = IsHot(kind);
        if (hot) {
            b->SetColor(p.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(kInnerX - 6.0f, top + 2.0f, kInnerR + 6.0f, top + 58.0f),
                                                       7.0f, 7.0f),
                                     b.Get());
        }
        b->SetColor(p.text1);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD), title,
                       D2D1::RectF(kInnerX, top + 10.0f, kInnerR - 60.0f, top + 30.0f), b.Get());
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f), sub,
                       D2D1::RectF(kInnerX, top + 30.0f, kInnerR - 60.0f, top + 50.0f), b.Get());
        DrawToggle(rt, p, kInnerR, top + 30.0f, on, hot);
    };

    draw_row(94.0f, L"显示系统托盘图标", L"在任务栏通知区域显示图标，方便右键打开设置与手动刷新",
             draft_.show_tray_icon, HitKind::ToggleTray);
    b->SetColor(p.divider);
    rt->DrawLine(D2D1::Point2F(kInnerX, 158.5f), D2D1::Point2F(kInnerR, 158.5f), b.Get(), 1.0f);
    draw_row(162.0f, L"随 Windows 开机自启", L"登录系统后自动静默启动，后台常驻仅占用数 MB 内存",
             draft_.auto_start, HitKind::ToggleAutostart);

    // Card 2: Config file
    DrawCard(rt, p, D2D1::RectF(kContentX, 242.0f, kContentR, 362.0f), L"配置文件与便携模式");
    D2D1_RECT_F path_box = D2D1::RectF(kInnerX, 286.0f, 598.0f, 318.0f);
    b->SetColor(p.input_bg);
    rt->FillRoundedRectangle(D2D1::RoundedRect(path_box, 6.0f, 6.0f), b.Get());
    b->SetColor(p.card_border);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(path_box.left + 0.5f, path_box.top + 0.5f, path_box.right - 0.5f, path_box.bottom - 0.5f),
                                               6.0f, 6.0f),
                             b.Get(), 1.0f);
    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(num_font_, 11.5f), GetConfigFilePath(),
                   D2D1::RectF(path_box.left + 10.0f, path_box.top, path_box.right - 10.0f, path_box.bottom), b.Get());
    DrawButton(rt, p, D2D1::RectF(608.0f, 286.0f, kInnerR, 318.0f), L"打开所在目录", HitKind::BtnOpenConfig, 0, false, false);

    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f), L"提示：在程序同目录创建空文件 portable.mode 即可切换为便携模式",
                   D2D1::RectF(kInnerX, 328.0f, kInnerR, 348.0f), b.Get());

    // Card 3: About
    DrawCard(rt, p, D2D1::RectF(kContentX, 378.0f, kContentR, 470.0f), L"关于 TaskbarWeather");
    b->SetColor(p.text2);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.0f), L"原生 C++20 · Direct2D · DirectWrite · WinHTTP · 静态链接零依赖",
                   D2D1::RectF(kInnerX, 414.0f, kInnerR, 434.0f), b.Get());
    b->SetColor(p.text3);
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f), L"悬停任务栏组件查看 24 小时与 7 日详情 · 左键跳转网页 · 右键快捷菜单",
                   D2D1::RectF(kInnerX, 436.0f, kInnerR, 456.0f), b.Get());
}

bool SettingsDialog::RenderSurface(UINT dpi, bool for_preview) {
    ID2D1DCRenderTarget* rt = renderer_.dc_target();
    if (!rt) return false;
    int w_px = static_cast<int>(std::ceil(kWinW * (dpi / 96.0f)));
    int h_px = static_cast<int>(std::ceil(kWinH * (dpi / 96.0f)));
    if (!surface_.Ensure(w_px, h_px)) return false;

    RECT rc{0, 0, w_px, h_px};
    if (FAILED(rt->BindDC(surface_.dc(), &rc))) return false;
    rt->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
    rt->BeginDraw();
    Paint(rt, for_preview);
    HRESULT hr = rt->EndDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    return SUCCEEDED(hr);
}

bool SettingsDialog::RenderToPng(const wchar_t* path,
                                 UINT dpi,
                                 int tab_index,
                                 bool light_theme,
                                 const AppConfig& cfg,
                                 const std::vector<MonitorInfo>& monitors) {
    dpi_ = dpi;
    scale_ = dpi / 96.0f;
    active_tab_ = std::clamp(tab_index, 0, 3);
    light_ = light_theme;
    draft_ = cfg;
    initial_cfg_ = cfg;
    monitors_ = monitors;
    mon_scroll_ = 0;
    dirty_ = (tab_index == 0);
    search_status_ = (tab_index == 1) ? L"已定位: 北京 (39.9042, 116.4074)" : L"";
    search_status_kind_ = (tab_index == 1) ? 1 : 0;
    BuildHits();
    if (!RenderSurface(dpi, true)) return false;
    // Set opaque alpha channel for PNG output (D2D fills RGB, make sure A = 0xFF)
    auto* px = static_cast<DWORD*>(surface_.bits());
    size_t count = static_cast<size_t>(surface_.width()) * surface_.height();
    for (size_t i = 0; i < count; ++i) px[i] |= 0xFF000000u;
    return ui::SaveBgraToPng(path, surface_.bits(), surface_.width(), surface_.height(), false);
}

// ---------------------------------------------------------------------------
// Subclass & Window Procedure

LRESULT CALLBACK SettingsDialog::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                                  UINT_PTR, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<SettingsDialog*>(dwRefData);
    int id = GetDlgCtrlID(hwnd);
    switch (msg) {
        case WM_SETFOCUS:
            if (self) {
                self->focused_edit_id_ = id;
                self->Invalidate();
            }
            break;
        case WM_KILLFOCUS:
            if (self && self->focused_edit_id_ == id) {
                self->focused_edit_id_ = 0;
                self->Invalidate();
            }
            break;
        case WM_KEYDOWN:
            if (wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            if (wParam == VK_RETURN && self) {
                if (id == IDC_CITY_NAME) self->StartCitySearch();
                else self->ApplyChanges(true);
                return 0;
            }
            if (wParam == VK_ESCAPE && self) {
                self->Close();
                return 0;
            }
            break;
        case WM_CHAR:
            if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == 1 /* Ctrl+A */) {
                return 0;
            }
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, SettingsDialog::EditSubclassProc, kEditSubclassId);
            break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SettingsDialog::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsDialog* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsDialog*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsDialog::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam) return 0;
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            float y = pt.y / scale_;
            if (y >= 0.0f && y < kTitleH) {
                int hit = HitTest(pt);
                if (hit >= 0 && (hits_[hit].kind == HitKind::WinMin || hits_[hit].kind == HitKind::WinClose)) {
                    return HTCLIENT;
                }
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_CREATE:
            CreateEditControls();
            PopulateEditsFromDraft();
            BuildHits();
            LayoutEditControls();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (RenderSurface(dpi_, false)) {
                BitBlt(dc, 0, 0, surface_.width(), surface_.height(), surface_.dc(), 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            bool enabled = IsWindowEnabled(ctrl) != FALSE;
            SetTextColor(hdc, enabled ? edit_fg_col_ : edit_dis_fg_col_);
            SetBkColor(hdc, enabled ? edit_bg_col_ : edit_dis_col_);
            return reinterpret_cast<LRESULT>(enabled ? edit_bg_brush_ : edit_dis_brush_);
        }

        case WM_COMMAND:
            if (HIWORD(wParam) == EN_CHANGE && !updating_ui_) {
                int id = LOWORD(wParam);
                SyncDraftFromEdits();
                if (id == IDC_OFFSET_X) {
                    BuildHits();
                }
                Invalidate();
            }
            return 0;

        case WM_MOUSEMOVE: {
            if (!mouse_tracking_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                mouse_tracking_ = true;
            }
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (dragging_slider_) {
                UpdateSliderFromPoint(pt.x / scale_);
                return 0;
            }
            int hit = HitTest(pt);
            if (hit != hot_idx_) {
                hot_idx_ = hit;
                Invalidate();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hot_idx_ != -1) {
                hot_idx_ = -1;
                Invalidate();
            }
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                int hit = HitTest(pt);
                bool hand = (hit >= 0 && hits_[hit].enabled);
                SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            SetFocus(hwnd);
            int hit = HitTest(pt);
            pressed_idx_ = hit;
            if (hit >= 0 && hits_[hit].enabled && hits_[hit].kind == HitKind::OffsetSlider) {
                dragging_slider_ = true;
                SetCapture(hwnd);
                UpdateSliderFromPoint(pt.x / scale_);
            } else if (hit >= 0 && hits_[hit].enabled) {
                SetCapture(hwnd);
                Invalidate();
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (dragging_slider_) {
                dragging_slider_ = false;
                pressed_idx_ = -1;
                if (GetCapture() == hwnd) ReleaseCapture();
                Invalidate();
                return 0;
            }
            int hit = HitTest(pt);
            int pressed = pressed_idx_;
            pressed_idx_ = -1;
            if (GetCapture() == hwnd) ReleaseCapture();
            if (pressed >= 0 && pressed == hit && pressed < static_cast<int>(hits_.size())) {
                HitItem item = hits_[pressed];
                HandleHitClick(item);
            } else {
                Invalidate();
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (active_tab_ == 0 && static_cast<int>(monitors_.size()) > kMonVisibleRows) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                int max_scroll = static_cast<int>(monitors_.size()) - kMonVisibleRows;
                int next = std::clamp(mon_scroll_ + (delta > 0 ? -1 : 1), 0, max_scroll);
                if (next != mon_scroll_) {
                    mon_scroll_ = next;
                    BuildHits();
                    Invalidate();
                }
            }
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                Close();
                return 0;
            }
            return 0;

        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wParam);
            if (new_dpi > 0) {
                dpi_ = new_dpi;
                scale_ = dpi_ / 96.0f;
                RecreateEditFont();
                int ids[] = {IDC_OFFSET_X, IDC_CITY_NAME, IDC_LATITUDE, IDC_LONGITUDE,
                             IDC_QW_HOST, IDC_QW_KEY, IDC_CUSTOM_URL};
                for (int id : ids) {
                    if (HWND c = GetDlgItem(hwnd, id)) {
                        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
                    }
                }
                RECT* sug = reinterpret_cast<RECT*>(lParam);
                SetWindowPos(hwnd, nullptr, sug->left, sug->top, S(static_cast<int>(kWinW)), S(static_cast<int>(kWinH)),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                BuildHits();
                LayoutEditControls();
                Invalidate();
            }
            return 0;
        }

        case WM_APP_SEARCH_DONE: {
            std::unique_ptr<SearchResultPayload> payload(reinterpret_cast<SearchResultPayload*>(lParam));
            searching_ = false;
            if (payload && !payload->results.empty()) {
                const auto& first = payload->results[0];
                draft_.city_name = first.name;
                draft_.latitude = first.lat;
                draft_.longitude = first.lon;
                updating_ui_ = true;
                SetCtrlText(hwnd_, IDC_CITY_NAME, first.name);
                SetCtrlText(hwnd_, IDC_LATITUDE, FormatCoord(first.lat, 4));
                SetCtrlText(hwnd_, IDC_LONGITUDE, FormatCoord(first.lon, 4));
                updating_ui_ = false;
                UpdateDirtyState();
                std::wstring ok = L"已定位: " + first.name;
                if (!first.region.empty() && first.region != first.name) {
                    ok += L" (" + first.region + L")";
                }
                search_status_ = ok;
                search_status_kind_ = 1;
            } else {
                search_status_ = (payload && !payload->error.empty()) ? payload->error : L"未找到匹配城市";
                search_status_kind_ = -1;
            }
            BuildHits();
            Invalidate();
            return 0;
        }

        case WM_CLOSE:
            Close();
            return 0;

        case WM_DESTROY:
            if (search_state_) {
                search_state_->alive.store(false);
                search_state_.reset();
            }
            hwnd_ = nullptr;
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
