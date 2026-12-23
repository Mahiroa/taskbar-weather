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

std::vector<MonitorInfo> EnumerateMonitors();
bool ShouldShowOnMonitor(const AppConfig& cfg, const MonitorInfo& mon, size_t total_monitors, bool has_any_secondary);
bool IsSystemTaskbarLightTheme();
bool IsMonitorInFullscreen(const MonitorInfo& mon);
std::wstring FormatMonitorLabel(const MonitorInfo& mon, size_t display_index);
