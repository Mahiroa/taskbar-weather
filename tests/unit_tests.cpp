#include "config.h"
#include "json_lite.h"
#include "taskbar_tracker.h"
#include "weather_service.h"
#include "weather_types.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] Line " << line << ": " << expr << "\n";
    }
}

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_EQ(a, b) Check(((a) == (b)), #a " == " #b, __LINE__)
#define EXPECT_NEAR(a, b, eps) Check((std::fabs((a) - (b)) <= (eps)), #a " ~= " #b, __LINE__)

void TestJsonLite() {
    auto v = json::parse(R"({
        "name": "\u5317\u4eac",
        "temp": -3.5,
        "count": 42,
        "ok": true,
        "nothing": null,
        "arr": [1, 2, {"k": "v"}]
    })");
    EXPECT_TRUE(v.has_value());
    EXPECT_TRUE(v->is_object());
    EXPECT_EQ(Utf8ToWide(v->at_or("name").as_string()), std::wstring(L"北京"));
    EXPECT_NEAR(v->at_or("temp").as_double(), -3.5, 1e-6);
    EXPECT_EQ(v->at_or("count").as_int(), 42);
    EXPECT_TRUE(v->at_or("ok").as_bool());
    EXPECT_TRUE(v->at_or("nothing").is_null());
    EXPECT_TRUE(v->at_or("arr").is_array());
    EXPECT_EQ(v->at_or("arr").as_array()->size(), static_cast<size_t>(3));

    EXPECT_TRUE(!json::parse("{bad json").has_value());
    EXPECT_TRUE(!json::parse("[1, 2,]").has_value());
    EXPECT_TRUE(!json::parse("123 trailing").has_value());
}

void TestWeatherTypes() {
    auto c0d = MapWmoCodeToZh(0, true);
    EXPECT_EQ(c0d.icon, WeatherIcon::ClearDay);
    EXPECT_EQ(c0d.text, std::wstring(L"晴"));

    auto c0n = MapWmoCodeToZh(0, false);
    EXPECT_EQ(c0n.icon, WeatherIcon::ClearNight);

    auto c61 = MapWmoCodeToZh(61, true);
    EXPECT_EQ(c61.icon, WeatherIcon::Rain);
    EXPECT_EQ(c61.text, std::wstring(L"小雨"));

    auto c95 = MapWmoCodeToZh(95, true);
    EXPECT_EQ(c95.icon, WeatherIcon::Thunderstorm);

    auto qw100 = MapQWeatherIconCode(100, true);
    EXPECT_EQ(qw100.icon, WeatherIcon::ClearDay);
    auto qw305 = MapQWeatherIconCode(305, true);
    EXPECT_EQ(qw305.icon, WeatherIcon::Rain);

    EXPECT_EQ(MapMsnWeatherIcon("d000", 1, true), WeatherIcon::ClearDay);
    EXPECT_EQ(MapMsnWeatherIcon("n000", 28, false), WeatherIcon::ClearNight);
    EXPECT_EQ(MapMsnWeatherIcon("d200", 3, true), WeatherIcon::PartlyCloudyDay);
    EXPECT_EQ(MapMsnWeatherIcon("n200", 30, false), WeatherIcon::PartlyCloudyNight);
    EXPECT_EQ(MapMsnWeatherIcon("d300", 4, true), WeatherIcon::Cloudy);
    EXPECT_EQ(MapMsnWeatherIcon("d600", 6, true), WeatherIcon::Fog);
    EXPECT_EQ(MapMsnWeatherIcon("d410", 19, true), WeatherIcon::Drizzle);
    EXPECT_EQ(MapMsnWeatherIcon("d420", 14, true), WeatherIcon::Rain);
    EXPECT_EQ(MapMsnWeatherIcon("d430", 21, true), WeatherIcon::HeavyRain);
    EXPECT_EQ(MapMsnWeatherIcon("d422", 16, true), WeatherIcon::Snow);
    EXPECT_EQ(MapMsnWeatherIcon("d440", 27, true), WeatherIcon::Thunderstorm);
    EXPECT_EQ(MapMsnWeatherIcon("", 1, true), WeatherIcon::ClearDay);
    EXPECT_EQ(MapMsnWeatherIcon("", 4, true), WeatherIcon::Cloudy);

    EXPECT_EQ(FormatTemp(22.4, false), std::wstring(L"22°C"));
    EXPECT_EQ(FormatTemp(0.0, true), std::wstring(L"32°F"));
    EXPECT_EQ(FormatTemp(-0.2, false), std::wstring(L"0°C"));

    EXPECT_EQ(UrlEncodeUtf8(L"北京"), std::wstring(L"%E5%8C%97%E4%BA%AC"));

    AppConfig cfg;
    WeatherData wd;
    wd.valid = true;
    wd.latitude = 31.2304;
    wd.longitude = 121.4737;
    wd.city = L"上海";
    wd.provider_fx_link = L"https://www.qweather.com/weather/shanghai-101020100.html";

    cfg.web_target = WebTarget::Msn;
    EXPECT_EQ(BuildWeatherWebUrl(cfg, wd), std::wstring(L"https://www.msn.com/zh-cn/weather/search?q=31.2304,121.4737"));

    cfg.web_target = WebTarget::Windy;
    EXPECT_EQ(BuildWeatherWebUrl(cfg, wd), std::wstring(L"https://www.windy.com/?31.2304,121.4737,10"));

    cfg.web_target = WebTarget::QWeather;
    EXPECT_EQ(BuildWeatherWebUrl(cfg, wd), wd.provider_fx_link);

    cfg.web_target = WebTarget::Custom;
    cfg.custom_url = L"https://example.com/?city={city}&ll={lat},{lon}";
    EXPECT_EQ(BuildWeatherWebUrl(cfg, wd),
              std::wstring(L"https://example.com/?city=%E4%B8%8A%E6%B5%B7&ll=31.2304,121.4737"));
}

