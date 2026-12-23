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

    for (auto& mon : *ctx->monitors) {
        if (mon.hMonitor == hMon) {
            mon.taskbar_hwnd = hwnd;
            mon.taskbar_visible = IsTaskbarWindowVisible(hwnd, mon.monitor_rect, &mon.taskbar_rect);
            break;
        }
    }
    return TRUE;
}

bool IsWindowCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0;
}

bool CoversMonitorRect(const RECT& rc, const RECT& monitor_rect) {
    if (monitor_rect.right <= monitor_rect.left || monitor_rect.bottom <= monitor_rect.top) {
        return false;
    }
    constexpr int kTol = 2;
    return rc.left <= monitor_rect.left + kTol &&
           rc.top <= monitor_rect.top + kTol &&
           rc.right >= monitor_rect.right - kTol &&
           rc.bottom >= monitor_rect.bottom - kTol;
}

bool IsIgnoredFullscreenClassName(const std::wstring& cls) {
    static constexpr const wchar_t* kIgnoredClasses[] = {
        L"Progman",
        L"WorkerW",
        L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd",
        L"Windows.UI.Core.CoreWindow",
        L"EdgeUiInputWndClass",
        L"EdgeUiInputTopWndClass",
        L"Shell_InputSwitchTopLevelWindow",
        L"ForegroundStaging",
    };
    for (const wchar_t* ignored : kIgnoredClasses) {
        if (_wcsicmp(cls.c_str(), ignored) == 0) {
            return true;
        }
    }
    return false;
}

struct FullscreenEnumCtx {
    const MonitorInfo* mon = nullptr;
    DWORD current_pid = 0;
    HWND shell_hwnd = nullptr;
    HWND desktop_hwnd = nullptr;
    bool fullscreen = false;
};

BOOL CALLBACK FullscreenEnumProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FullscreenEnumCtx*>(lParam);
    const MonitorInfo* mon = ctx->mon;

    if (mon->taskbar_hwnd && hwnd == mon->taskbar_hwnd) {
        if (IsWindowVisible(hwnd) && !IsWindowCloaked(hwnd)) {
            ctx->fullscreen = false;
            return FALSE;
        }
        return TRUE;
    }

    if (hwnd == ctx->shell_hwnd || hwnd == ctx->desktop_hwnd) return TRUE;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ctx->current_pid) return TRUE;

    const DWORD ex_style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    if ((ex_style & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT)) {
        return TRUE;
    }
    if ((ex_style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) == (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) {
        return TRUE;
    }

    if (IsWindowCloaked(hwnd)) return TRUE;

    bool zero_alpha = false;
    if ((ex_style & WS_EX_LAYERED) != 0) {
        BYTE alpha = 255;
        DWORD flags = 0;
        if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) != 0 && alpha == 0) {
            zero_alpha = true;
        }
    }
    if (zero_alpha) return TRUE;

    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(hwnd, &rc)) return TRUE;
    }
    if (!CoversMonitorRect(rc, mon->monitor_rect)) return TRUE;

    wchar_t cls[128]{};
    const int cls_len = GetClassNameW(hwnd, cls, ARRAYSIZE(cls));

    WindowZEntry entry;
    entry.hwnd = hwnd;
    entry.rect = rc;
    entry.class_name = (cls_len > 0) ? std::wstring(cls, cls_len) : std::wstring();
    entry.ex_style = ex_style;
    entry.visible = true;
    entry.iconic = false;
    entry.cloaked = false;
    entry.zero_alpha = false;
    entry.same_process = false;

    if (ClassifyWindowForMonitorFullscreen(*mon, entry) == FullscreenZAction::FullscreenFound) {
        ctx->fullscreen = true;
        return FALSE;
    }
    return TRUE;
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

bool IsTaskbarWindowVisible(HWND taskbar_hwnd, const RECT& monitor_rect, RECT* out_rect) {
    if (!taskbar_hwnd || !IsWindow(taskbar_hwnd) || !IsWindowVisible(taskbar_hwnd) || IsWindowCloaked(taskbar_hwnd)) {
        return false;
    }
    RECT rc{};
    if (!GetWindowRect(taskbar_hwnd, &rc)) {
        return false;
    }
    if (out_rect) {
        *out_rect = rc;
    }
    RECT vis{};
    if (!IntersectRect(&vis, &rc, &monitor_rect)) {
        return false;
    }
    const int vis_w = vis.right - vis.left;
    const int vis_h = vis.bottom - vis.top;
    return (std::max(vis_w, vis_h) >= 50) && (std::min(vis_w, vis_h) >= 16);
}

FullscreenZAction ClassifyWindowForMonitorFullscreen(const MonitorInfo& mon, const WindowZEntry& entry) {
    if (mon.monitor_rect.right <= mon.monitor_rect.left || mon.monitor_rect.bottom <= mon.monitor_rect.top) {
        return FullscreenZAction::StopNotFullscreen;
    }
    if (mon.taskbar_hwnd && entry.hwnd == mon.taskbar_hwnd) {
        if (entry.visible && !entry.cloaked) {
            return FullscreenZAction::StopNotFullscreen;
        }
        return FullscreenZAction::Continue;
    }
    if (!entry.visible || entry.iconic || entry.cloaked || entry.same_process || entry.zero_alpha) {
        return FullscreenZAction::Continue;
    }
    if ((entry.ex_style & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT)) {
        return FullscreenZAction::Continue;
    }
    if ((entry.ex_style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) == (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) {
        return FullscreenZAction::Continue;
    }
    if (!CoversMonitorRect(entry.rect, mon.monitor_rect)) {
        return FullscreenZAction::Continue;
    }
    if (IsIgnoredFullscreenClassName(entry.class_name)) {
        return FullscreenZAction::Continue;
    }
    return FullscreenZAction::FullscreenFound;
}

bool IsMonitorCoveredByFullscreen(const MonitorInfo& mon, const std::vector<WindowZEntry>& z_order) {
    for (const auto& entry : z_order) {
        const FullscreenZAction action = ClassifyWindowForMonitorFullscreen(mon, entry);
        if (action == FullscreenZAction::FullscreenFound) return true;
        if (action == FullscreenZAction::StopNotFullscreen) return false;
    }
    return false;
}

bool IsMonitorInFullscreen(const MonitorInfo& mon) {
    if (mon.monitor_rect.right <= mon.monitor_rect.left || mon.monitor_rect.bottom <= mon.monitor_rect.top) {
        return false;
    }

    FullscreenEnumCtx ctx;
    ctx.mon = &mon;
    ctx.current_pid = GetCurrentProcessId();
    ctx.shell_hwnd = GetShellWindow();
    ctx.desktop_hwnd = GetDesktopWindow();
    EnumWindows(FullscreenEnumProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.fullscreen;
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
