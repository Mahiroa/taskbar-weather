#pragma once

#include <string>
#include <string_view>
#include <vector>

struct AppConfig;

enum class WeatherIcon {
    ClearDay,
    ClearNight,
    PartlyCloudyDay,
    PartlyCloudyNight,
    Cloudy,
    Fog,
    Drizzle,
    Rain,
    HeavyRain,
    Snow,
    Thunderstorm,
    Unknown
};

struct WeatherCondition {
    WeatherIcon icon = WeatherIcon::Unknown;
    std::wstring text;
};

struct HourlyPoint {
    int hour = 0;                 // local hour 0-23
    double temp_c = 0.0;
    int precip_prob = -1;         // percent, -1 = unknown
    WeatherIcon icon = WeatherIcon::Unknown;
};

struct DailyPoint {
    int year = 0;
    int month = 0;
    int day = 0;
    int weekday = 0;              // 0 = Sunday
    double min_c = 0.0;
    double max_c = 0.0;
    int precip_prob = -1;         // percent, -1 = unknown
    WeatherIcon icon = WeatherIcon::Unknown;
    std::wstring text;
};

struct WeatherData {
    bool valid = false;
    std::wstring city;
    double latitude = 0.0;
    double longitude = 0.0;
    double temp_c = 0.0;
    double feels_like_c = 0.0;
    double temp_min_c = 0.0;
    double temp_max_c = 0.0;
    bool has_daily_range = false;
    int humidity = 0;
    double wind_kmh = 0.0;
    int wind_dir_deg = -1;        // -1 = unknown
    double pressure_hpa = 0.0;    // 0 = unknown
    double uv_index = -1.0;       // -1 = unknown (today's max)
    std::wstring sunrise;         // "HH:MM"
    std::wstring sunset;          // "HH:MM"
    std::vector<HourlyPoint> hourly; // next 24h starting from the current hour
    std::vector<DailyPoint> daily;   // up to 7 days starting today
    int wmo_code = -1;
    bool is_day = true;
    WeatherIcon icon = WeatherIcon::Unknown;
    std::wstring condition_text;
    std::wstring web_url;
    std::wstring provider_fx_link;
    std::wstring updated_time;
    std::wstring error_message;
};

struct GeoLocation {
    std::wstring name;
    std::wstring region;
    std::wstring country;
    double lat = 0.0;
    double lon = 0.0;
};

std::wstring Utf8ToWide(std::string_view utf8);
std::string WideToUtf8(std::wstring_view wide);
std::wstring UrlEncodeUtf8(std::wstring_view input);

WeatherCondition MapWmoCodeToZh(int code, bool is_day);
WeatherCondition MapQWeatherIconCode(int code, bool is_day);
WeatherIcon MapMsnWeatherIcon(std::string_view symbol, int icon_code, bool is_day);

std::wstring FormatTemp(double temp_c, bool use_fahrenheit, bool with_unit = true);
std::wstring FormatCoord(double val, int decimals = 4);
std::wstring BuildWeatherWebUrl(const AppConfig& cfg, const WeatherData& data);
std::wstring GetCurrentLocalTimeHHMM();

// Forecast helpers
int DayOfWeek(int year, int month, int day);            // 0 = Sunday
bool ParseIsoDate(std::string_view s, int& y, int& m, int& d);
int ParseIsoHour(std::string_view s);                    // "YYYY-MM-DDTHH:MM" -> HH, -1 on failure
std::wstring ExtractHHMM(std::string_view s);            // "...T07:31" or "07:31" -> L"07:31"
std::wstring WindDirectionZh(int deg);                   // 45 -> L"东北风"
std::wstring UvLevelZh(double uv);                       // 3 -> L"中等"
std::wstring WeekdayLabelZh(int index_from_today, int weekday);
