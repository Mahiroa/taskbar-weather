#include "app_controller.h"

#include "resource.h"
#include "ui_common.h"

#include <shellapi.h>

#include <algorithm>
#include <memory>

namespace {

constexpr wchar_t kControllerWndClass[] = L"TaskbarWeatherControllerClass";
constexpr UINT kGuardIntervalMs = 500;
constexpr UINT kRetryIntervalMs = 60 * 1000;

} // namespace

AppController* AppController::s_instance_ = nullptr;

AppController::AppController(HINSTANCE hInstance)
    : hInstance_(hInstance), settings_(hInstance, renderer_) {
    s_instance_ = this;
}

AppController::~AppController() {
    if (fg_hook_) {
        UnhookWinEvent(fg_hook_);
        fg_hook_ = nullptr;
    }
    worker_.Stop();
    settings_.Close();
    windows_.clear();
    if (popup_) {
        popup_->Destroy();
        popup_.reset();
    }
    tray_.Hide();
    if (hwnd_) {
        KillTimer(hwnd_, kTimerWeather);
        KillTimer(hwnd_, kTimerGuard);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (s_instance_ == this) s_instance_ = nullptr;
}

bool AppController::RegisterWindowClass(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = AppController::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kControllerWndClass;
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool AppController::Initialize() {
    config_ = LoadConfig();
    light_theme_ = IsSystemTaskbarLightTheme();
    msg_taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");

    if (!renderer_.Initialize()) {
        MessageBoxW(nullptr, L"Direct2D 初始化失败", L"TaskbarWeather", MB_ICONERROR);
        return false;
    }

    if (!RegisterWindowClass(hInstance_)) {
        std::wstring err = L"注册控制器窗口类失败 (错误码 " + std::to_wstring(GetLastError()) + L")";
        MessageBoxW(nullptr, err.c_str(), L"TaskbarWeather", MB_ICONERROR);
        return false;
    }
    // Top-level invisible window (not HWND_MESSAGE) so it receives TaskbarCreated & WM_SETTINGCHANGE
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kControllerWndClass, L"TaskbarWeatherController",
                            WS_POPUP, 0, 0, 0, 0,
                            nullptr, nullptr, hInstance_, this);
    if (!hwnd_) {
        std::wstring err = L"创建控制器窗口失败 (错误码 " + std::to_wstring(GetLastError()) + L")";
        MessageBoxW(nullptr, err.c_str(), L"TaskbarWeather", MB_ICONERROR);
        return false;
    }

    if (config_.show_tray_icon) {
        tray_.Show(hwnd_, L"TaskbarWeather — 正在加载天气...");
    }

    popup_ = std::make_unique<WeatherPopup>(hInstance_, hwnd_, renderer_);
    popup_->Create();
    popup_->SetTheme(ResolvePopupLightTheme());

    ReconcileMonitorsAndWindows();

    worker_.Start(hwnd_);
    worker_.RequestRefresh(config_, false);

    ResetWeatherTimer(false);
    SetTimer(hwnd_, kTimerGuard, kGuardIntervalMs, nullptr);

    fg_hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                               nullptr, AppController::WinEventProc,
                               0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    return true;
}

int AppController::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (settings_.IsOpen() && IsDialogMessageW(settings_.hwnd(), &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void CALLBACK AppController::WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (s_instance_ && s_instance_->hwnd_) {
        s_instance_->SyncAllWindows();
    }
}

void AppController::ReconcileMonitorsAndWindows() {
    monitors_ = EnumerateMonitors();
    bool has_secondary = false;
    for (const auto& m : monitors_) {
        if (!m.is_primary) { has_secondary = true; break; }
    }

    std::vector<const MonitorInfo*> active_monitors;
    for (const auto& m : monitors_) {
        if (ShouldShowOnMonitor(config_, m, monitors_.size(), has_secondary)) {
            active_monitors.push_back(&m);
        }
    }

    // Remove windows no longer mapped to an active monitor
    windows_.erase(
        std::remove_if(windows_.begin(), windows_.end(),
                       [&](const std::unique_ptr<WeatherWindow>& w) {
                           return std::none_of(active_monitors.begin(), active_monitors.end(),
                                               [&](const MonitorInfo* m) {
                                                   return _wcsicmp(m->stable_id.c_str(), w->monitor_id().c_str()) == 0;
                                               });
                       }),
        windows_.end());

    // Add missing windows for newly active monitors
    for (const MonitorInfo* m : active_monitors) {
        bool exists = std::any_of(windows_.begin(), windows_.end(),
                                  [&](const std::unique_ptr<WeatherWindow>& w) {
                                      return _wcsicmp(m->stable_id.c_str(), w->monitor_id().c_str()) == 0;
                                  });
        if (!exists) {
            auto win = std::make_unique<WeatherWindow>(hInstance_, hwnd_, renderer_, popup_.get());
            if (win->Create(m->stable_id)) {
                win->SetWeatherData(weather_, config_.use_fahrenheit, config_.visual_style);
                windows_.push_back(std::move(win));
            }
        }
    }

    SyncAllWindows();
    if (settings_.IsOpen()) {
        settings_.RefreshMonitors(monitors_);
    }
}

void AppController::SyncAllWindows() {
    if (windows_.empty()) return;

    bool need_reconcile = false;
    for (auto& m : monitors_) {
        if (!m.taskbar_hwnd || !IsWindow(m.taskbar_hwnd)) {
            need_reconcile = true;
            break;
        }
        RECT rc{};
        GetWindowRect(m.taskbar_hwnd, &rc);
        m.taskbar_rect = rc;
        m.taskbar_visible = IsWindowVisible(m.taskbar_hwnd) && (rc.right - rc.left >= 50) && (rc.bottom - rc.top >= 16);
    }
    if (need_reconcile) {
        monitors_ = EnumerateMonitors();
    }

    for (auto& win : windows_) {
        const MonitorInfo* match = nullptr;
        for (const auto& m : monitors_) {
            if (_wcsicmp(m.stable_id.c_str(), win->monitor_id().c_str()) == 0) {
                match = &m;
                break;
            }
        }
        if (match) {
            bool fs = IsMonitorInFullscreen(*match);
            win->Sync(*match, config_.offset_x, light_theme_, app_visible_, fs);
        }
    }
}

void AppController::ResetWeatherTimer(bool fast_retry) {
    if (!hwnd_) return;
    KillTimer(hwnd_, kTimerWeather);
    UINT interval = fast_retry
        ? kRetryIntervalMs
        : static_cast<UINT>(std::clamp(config_.refresh_minutes, 5, 120) * 60 * 1000);
    SetTimer(hwnd_, kTimerWeather, interval, nullptr);
}

void AppController::UpdateTrayTooltip() {
    if (!tray_.visible()) return;
    if (!weather_.valid) {
        tray_.UpdateTooltip(weather_.error_message.empty()
                                ? L"TaskbarWeather — 加载中..."
                                : L"TaskbarWeather — " + weather_.error_message);
        return;
    }
    std::wstring tip = L"TaskbarWeather";
    if (!weather_.city.empty()) tip += L" · " + weather_.city;
    tip += L" " + FormatTemp(weather_.temp_c, config_.use_fahrenheit) + L" " + weather_.condition_text;
    tray_.UpdateTooltip(tip);
}

void AppController::ShowContextMenu(POINT pt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, IDM_REFRESH, L"立即刷新天气");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_WEB, L"打开天气预报网页");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_SETTINGS, L"设置...");
    AppendMenuW(menu, MF_STRING | (app_visible_ ? MF_CHECKED : 0), IDM_TOGGLE_VISIBLE, L"显示任务栏天气");
    AppendMenuW(menu, MF_STRING | (config_.auto_start ? MF_CHECKED : 0), IDM_AUTO_START, L"开机自动启动");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出");

    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