void TestWeatherParsers() {
    const char* om_json = R"({
        "latitude": 39.9,
        "longitude": 116.4,
        "current": {
            "temperature_2m": 18.6,
            "apparent_temperature": 17.2,
            "relative_humidity_2m": 45,
            "weather_code": 2,
            "wind_speed_10m": 11.3,
            "is_day": 1
        },
        "daily": {
            "temperature_2m_max": [23.5],
            "temperature_2m_min": [11.2]
        }
    })";
    WeatherData wd;
    EXPECT_TRUE(ParseOpenMeteoResponse(om_json, L"北京", wd));
    EXPECT_TRUE(wd.valid);
    EXPECT_EQ(wd.city, std::wstring(L"北京"));
    EXPECT_NEAR(wd.temp_c, 18.6, 1e-6);
    EXPECT_NEAR(wd.feels_like_c, 17.2, 1e-6);
    EXPECT_EQ(wd.humidity, 45);
    EXPECT_NEAR(wd.wind_kmh, 11.3, 1e-6);
    EXPECT_EQ(wd.icon, WeatherIcon::PartlyCloudyDay);
    EXPECT_TRUE(wd.has_daily_range);
    EXPECT_NEAR(wd.temp_min_c, 11.2, 1e-6);
    EXPECT_NEAR(wd.temp_max_c, 23.5, 1e-6);

    const char* om_full = R"({
        "latitude": 39.9, "longitude": 116.4,
        "current": {"time": "2026-12-23T13:45", "temperature_2m": 5.0, "weather_code": 61, "is_day": 1,
                    "wind_direction_10m": 225, "surface_pressure": 1016.4},
        "hourly": {
            "time": ["2026-12-23T12:00", "2026-12-23T13:00", "2026-12-23T14:00"],
            "temperature_2m": [4.0, 5.0, 6.0],
            "weather_code": [0, 61, 3],
            "precipitation_probability": [0, 70, null],
            "is_day": [1, 1, 1]
        },
        "daily": {
            "time": ["2026-12-23", "2026-12-24"],
            "weather_code": [61, 0],
            "temperature_2m_max": [8.0, 9.5],
            "temperature_2m_min": [1.0, -2.0],
            "precipitation_probability_max": [80, 5],
            "sunrise": ["2026-12-23T07:31", "2026-12-24T07:32"],
            "sunset": ["2026-12-23T16:55", "2026-12-24T16:56"],
            "uv_index_max": [1.8, 2.2]
        }
    })";
    WeatherData full;
    EXPECT_TRUE(ParseOpenMeteoResponse(om_full, L"北京", full));
    EXPECT_EQ(full.hourly.size(), static_cast<size_t>(2)); // starts from current hour 13:00
    EXPECT_EQ(full.hourly[0].hour, 13);
    EXPECT_EQ(full.hourly[0].precip_prob, 70);
    EXPECT_EQ(full.hourly[1].precip_prob, -1);
    EXPECT_EQ(full.daily.size(), static_cast<size_t>(2));
    EXPECT_EQ(full.daily[1].weekday, 4);
    EXPECT_NEAR(full.daily[1].min_c, -2.0, 1e-6);
    EXPECT_EQ(full.daily[0].precip_prob, 80);
    EXPECT_EQ(full.sunrise, std::wstring(L"07:31"));
    EXPECT_EQ(full.sunset, std::wstring(L"16:55"));
    EXPECT_NEAR(full.uv_index, 1.8, 1e-6);
    EXPECT_EQ(full.wind_dir_deg, 225);
    EXPECT_EQ(WindDirectionZh(full.wind_dir_deg), std::wstring(L"西南风"));
    EXPECT_NEAR(full.pressure_hpa, 1016.4, 1e-6);
    EXPECT_EQ(WeekdayLabelZh(0, 3), std::wstring(L"今天"));
    EXPECT_EQ(WeekdayLabelZh(2, 5), std::wstring(L"周五"));

    const char* geo_json = R"({
        "results": [
            {"name": "杭州", "admin1": "浙江", "country": "中国", "latitude": 30.2936, "longitude": 120.1614}
        ]
    })";
    auto locs = ParseOpenMeteoGeocoding(geo_json);
    EXPECT_EQ(locs.size(), static_cast<size_t>(1));
    EXPECT_EQ(locs[0].name, std::wstring(L"杭州"));
    EXPECT_NEAR(locs[0].lat, 30.2936, 1e-4);

    GeoLocation ip1;
    EXPECT_TRUE(ParseIpWhoIsResponse(R"({"success":true,"city":"Shanghai","region":"Shanghai","country":"China","latitude":31.23,"longitude":121.47})", ip1));
    EXPECT_EQ(ip1.name, std::wstring(L"Shanghai"));

    GeoLocation ip2;
    EXPECT_TRUE(ParseIpApiResponse(R"({"status":"success","city":"深圳","regionName":"广东","country":"中国","lat":22.54,"lon":114.06})", ip2));
    EXPECT_EQ(ip2.name, std::wstring(L"深圳"));

    const char* qw_now = R"({
        "code": "200",
        "fxLink": "https://www.qweather.com/weather/beijing-101010100.html",
        "now": {
            "temp": "21",
            "feelsLike": "20",
            "icon": "101",
            "text": "多云",
            "windSpeed": "9",
            "humidity": "38"
        }
    })";
    WeatherData qw;
    EXPECT_TRUE(ParseQWeatherNowResponse(qw_now, L"北京", qw));
    EXPECT_TRUE(qw.valid);
    EXPECT_NEAR(qw.temp_c, 21.0, 1e-6);
    EXPECT_EQ(qw.humidity, 38);
    EXPECT_EQ(qw.condition_text, std::wstring(L"多云"));
    EXPECT_EQ(qw.provider_fx_link, std::wstring(L"https://www.qweather.com/weather/beijing-101010100.html"));

    WeatherData qd;
    EXPECT_TRUE(ParseQWeatherDailyResponse(R"({"code":"200","daily":[
        {"fxDate":"2026-12-23","sunrise":"07:12","sunset":"17:03","tempMin":"10","tempMax":"24","iconDay":"100","textDay":"晴","uvIndex":"4"},
        {"fxDate":"2026-12-24","tempMin":"8","tempMax":"19","iconDay":"305","textDay":"小雨"}]})", qd));
    EXPECT_TRUE(qd.has_daily_range);
    EXPECT_NEAR(qd.temp_min_c, 10.0, 1e-6);
    EXPECT_NEAR(qd.temp_max_c, 24.0, 1e-6);
    EXPECT_EQ(qd.daily.size(), static_cast<size_t>(2));
    EXPECT_EQ(qd.sunrise, std::wstring(L"07:12"));
    EXPECT_NEAR(qd.uv_index, 4.0, 1e-6);
    EXPECT_EQ(qd.daily[0].weekday, 3); // 2026-12-23 is Wednesday
    EXPECT_EQ(qd.daily[1].icon, WeatherIcon::Rain);

    EXPECT_TRUE(ParseQWeatherHourlyResponse(R"({"code":"200","hourly":[
        {"fxTime":"2026-12-23T15:00+08:00","temp":"21","icon":"100","pop":"10"},
        {"fxTime":"2026-12-23T16:00+08:00","temp":"20","icon":"150","pop":""}]})", qd));
    EXPECT_EQ(qd.hourly.size(), static_cast<size_t>(2));
    EXPECT_EQ(qd.hourly[0].hour, 15);
    EXPECT_EQ(qd.hourly[0].precip_prob, 10);
    EXPECT_EQ(qd.hourly[1].precip_prob, -1);
    EXPECT_EQ(qd.hourly[1].icon, WeatherIcon::ClearNight);

    EXPECT_EQ(NormalizeQWeatherHost(L"https://abc.qweatherapi.com/v7/"), std::wstring(L"abc.qweatherapi.com"));

    const char* msn_json = R"({
        "value": [{
            "responses": [{
                "weather": [{
                    "current": {
                        "temp": 20.0,
                        "feels": 26.0,
                        "rh": 60.0,
                        "windSpd": 7.0,
                        "windDir": 39,
                        "baro": 1020.0,
                        "uv": 4.0,
                        "daytime": "d",
                        "symbol": "d000",
                        "icon": 1,
                        "cap": "\u6674\u6717",
                        "created": "2026-12-23T13:38:47+08:00"
                    },
                    "forecast": {
                        "days": [
                            {
                                "daily": {
                                    "valid": "2026-12-23T00:00:00+08:00",
                                    "tempHi": 22.0,
                                    "tempLo": 15.0,
                                    "symbol": "d100",
                                    "icon": 2,
                                    "pvdrCap": "\u5c40\u90e8\u6674\u6717",
                                    "precip": 0.0,
                                    "day": {"precip": 0.0},
                                    "night": {"precip": 13.0}
                                },
                                "almanac": {
                                    "sunrise": "2026-12-23T06:46:00+08:00",
                                    "sunset": "2026-12-23T17:17:00+08:00"
                                },
                                "hourly": [
                                    {"valid": "2026-12-23T13:00:00+08:00", "temp": 20.0, "symbol": "d000", "icon": 1, "precip": 5.0},
                                    {"valid": "2026-12-23T14:00:00+08:00", "temp": 21.0, "symbol": "d000", "icon": 1, "precip": 0.0},
                                    {"valid": "2026-12-23T15:00:00+08:00", "temp": 22.0, "symbol": "d100", "icon": 2, "precip": 10.0}
                                ]
                            },
                            {
                                "daily": {
                                    "valid": "2026-12-24T00:00:00+08:00",
                                    "tempHi": 19.0,
                                    "tempLo": 14.0,
                                    "symbol": "d300",
                                    "icon": 4,
                                    "pvdrCap": "\u591a\u4e91",
                                    "precip": 17.0,
                                    "day": {"precip": 17.0},
                                    "night": {"precip": 32.0}
                                },
                                "hourly": [
                                    {"valid": "2026-12-24T00:00:00+08:00", "temp": 16.0, "symbol": "n200", "icon": 30, "precip": 15.0}
                                ]
                            }
                        ]
                    }
                }]
            }]
        }]
    })";
    WeatherData msn;
    EXPECT_TRUE(ParseMsnOverviewResponse(msn_json, L"福州", msn));
    EXPECT_TRUE(msn.valid);
    EXPECT_EQ(msn.city, std::wstring(L"福州"));
    EXPECT_NEAR(msn.temp_c, 20.0, 1e-6);
    EXPECT_NEAR(msn.feels_like_c, 26.0, 1e-6);
    EXPECT_EQ(msn.humidity, 60);
    EXPECT_NEAR(msn.wind_kmh, 7.0, 1e-6);
    EXPECT_EQ(msn.wind_dir_deg, 39);
    EXPECT_NEAR(msn.pressure_hpa, 1020.0, 1e-6);
    EXPECT_NEAR(msn.uv_index, 4.0, 1e-6);
    EXPECT_EQ(msn.icon, WeatherIcon::ClearDay);
    EXPECT_EQ(msn.condition_text, std::wstring(L"晴朗"));
    EXPECT_TRUE(msn.has_daily_range);
    EXPECT_NEAR(msn.temp_min_c, 15.0, 1e-6);
    EXPECT_NEAR(msn.temp_max_c, 22.0, 1e-6);
    EXPECT_EQ(msn.sunrise, std::wstring(L"06:46"));
    EXPECT_EQ(msn.sunset, std::wstring(L"17:17"));
    EXPECT_EQ(msn.daily.size(), static_cast<size_t>(2));
    EXPECT_EQ(msn.daily[0].precip_prob, 13);
    EXPECT_EQ(msn.daily[1].precip_prob, 32);
    EXPECT_EQ(msn.hourly.size(), static_cast<size_t>(4)); // current(13) dedups 13:00, then 14, 15, 00
    EXPECT_EQ(msn.hourly[0].hour, 13);
    EXPECT_EQ(msn.hourly[0].precip_prob, 5);
    EXPECT_EQ(msn.hourly[1].hour, 14);
    EXPECT_EQ(msn.hourly[3].icon, WeatherIcon::PartlyCloudyNight);
}

