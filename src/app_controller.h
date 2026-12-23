#pragma once

#include "config.h"
#include "settings_dialog.h"
#include "taskbar_tracker.h"
#include "tray_icon.h"
#include "weather_popup.h"
#include "weather_renderer.h"
#include "weather_service.h"
#include "weather_types.h"
#include "weather_window.h"

#include <windows.h>

#include <memory>
#include <vector>

class AppController {
public:
    explicit AppController(HINSTANCE hInstance);
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    bool Initialize();
    int Run();

private:
    static bool RegisterWindowClass(HINSTANCE hInstance);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void CALLBACK WinEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD dwEventThread, DWORD dwmsEventTime);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void ReconcileMonitorsAndWindows();
    void SyncAllWindows();
    void ResetWeatherTimer(bool fast_retry);
    void ShowContextMenu(POINT pt);
    void ApplyNewConfig(const AppConfig& new_cfg, bool force_relocate);
    void UpdateTrayTooltip();
    bool ResolvePopupLightTheme() const;
    bool ResolveSettingsLightTheme() const;

    static AppController* s_instance_;

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT msg_taskbar_created_ = 0;
    HWINEVENTHOOK fg_hook_ = nullptr;

    AppConfig config_;
    WeatherData weather_;
    bool app_visible_ = true;
    bool light_theme_ = false;

    WeatherRenderer renderer_;
    std::unique_ptr<WeatherPopup> popup_;
    WeatherWorker worker_;
    TrayIcon tray_;
    SettingsDialog settings_;

    std::vector<MonitorInfo> monitors_;
    std::vector<std::unique_ptr<WeatherWindow>> windows_;

    static constexpr UINT_PTR kTimerWeather = 1;
    static constexpr UINT_PTR kTimerGuard = 2;
};