bool AppController::ResolvePopupLightTheme() const {
    if (config_.ui_theme == UiTheme::Light) return true;
    if (config_.ui_theme == UiTheme::Dark) return false;
    return light_theme_;
}

bool AppController::ResolveSettingsLightTheme() const {
    if (config_.ui_theme == UiTheme::Light) return true;
    if (config_.ui_theme == UiTheme::Dark) return false;
    return ui::IsAppsLightTheme();
}

void AppController::ApplyNewConfig(const AppConfig& new_cfg, bool force_relocate) {
    const bool need_fetch =
        force_relocate ||
        new_cfg.provider != config_.provider ||
        new_cfg.location_mode != config_.location_mode ||
        new_cfg.city_name != config_.city_name ||
        new_cfg.latitude != config_.latitude ||
        new_cfg.longitude != config_.longitude ||
        new_cfg.qweather_host != config_.qweather_host ||
        new_cfg.qweather_key != config_.qweather_key;

    if (new_cfg.auto_start != config_.auto_start) {
        SetAutoStartEnabled(new_cfg.auto_start);
    }

    config_ = new_cfg;
    config_.auto_start = IsAutoStartEnabled();
    SaveConfig(config_);

    if (config_.show_tray_icon) {
        if (!tray_.visible()) tray_.Show(hwnd_, L"TaskbarWeather");
        UpdateTrayTooltip();
    } else {
        tray_.Hide();
    }

    if (weather_.valid) {
        weather_.web_url = BuildWeatherWebUrl(config_, weather_);
    }
    if (popup_) {
        popup_->SetTheme(ResolvePopupLightTheme());
        popup_->SetData(weather_, config_.use_fahrenheit);
    }
    settings_.SetTheme(ResolveSettingsLightTheme());
    for (auto& win : windows_) {
        win->SetWeatherData(weather_, config_.use_fahrenheit, config_.visual_style);
    }

    ReconcileMonitorsAndWindows();
    ResetWeatherTimer(false);
    if (need_fetch) {
        if (popup_) popup_->SetRefreshing(true);
        worker_.RequestRefresh(config_, force_relocate);
    }
}