void TestConfigRoundTrip() {
    AppConfig orig;
    orig.provider = WeatherProvider::QWeather;
    orig.location_mode = LocationMode::Manual;
    orig.city_name = L"成都";
    orig.latitude = 30.5728;
    orig.longitude = 104.0668;
    orig.refresh_minutes = 30;
    orig.use_fahrenheit = true;
    orig.web_target = WebTarget::Custom;
    orig.custom_url = L"https://weather.example/{city}";
    orig.qweather_host = L"myhost.qweatherapi.com";
    orig.qweather_key = L"secret-key-123";
    orig.monitor_mode = MonitorMode::Custom;
    orig.selected_monitors = {L"\\\\?\\DISPLAY#DEL4224#1", L"\\\\.\\DISPLAY3"};
    orig.offset_x = 24;
    orig.visual_style = VisualStyle::Transparent;
    orig.ui_theme = UiTheme::Light;
    orig.show_tray_icon = false;

    std::string ini = SerializeConfig(orig);
    AppConfig back = DeserializeConfig(ini);

    EXPECT_EQ(back.provider, orig.provider);
    EXPECT_EQ(back.location_mode, orig.location_mode);
    EXPECT_EQ(back.city_name, orig.city_name);
    EXPECT_NEAR(back.latitude, orig.latitude, 1e-5);
    EXPECT_NEAR(back.longitude, orig.longitude, 1e-5);
    EXPECT_EQ(back.refresh_minutes, 30);
    EXPECT_TRUE(back.use_fahrenheit);
    EXPECT_EQ(back.web_target, WebTarget::Custom);
    EXPECT_EQ(back.custom_url, orig.custom_url);
    EXPECT_EQ(back.qweather_host, orig.qweather_host);
    EXPECT_EQ(back.qweather_key, orig.qweather_key);
    EXPECT_EQ(back.monitor_mode, MonitorMode::Custom);
    EXPECT_EQ(back.selected_monitors.size(), static_cast<size_t>(2));
    EXPECT_EQ(back.selected_monitors[0], orig.selected_monitors[0]);
    EXPECT_EQ(back.selected_monitors[1], orig.selected_monitors[1]);
    EXPECT_EQ(back.offset_x, 24);
    EXPECT_EQ(back.visual_style, VisualStyle::Transparent);
    EXPECT_EQ(back.ui_theme, UiTheme::Light);
    EXPECT_TRUE(!back.show_tray_icon);

    // Clamping test
    AppConfig clamped = DeserializeConfig("refresh_minutes=1\noffset_x=9999\n");
    EXPECT_EQ(clamped.refresh_minutes, 5);
    EXPECT_EQ(clamped.offset_x, 1000);
    EXPECT_EQ(clamped.provider, WeatherProvider::Msn);

    AppConfig msn_cfg;
    msn_cfg.provider = WeatherProvider::Msn;
    EXPECT_EQ(DeserializeConfig(SerializeConfig(msn_cfg)).provider, WeatherProvider::Msn);
}

