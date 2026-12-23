#pragma once

#include <windows.h>

#include <string>

class TrayIcon {
public:
    TrayIcon();
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Show(HWND owner_hwnd, const std::wstring& tooltip);
    void Hide();
    void UpdateTooltip(const std::wstring& tooltip);
    bool visible() const noexcept { return visible_; }

private:
    static HICON CreateWeatherTrayIcon();

    HWND owner_hwnd_ = nullptr;
    HICON icon_ = nullptr;
    bool visible_ = false;
    static constexpr UINT kTrayIconId = 1;
};
