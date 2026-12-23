#pragma once

#include "config.h"

#include <windows.h>

#include <string>
#include <vector>

struct MonitorInfo {
    HMONITOR hMonitor = nullptr;
    std::wstring device_name;    // e.g. \\.\DISPLAY1
    std::wstring stable_id;      // monitorDevicePath from QueryDisplayConfig, fallback device_name
    std::wstring friendly_name;  // hardware model name, fallback device_name
    bool is_primary = false;
    RECT monitor_rect{};
    RECT work_rect{};
    UINT dpi = 96;
    HWND taskbar_hwnd = nullptr; // Shell_TrayWnd or Shell_SecondaryTrayWnd
    RECT taskbar_rect{};
    bool taskbar_visible = false;
};

struct WindowZEntry {
    HWND hwnd = nullptr;
    RECT rect{};
    std::wstring class_name;
    DWORD ex_style = 0;
    bool visible = false;
    bool iconic = false;
    bool cloaked = false;
    bool zero_alpha = false;
    bool same_process = false;
};

enum class FullscreenZAction {
    Continue,
    FullscreenFound,
    StopNotFullscreen,
};

std::vector<MonitorInfo> EnumerateMonitors();
bool ShouldShowOnMonitor(const AppConfig& cfg, const MonitorInfo& mon, size_t total_monitors, bool has_any_secondary);
bool IsSystemTaskbarLightTheme();
bool IsTaskbarWindowVisible(HWND taskbar_hwnd, const RECT& monitor_rect, RECT* out_rect = nullptr);
FullscreenZAction ClassifyWindowForMonitorFullscreen(const MonitorInfo& mon, const WindowZEntry& entry);
bool IsMonitorCoveredByFullscreen(const MonitorInfo& mon, const std::vector<WindowZEntry>& z_order);
bool IsMonitorInFullscreen(const MonitorInfo& mon);
std::wstring FormatMonitorLabel(const MonitorInfo& mon, size_t display_index);