void TestMultiMonitorSelection() {
    MonitorInfo primary;
    primary.device_name = L"\\\\.\\DISPLAY2";
    primary.stable_id = L"PATH_PRIMARY";
    primary.is_primary = true;

    MonitorInfo secondary;
    secondary.device_name = L"\\\\.\\DISPLAY1";
    secondary.stable_id = L"PATH_SECONDARY";
    secondary.is_primary = false;

    AppConfig cfg;
    // Dual-monitor SecondaryOnly: hides on primary (Argus), shows on secondary
    cfg.monitor_mode = MonitorMode::SecondaryOnly;
    EXPECT_TRUE(!ShouldShowOnMonitor(cfg, primary, 2, true));
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, secondary, 2, true));

    // Single-monitor fallback for SecondaryOnly
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, primary, 1, false));

    cfg.monitor_mode = MonitorMode::PrimaryOnly;
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, primary, 2, true));
    EXPECT_TRUE(!ShouldShowOnMonitor(cfg, secondary, 2, true));

    cfg.monitor_mode = MonitorMode::All;
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, primary, 2, true));
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, secondary, 2, true));

    cfg.monitor_mode = MonitorMode::Custom;
    cfg.selected_monitors = {L"PATH_SECONDARY"};
    EXPECT_TRUE(!ShouldShowOnMonitor(cfg, primary, 2, true));
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, secondary, 2, true));

    // Fallback matching by device_name
    cfg.selected_monitors = {L"\\\\.\\DISPLAY2"};
    EXPECT_TRUE(ShouldShowOnMonitor(cfg, primary, 2, true));
    EXPECT_TRUE(!ShouldShowOnMonitor(cfg, secondary, 2, true));
}

