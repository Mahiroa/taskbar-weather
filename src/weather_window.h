#pragma once

#include "config.h"
#include "taskbar_tracker.h"
#include "weather_renderer.h"
#include "weather_types.h"

#include <windows.h>

#include <string>

class WeatherPopup;

class WeatherWindow {
public:
    WeatherWindow(HINSTANCE hInstance, HWND controller_hwnd, WeatherRenderer& renderer, WeatherPopup* popup);
    ~WeatherWindow();

    WeatherWindow(const WeatherWindow&) = delete;
    WeatherWindow& operator=(const WeatherWindow&) = delete;

    bool Create(const std::wstring& monitor_id);
    void Destroy();

    const std::wstring& monitor_id() const noexcept { return monitor_id_; }
    HWND hwnd() const noexcept { return hwnd_; }

    void SetWeatherData(const WeatherData& data, bool use_fahrenheit, VisualStyle style);
    void Sync(const MonitorInfo& mon, int offset_x, bool light_theme, bool app_visible, bool fullscreen);

private:
    static bool RegisterWindowClass(HINSTANCE hInstance);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void Redraw();
    void EnsureTopmost();

    HINSTANCE hInstance_ = nullptr;
    HWND controller_hwnd_ = nullptr;
    WeatherRenderer& renderer_;
    WeatherPopup* popup_ = nullptr;

    HWND hwnd_ = nullptr;
    std::wstring monitor_id_;

    WeatherData data_;
    bool use_fahrenheit_ = false;
    VisualStyle visual_style_ = VisualStyle::Card;
    bool light_theme_ = false;
    bool hovered_ = false;
    bool pressed_ = false;
    bool dirty_ = true;

    UINT dpi_ = 96;
    POINT pos_{};
    SIZE size_{};
    int taskbar_height_px_ = 48;
};
