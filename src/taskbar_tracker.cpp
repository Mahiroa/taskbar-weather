#include "taskbar_tracker.h"

#include <dwmapi.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <cstdio>
#include <map>

namespace {

struct DisplayMeta {
    std::wstring friendly_name;
    std::wstring device_path;
};

std::map<std::wstring, DisplayMeta> QueryDisplayMetaMap() {
    std::map<std::wstring, DisplayMeta> meta_map;

    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;

    LONG rc = ERROR_INSUFFICIENT_BUFFER;
    for (int attempt = 0; attempt < 5 && rc == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        rc = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count);
        if (rc != ERROR_SUCCESS) return meta_map;
        paths.resize(path_count);
        modes.resize(mode_count);
        rc = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        if (rc == ERROR_SUCCESS) {
            paths.resize(path_count);
            modes.resize(mode_count);
        }
    }
    if (rc != ERROR_SUCCESS) return meta_map;

    for (const auto& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source_name{};
        source_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source_name.header.size = sizeof(source_name);
        source_name.header.adapterId = path.sourceInfo.adapterId;
        source_name.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source_name.header) != ERROR_SUCCESS) continue;

        DISPLAYCONFIG_TARGET_DEVICE_NAME target_name{};
        target_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target_name.header.size = sizeof(target_name);
        target_name.header.adapterId = path.targetInfo.adapterId;
        target_name.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&target_name.header) != ERROR_SUCCESS) continue;

        DisplayMeta meta;
        if (target_name.flags.friendlyNameFromEdid && target_name.monitorFriendlyDeviceName[0] != L'\0') {
            meta.friendly_name = target_name.monitorFriendlyDeviceName;
        } else if (target_name.monitorFriendlyDeviceName[0] != L'\0') {
            meta.friendly_name = target_name.monitorFriendlyDeviceName;
        }
        if (target_name.monitorDevicePath[0] != L'\0') {
            meta.device_path = target_name.monitorDevicePath;
        }
        meta_map[source_name.viewGdiDeviceName] = std::move(meta);
    }

    return meta_map;
}

BOOL CALLBACK MonitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(lParam);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

    MonitorInfo info;
    info.hMonitor = hMon;
    info.device_name = mi.szDevice;
    info.stable_id = mi.szDevice;
    info.friendly_name = mi.szDevice;
    info.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    info.monitor_rect = mi.rcMonitor;
    info.work_rect = mi.rcWork;

    UINT dpi_x = 96, dpi_y = 96;
    if (SUCCEEDED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y)) && dpi_x > 0) {
        info.dpi = dpi_x;
    }

    list->push_back(std::move(info));
    return TRUE;
}

struct TaskbarCollectCtx {
    std::vector<MonitorInfo>* monitors = nullptr;
};

BOOL CALLBACK TaskbarEnumProc(HWND hwnd, LPARAM lParam) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) <= 0) return TRUE;

    const bool is_primary_tb = (_wcsicmp(cls, L"Shell_TrayWnd") == 0);
    const bool is_secondary_tb = (_wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0);
    if (!is_primary_tb && !is_secondary_tb) return TRUE;

    auto* ctx = reinterpret_cast<TaskbarCollectCtx*>(lParam);
    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);

    RECT rc{};
    GetWindowRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    bool visible = IsWindowVisible(hwnd) && (w >= 50) && (h >= 16);

    for (auto& mon : *ctx->monitors) {
        if (mon.hMonitor == hMon) {
            mon.taskbar_hwnd = hwnd;
            mon.taskbar_rect = rc;
            mon.taskbar_visible = visible;
            break;
        }
    }
    return TRUE;
}

bool SameWindowClass(HWND hwnd, const wchar_t* target) {
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) <= 0) return false;
    return _wcsicmp(cls, target) == 0;
}

} // namespace

std::vector<MonitorInfo> EnumerateMonitors() {
    std::vector<MonitorInfo> monitors;
    EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&monitors));

    auto meta_map = QueryDisplayMetaMap();
    for (auto& mon : monitors) {
        auto it = meta_map.find(mon.device_name);
        if (it != meta_map.end()) {
            if (!it->second.device_path.empty()) mon.stable_id = it->second.device_path;
            if (!it->second.friendly_name.empty()) mon.friendly_name = it->second.friendly_name;
        }
    }

    TaskbarCollectCtx ctx{&monitors};
    EnumWindows(TaskbarEnumProc, reinterpret_cast<LPARAM>(&ctx));

    // Deterministic order: primary first, then left-to-right by monitor_rect.left
    std::sort(monitors.begin(), monitors.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        if (a.is_primary != b.is_primary) return a.is_primary;
        if (a.monitor_rect.left != b.monitor_rect.left) return a.monitor_rect.left < b.monitor_rect.left;
        return a.monitor_rect.top < b.monitor_rect.top;
    });

    return monitors;
}

bool ShouldShowOnMonitor(const AppConfig& cfg, const MonitorInfo& mon, size_t total_monitors, bool has_any_secondary) {
    (void)total_monitors;
    switch (cfg.monitor_mode) {
        case MonitorMode::All:
            return true;
        case MonitorMode::PrimaryOnly:
            return mon.is_primary;
        case MonitorMode::SecondaryOnly:
            if (!has_any_secondary) return true; // Single-monitor fallback
            return !mon.is_primary;
        case MonitorMode::Custom:
            for (const auto& id : cfg.selected_monitors) {
                if (id.empty()) continue;
                if (_wcsicmp(id.c_str(), mon.stable_id.c_str()) == 0 ||
                    _wcsicmp(id.c_str(), mon.device_name.c_str()) == 0) {
                    return true;
                }
            }
            return false;
        default:
            return !has_any_secondary || !mon.is_primary;
    }
}

bool IsSystemTaskbarLightTheme() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LONG rc = RegQueryValueExW(hKey, L"SystemUsesLightTheme", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(hKey);
    if (rc == ERROR_SUCCESS && type == REG_DWORD) {
        return val != 0;
    }
    return false;
}

bool IsMonitorInFullscreen(const MonitorInfo& mon) {
    HWND fg = GetForegroundWindow();
    if (!fg || !IsWindowVisible(fg) || IsIconic(fg)) return false;

    if (SameWindowClass(fg, L"Progman") ||
        SameWindowClass(fg, L"WorkerW") ||
        SameWindowClass(fg, L"Shell_TrayWnd") ||
        SameWindowClass(fg, L"Shell_SecondaryTrayWnd") ||
        SameWindowClass(fg, L"Windows.UI.Core.CoreWindow")) {
        return false;
    }

    if (MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) != mon.hMonitor) {
        return false;
    }

    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(fg, &rc)) return false;
    }

    constexpr int kTol = 2;
    return rc.left <= mon.monitor_rect.left + kTol &&
           rc.top <= mon.monitor_rect.top + kTol &&
           rc.right >= mon.monitor_rect.right - kTol &&
           rc.bottom >= mon.monitor_rect.bottom - kTol;
}

std::wstring FormatMonitorLabel(const MonitorInfo& mon, size_t display_index) {
    int w = mon.monitor_rect.right - mon.monitor_rect.left;
    int h = mon.monitor_rect.bottom - mon.monitor_rect.top;
    int scale = static_cast<int>((mon.dpi * 100 + 48) / 96);
    wchar_t buf[256]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"显示器 %zu [%s] — %s (%dx%d, %d%%)",
                  display_index + 1,
                  mon.is_primary ? L"主" : L"副",
                  mon.friendly_name.c_str(),
                  w, h, scale);
    return buf;
}