void TestFullscreenDetection() {
    auto make_hwnd = [](uintptr_t id) { return reinterpret_cast<HWND>(id); };

    MonitorInfo primary;
    primary.monitor_rect = RECT{0, 0, 1920, 1080};
    primary.taskbar_hwnd = make_hwnd(0x1001);
    primary.taskbar_visible = true;

    MonitorInfo secondary;
    secondary.monitor_rect = RECT{1920, 0, 3840, 1080};
    secondary.taskbar_hwnd = make_hwnd(0x1002);
    secondary.taskbar_visible = true;

    auto make_win = [](HWND hwnd, RECT rc, const wchar_t* cls) {
        WindowZEntry e;
        e.hwnd = hwnd;
        e.rect = rc;
        e.class_name = cls;
        e.visible = true;
        return e;
    };

    // 1. Secondary has fullscreen window above Shell_SecondaryTrayWnd while foreground is on primary
    {
        std::vector<WindowZEntry> z = {
            make_win(make_hwnd(0x2001), RECT{100, 100, 1200, 800}, L"Chrome_WidgetWin_1"),
            make_win(primary.taskbar_hwnd, RECT{0, 1032, 1920, 1080}, L"Shell_TrayWnd"),
            make_win(make_hwnd(0x2002), secondary.monitor_rect, L"Chrome_WidgetWin_1"),
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(IsMonitorCoveredByFullscreen(secondary, z));
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(primary, z));
    }

    // 2. Normal desktop where taskbar is above non-fullscreen windows
    {
        std::vector<WindowZEntry> z = {
            make_win(primary.taskbar_hwnd, RECT{0, 1032, 1920, 1080}, L"Shell_TrayWnd"),
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
            make_win(make_hwnd(0x2002), RECT{1920, 0, 3840, 1032}, L"Chrome_WidgetWin_1"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(primary, z));
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 3. Buried fullscreen window below the monitor's visible taskbar
    {
        std::vector<WindowZEntry> z = {
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
            make_win(make_hwnd(0x2002), secondary.monitor_rect, L"Chrome_WidgetWin_1"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 4. Small always-on-top window (e.g. PiP) above a fullscreen window on secondary
    {
        std::vector<WindowZEntry> z = {
            make_win(make_hwnd(0x2010), RECT{2000, 100, 2400, 325}, L"PiPWindow"),
            make_win(make_hwnd(0x2002), secondary.monitor_rect, L"mpv"),
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 5. Cloaked fullscreen window above taskbar
    {
        WindowZEntry cloaked = make_win(make_hwnd(0x2002), secondary.monitor_rect, L"ApplicationFrameWindow");
        cloaked.cloaked = true;
        std::vector<WindowZEntry> z = {
            cloaked,
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 6. Click-through overlay covering monitor above taskbar
    {
        WindowZEntry overlay = make_win(make_hwnd(0x2002), secondary.monitor_rect, L"DimOverlay");
        overlay.ex_style = WS_EX_LAYERED | WS_EX_TRANSPARENT;
        std::vector<WindowZEntry> z = {
            overlay,
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 7. Non-activatable tool overlay covering monitor above taskbar
    {
        WindowZEntry tool = make_win(make_hwnd(0x2002), secondary.monitor_rect, L"FloatingTool");
        tool.ex_style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        std::vector<WindowZEntry> z = {
            tool,
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 8. Zero-alpha layered window covering monitor above taskbar
    {
        WindowZEntry invisible = make_win(make_hwnd(0x2002), secondary.monitor_rect, L"LayeredGhost");
        invisible.ex_style = WS_EX_LAYERED;
        invisible.zero_alpha = true;
        std::vector<WindowZEntry> z = {
            invisible,
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 9. Same-process window and ignored shell classes
    {
        WindowZEntry self_win = make_win(make_hwnd(0x2002), secondary.monitor_rect, L"SelfOverlay");
        self_win.same_process = true;
        std::vector<WindowZEntry> z = {
            self_win,
            make_win(make_hwnd(0x2003), secondary.monitor_rect, L"Progman"),
            make_win(make_hwnd(0x2004), secondary.monitor_rect, L"WorkerW"),
            make_win(make_hwnd(0x2005), secondary.monitor_rect, L"Windows.UI.Core.CoreWindow"),
            make_win(make_hwnd(0x2006), secondary.monitor_rect, L"EdgeUiInputTopWndClass"),
            make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd"),
        };
        EXPECT_TRUE(!IsMonitorCoveredByFullscreen(secondary, z));
    }

    // 10. Cloaked/hidden taskbar does not stop detection before a fullscreen window behind it
    {
        WindowZEntry cloaked_tb = make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd");
        cloaked_tb.cloaked = true;
        WindowZEntry hidden_tb = make_win(secondary.taskbar_hwnd, RECT{1920, 1032, 3840, 1080}, L"Shell_SecondaryTrayWnd");
        hidden_tb.visible = false;

        std::vector<WindowZEntry> z_cloaked = {
            cloaked_tb,
            make_win(make_hwnd(0x2002), secondary.monitor_rect, L"GameWindow"),
        };
        std::vector<WindowZEntry> z_hidden = {
            hidden_tb,
            make_win(make_hwnd(0x2002), secondary.monitor_rect, L"GameWindow"),
        };
        EXPECT_TRUE(IsMonitorCoveredByFullscreen(secondary, z_cloaked));
        EXPECT_TRUE(IsMonitorCoveredByFullscreen(secondary, z_hidden));
    }
}

} // namespace

int main() {
    TestJsonLite();
    TestWeatherTypes();
    TestWeatherParsers();
    TestConfigRoundTrip();
    TestMultiMonitorSelection();
    TestFullscreenDetection();

    std::cout << "Tests finished: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