LRESULT CALLBACK AppController::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<AppController*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT AppController::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg_taskbar_created_ != 0 && msg == msg_taskbar_created_) {
        if (config_.show_tray_icon) {
            tray_.Hide();
            tray_.Show(hwnd_, L"TaskbarWeather");
            UpdateTrayTooltip();
        }
        ReconcileMonitorsAndWindows();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimerWeather) {
                worker_.RequestRefresh(config_, false);
            } else if (wParam == kTimerGuard) {
                SyncAllWindows();
            }
            return 0;

        case WM_DISPLAYCHANGE:
            ReconcileMonitorsAndWindows();
            return 0;

        case WM_SETTINGCHANGE: {
            bool new_light = IsSystemTaskbarLightTheme();
            if (new_light != light_theme_) {
                light_theme_ = new_light;
            }
            if (popup_) popup_->SetTheme(ResolvePopupLightTheme());
            if (settings_.IsOpen()) settings_.SetTheme(ResolveSettingsLightTheme());
            ReconcileMonitorsAndWindows();
            return 0;
        }

        case WM_APP_WEATHER_UPDATED: {
            std::unique_ptr<WeatherData> data(reinterpret_cast<WeatherData*>(lParam));
            if (data) {
                weather_ = std::move(*data);
                if (weather_.valid) {
                    weather_.web_url = BuildWeatherWebUrl(config_, weather_);
                    ResetWeatherTimer(false);
                } else {
                    ResetWeatherTimer(true);
                }
                if (popup_) popup_->SetData(weather_, config_.use_fahrenheit);
                for (auto& win : windows_) {
                    win->SetWeatherData(weather_, config_.use_fahrenheit, config_.visual_style);
                }
                SyncAllWindows();
                UpdateTrayTooltip();
            }
            return 0;
        }

        case WM_APP_REQUEST_REFRESH:
            if (popup_) popup_->SetRefreshing(true);
            worker_.RequestRefresh(config_, false);
            return 0;

        case WM_APP_SHOW_MENU:
            ShowContextMenu(POINT{static_cast<LONG>(wParam), static_cast<LONG>(lParam)});
            return 0;

        case WM_APP_OPEN_SETTINGS:
            settings_.SetTheme(ResolveSettingsLightTheme());
            settings_.Open(config_, EnumerateMonitors(),
                           [this](const AppConfig& new_cfg, bool force_relocate) {
                               ApplyNewConfig(new_cfg, force_relocate);
                           });
            return 0;

        case WM_APP_TRAY:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                POINT pt{};
                GetCursorPos(&pt);
                ShowContextMenu(pt);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                PostMessageW(hwnd_, WM_APP_OPEN_SETTINGS, 0, 0);
            }
            return 0;

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case IDM_REFRESH:
                    if (popup_) popup_->SetRefreshing(true);
                    worker_.RequestRefresh(config_, false);
                    return 0;
                case IDM_OPEN_WEB: {
                    std::wstring url = weather_.valid && !weather_.web_url.empty()
                        ? weather_.web_url
                        : BuildWeatherWebUrl(config_, weather_);
                    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                case IDM_SETTINGS:
                    PostMessageW(hwnd_, WM_APP_OPEN_SETTINGS, 0, 0);
                    return 0;
                case IDM_TOGGLE_VISIBLE:
                    app_visible_ = !app_visible_;
                    SyncAllWindows();
                    return 0;
                case IDM_AUTO_START: {
                    bool next = !config_.auto_start;
                    SetAutoStartEnabled(next);
                    config_.auto_start = IsAutoStartEnabled();
                    SaveConfig(config_);
                    return 0;
                }
                case IDM_EXIT:
                    PostQuitMessage(0);
                    return 0;
                default:
                    break;
            }
            return 0;
        }

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
