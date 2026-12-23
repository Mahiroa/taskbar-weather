#include "weather_window.h"

#include "resource.h"
#include "weather_popup.h"

#include <shellapi.h>

namespace {

constexpr wchar_t kWeatherWndClass[] = L"TaskbarWeatherOverlayClass";

} // namespace

WeatherWindow::WeatherWindow(HINSTANCE hInstance, HWND controller_hwnd, WeatherRenderer& renderer, WeatherPopup* popup)
    : hInstance_(hInstance), controller_hwnd_(controller_hwnd), renderer_(renderer), popup_(popup) {}

WeatherWindow::~WeatherWindow() {
    Destroy();
}

bool WeatherWindow::RegisterWindowClass(HINSTANCE hInstance) {
    static bool registered = false;
    if (registered) return true;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WeatherWindow::WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kWeatherWndClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    registered = true;
    return true;
}

bool WeatherWindow::Create(const std::wstring& monitor_id) {
    if (!RegisterWindowClass(hInstance_)) return false;
    monitor_id_ = monitor_id;

    DWORD ex_style = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    hwnd_ = CreateWindowExW(ex_style, kWeatherWndClass, L"TaskbarWeatherWidget",
                            WS_POPUP, 0, 0, 120, 40,
                            nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    dirty_ = true;
    return true;
}

void WeatherWindow::Destroy() {
    if (hwnd_) {
        if (popup_) popup_->AnchorGone(hwnd_);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void WeatherWindow::SetWeatherData(const WeatherData& data, bool use_fahrenheit, VisualStyle style) {
    data_ = data;
    use_fahrenheit_ = use_fahrenheit;
    visual_style_ = style;
    dirty_ = true;
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        Redraw();
    }
}

void WeatherWindow::Redraw() {
    if (!hwnd_) return;
    SIZE new_size = renderer_.MeasureWidgetSize(data_, use_fahrenheit_, taskbar_height_px_, dpi_);
    size_ = new_size;
    renderer_.RenderToLayeredWindow(hwnd_, pos_, size_, data_, use_fahrenheit_,
                                    visual_style_, light_theme_, hovered_, pressed_, dpi_);
    dirty_ = false;
}

void WeatherWindow::EnsureTopmost() {
    if (!hwnd_) return;
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void WeatherWindow::Sync(const MonitorInfo& mon, int offset_x, bool light_theme, bool app_visible, bool fullscreen) {
    if (!hwnd_) return;

    const bool should_show = app_visible && mon.taskbar_visible && !fullscreen;
    if (!should_show) {
        if (IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_HIDE);
        }
        if (popup_) popup_->AnchorGone(hwnd_);
        return;
    }

    const int tb_h = mon.taskbar_rect.bottom - mon.taskbar_rect.top;
    const bool theme_changed = (light_theme_ != light_theme);
    const bool dpi_changed = (dpi_ != mon.dpi);
    const bool tb_h_changed = (taskbar_height_px_ != tb_h);

    light_theme_ = light_theme;
    dpi_ = mon.dpi;
    taskbar_height_px_ = tb_h;

    SIZE new_size = renderer_.MeasureWidgetSize(data_, use_fahrenheit_, taskbar_height_px_, dpi_);
    int new_x = mon.taskbar_rect.left + MulDiv(offset_x, static_cast<int>(dpi_), 96);
    int new_y = mon.taskbar_rect.top + (tb_h - new_size.cy) / 2;

    const bool moved = (new_x != pos_.x || new_y != pos_.y || new_size.cx != size_.cx || new_size.cy != size_.cy);
    pos_ = POINT{new_x, new_y};
    size_ = new_size;

    const bool was_hidden = !IsWindowVisible(hwnd_);
    if (dirty_ || theme_changed || dpi_changed || tb_h_changed || moved || was_hidden) {
        Redraw();
    }

    if (was_hidden) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }
    EnsureTopmost();
}

LRESULT CALLBACK WeatherWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WeatherWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<WeatherWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<WeatherWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WeatherWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_MOUSEMOVE:
            if (!hovered_) {
                hovered_ = true;
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                TrackMouseEvent(&tme);
                Redraw();
                if (popup_) popup_->AnchorEnter(hwnd_);
            }
            return 0;

        case WM_MOUSELEAVE:
            if (hovered_ || pressed_) {
                hovered_ = false;
                pressed_ = false;
                Redraw();
                if (popup_) popup_->AnchorLeave(hwnd_);
            }
            return 0;

        case WM_LBUTTONDOWN:
            pressed_ = true;
            SetCapture(hwnd_);
            if (popup_) popup_->HideNow();
            Redraw();
            return 0;

        case WM_LBUTTONUP: {
            bool was_pressed = pressed_;
            pressed_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            Redraw();
            if (was_pressed) {
                if (data_.valid && !data_.web_url.empty()) {
                    ShellExecuteW(nullptr, L"open", data_.web_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else if (controller_hwnd_) {
                    PostMessageW(controller_hwnd_, WM_APP_REQUEST_REFRESH, 0, 0);
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            if (popup_) popup_->HideNow();
            POINT pt{};
            GetCursorPos(&pt);
            if (controller_hwnd_) {
                PostMessageW(controller_hwnd_, WM_APP_SHOW_MENU, pt.x, pt.y);
            }
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
