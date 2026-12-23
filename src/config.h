#pragma once

#include <string>
#include <string_view>
#include <vector>

enum class WeatherProvider {
    OpenMeteo = 0,
    QWeather = 1,
    Msn = 2
};

enum class LocationMode {
    AutoIp = 0,
    Manual = 1
};

enum class WebTarget {
    Msn = 0,
    Windy = 1,
    QWeather = 2,
    Custom = 3
};

enum class MonitorMode {
    SecondaryOnly = 0,
    PrimaryOnly = 1,
    All = 2,
    Custom = 3
};

enum class VisualStyle {
    Transparent = 0,
    Card = 1
};

enum class UiTheme {
    Auto = 0,
    Dark = 1,
    Light = 2
};

struct AppConfig {
    WeatherProvider provider = WeatherProvider::Msn;
    LocationMode location_mode = LocationMode::AutoIp;
    std::wstring city_name = L"北京";
    double latitude = 39.9042;
    double longitude = 116.4074;
    int refresh_minutes = 15;
    bool use_fahrenheit = false;
    WebTarget web_target = WebTarget::Msn;
    std::wstring custom_url = L"https://www.msn.com/zh-cn/weather/search?q={lat},{lon}";
    std::wstring qweather_host;
    std::wstring qweather_key;
    MonitorMode monitor_mode = MonitorMode::SecondaryOnly;
    std::vector<std::wstring> selected_monitors;
    int offset_x = 12;
    VisualStyle visual_style = VisualStyle::Card;
    UiTheme ui_theme = UiTheme::Dark;
    bool show_tray_icon = true;
    bool auto_start = false;
};

void ClampConfig(AppConfig& cfg);
std::string SerializeConfig(const AppConfig& cfg);
AppConfig DeserializeConfig(std::string_view ini_utf8);

std::wstring GetExecutablePath();
std::wstring GetConfigFilePath();
AppConfig LoadConfig();
bool SaveConfig(const AppConfig& cfg);

bool IsAutoStartEnabled();
bool SetAutoStartEnabled(bool enable);
