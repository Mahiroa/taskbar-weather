#include "app_controller.h"
#include "resource.h"
#include "settings_dialog.h"
#include "weather_popup.h"
#include "weather_renderer.h"

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace {

int RunPreviewMode(HINSTANCE hInstance, const std::wstring& out_dir) {
    CreateDirectoryW(out_dir.c_str(), nullptr);

    WeatherRenderer renderer;
    if (!renderer.Initialize()) return 1;

    WeatherData wd;
    wd.valid = true;
    wd.city = L"北京";
    wd.temp_c = 18.2;
    wd.feels_like_c = 17.0;
    wd.temp_min_c = 9.0;
    wd.temp_max_c = 22.0;
    wd.has_daily_range = true;
    wd.humidity = 46;
    wd.wind_kmh = 12.4;
    wd.wind_dir_deg = 225;
    wd.pressure_hpa = 1016.0;
    wd.uv_index = 4.0;
    wd.sunrise = L"07:12";
    wd.sunset = L"17:04";
    wd.is_day = true;
    wd.icon = WeatherIcon::PartlyCloudyDay;
    wd.condition_text = L"多云";
    wd.updated_time = L"13:20";

    const double htemps[] = {
        18, 19, 20, 21, 22, 20, 18, 16, 15, 13, 12, 11,
        10, 10,  9,  9, 10, 12, 14, 16, 18, 19, 20, 19
    };
    const int hpops[] = {
        5, 10, 20, 35, 55, 45, 25, 10, 5, 0, 0, 0,
        0, 0, 5, 10, 15, 10, 5, 0, 0, 5, 10, 10
    };
    for (int i = 0; i < 24; ++i) {
        HourlyPoint hp;
        hp.hour = (13 + i) % 24;
        hp.temp_c = htemps[i];
        hp.precip_prob = hpops[i];
        bool day = (hp.hour >= 7 && hp.hour < 18);
        if (hpops[i] >= 35) hp.icon = WeatherIcon::Rain;
        else if (i % 4 == 0) hp.icon = day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight;
        else hp.icon = day ? WeatherIcon::PartlyCloudyDay : WeatherIcon::PartlyCloudyNight;
        wd.hourly.push_back(hp);
    }

    struct DayDef { double mn, mx; int pop; WeatherIcon icon; const wchar_t* text; };
    const DayDef ddefs[7] = {
        { 9, 22, 40, WeatherIcon::PartlyCloudyDay, L"多云"},
        { 7, 19, 75, WeatherIcon::Rain,            L"小雨"},
        { 5, 16, 10, WeatherIcon::ClearDay,        L"晴"},
        { 6, 18,  0, WeatherIcon::ClearDay,        L"晴"},
        { 8, 20, 20, WeatherIcon::Cloudy,          L"阴"},
        {10, 23,  5, WeatherIcon::PartlyCloudyDay, L"多云"},
        { 4, 14, 60, WeatherIcon::Rain,            L"阵雨"},
    };
    for (int i = 0; i < 7; ++i) {
        DailyPoint dp;
        dp.year = 2026; dp.month = 12; dp.day = 23 + i;
        dp.weekday = (3 + i) % 7;
        dp.min_c = ddefs[i].mn;
        dp.max_c = ddefs[i].mx;
        dp.precip_prob = ddefs[i].pop;
        dp.icon = ddefs[i].icon;
        dp.text = ddefs[i].text;
        wd.daily.push_back(dp);
    }

    WeatherPopup popup(hInstance, nullptr, renderer);
    popup.SetData(wd, false);

    bool ok = true;
    {
        WeatherData widget_wd = wd;
        widget_wd.temp_c = 17.0;
        widget_wd.icon = WeatherIcon::Cloudy;
        ok = ok && renderer.RenderToPng((out_dir + L"\\widget_light.png").c_str(),
                                        widget_wd, false, VisualStyle::Card, true, 72, 144);
        ok = ok && renderer.RenderToPng((out_dir + L"\\widget_dark.png").c_str(),
                                        widget_wd, false, VisualStyle::Card, false, 72, 144);
    }
    popup.SetTheme(false);
    ok = ok && popup.RenderToPng((out_dir + L"\\popup_dark.png").c_str(), 144, 1200.0f);
    popup.SetTheme(true);
    ok = ok && popup.RenderToPng((out_dir + L"\\popup_light.png").c_str(), 144, 1200.0f);

    AppConfig cfg;
    cfg.location_mode = LocationMode::Manual;
    cfg.city_name = L"北京";
    cfg.latitude = 39.9042;
    cfg.longitude = 116.4074;
    cfg.provider = WeatherProvider::Msn;
    cfg.qweather_host = L"devapi.qweather.com";
    cfg.qweather_key = L"demo-secret-key";
    cfg.monitor_mode = MonitorMode::SecondaryOnly;
    cfg.offset_x = 12;
    cfg.visual_style = VisualStyle::Card;
    cfg.ui_theme = UiTheme::Dark;
    cfg.refresh_minutes = 15;
    cfg.use_fahrenheit = false;
    cfg.web_target = WebTarget::Msn;
    cfg.show_tray_icon = true;
    cfg.auto_start = true;

    std::vector<MonitorInfo> mons;
    MonitorInfo m1;
    m1.stable_id = L"MON_PRIMARY";
    m1.device_name = L"\\\\.\\DISPLAY2";
    m1.friendly_name = L"Mi Monitor";
    m1.is_primary = true;
    m1.monitor_rect = RECT{0, 0, 3840, 2160};
    m1.dpi = 144;
    mons.push_back(m1);

    MonitorInfo m2;
    m2.stable_id = L"MON_SECONDARY";
    m2.device_name = L"\\\\.\\DISPLAY1";
    m2.friendly_name = L"DISPLAY1";
    m2.is_primary = false;
    m2.monitor_rect = RECT{-1920, 0, 0, 1080};
    m2.dpi = 120;
    mons.push_back(m2);

    SettingsDialog dlg(hInstance, renderer);
    ok = ok && dlg.RenderToPng((out_dir + L"\\settings_tab0_dark.png").c_str(), 144, 0, false, cfg, mons);
    ok = ok && dlg.RenderToPng((out_dir + L"\\settings_tab1_dark.png").c_str(), 144, 1, false, cfg, mons);
    ok = ok && dlg.RenderToPng((out_dir + L"\\settings_tab2_dark.png").c_str(), 144, 2, false, cfg, mons);
    ok = ok && dlg.RenderToPng((out_dir + L"\\settings_tab3_dark.png").c_str(), 144, 3, false, cfg, mons);
    cfg.ui_theme = UiTheme::Light;
    ok = ok && dlg.RenderToPng((out_dir + L"\\settings_tab0_light.png").c_str(), 144, 0, true, cfg, mons);

    return ok ? 0 : 1;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    // Ensure Per-Monitor V2 DPI Awareness even if launched without manifest
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Check developer --preview <dir> mode before acquiring the single-instance mutex
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        std::wstring preview_dir;
        for (int i = 1; i + 1 < argc; ++i) {
            if (_wcsicmp(argv[i], L"--preview") == 0) {
                preview_dir = argv[i + 1];
                break;
            }
        }
        LocalFree(argv);
        if (!preview_dir.empty()) {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (FAILED(hr)) return 1;
            int code = RunPreviewMode(hInstance, preview_dir);
            CoUninitialize();
            return code;
        }
    }

    // Single-instance guard
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\TaskbarWeather_SingleInstance_Mutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"TaskbarWeatherControllerClass", nullptr);
        if (existing) {
            PostMessageW(existing, WM_APP_OPEN_SETTINGS, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    int exit_code = 0;
    {
        AppController app(hInstance);
        if (app.Initialize()) {
            exit_code = app.Run();
        } else {
            exit_code = 1;
        }
    }

    CoUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return exit_code;
}
