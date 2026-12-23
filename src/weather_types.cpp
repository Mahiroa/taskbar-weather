#include "weather_types.h"

#include "config.h"

#include <windows.h>
#include <cmath>
#include <cstdio>

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring UrlEncodeUtf8(std::wstring_view input) {
    std::string utf8 = WideToUtf8(input);
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    out.reserve(utf8.size() * 3);
    for (unsigned char c : utf8) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<wchar_t>(c));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

WeatherCondition MapWmoCodeToZh(int code, bool is_day) {
    switch (code) {
        case 0:
            return {is_day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight, L"晴"};
        case 1:
            return {is_day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight, L"晴朗"};
        case 2:
            return {is_day ? WeatherIcon::PartlyCloudyDay : WeatherIcon::PartlyCloudyNight, L"多云"};
        case 3:
            return {WeatherIcon::Cloudy, L"阴"};
        case 45:
            return {WeatherIcon::Fog, L"雾"};
        case 48:
            return {WeatherIcon::Fog, L"冻雾"};
        case 51:
            return {WeatherIcon::Drizzle, L"毛毛雨"};
        case 53:
            return {WeatherIcon::Drizzle, L"细雨"};
        case 55:
            return {WeatherIcon::Drizzle, L"较强细雨"};
        case 56:
        case 57:
            return {WeatherIcon::Drizzle, L"冻毛毛雨"};
        case 61:
            return {WeatherIcon::Rain, L"小雨"};
        case 63:
            return {WeatherIcon::Rain, L"中雨"};
        case 65:
            return {WeatherIcon::HeavyRain, L"大雨"};
        case 66:
        case 67:
            return {WeatherIcon::Rain, L"冻雨"};
        case 71:
            return {WeatherIcon::Snow, L"小雪"};
        case 73:
            return {WeatherIcon::Snow, L"中雪"};
        case 75:
            return {WeatherIcon::Snow, L"大雪"};
        case 77:
            return {WeatherIcon::Snow, L"米雪"};
        case 80:
            return {WeatherIcon::Rain, L"小阵雨"};
        case 81:
            return {WeatherIcon::Rain, L"阵雨"};
        case 82:
            return {WeatherIcon::HeavyRain, L"强阵雨"};
        case 85:
            return {WeatherIcon::Snow, L"阵雪"};
        case 86:
            return {WeatherIcon::Snow, L"强阵雪"};
        case 95:
            return {WeatherIcon::Thunderstorm, L"雷阵雨"};
        case 96:
        case 99:
            return {WeatherIcon::Thunderstorm, L"雷雨伴冰雹"};
        default:
            return {WeatherIcon::Unknown, L"未知"};
    }
}

WeatherCondition MapQWeatherIconCode(int code, bool is_day) {
    if (code == 100 || code == 150) {
        return {is_day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight, L"晴"};
    }
    if (code == 101 || code == 102 || code == 103 || code == 151 || code == 152 || code == 153) {
        return {is_day ? WeatherIcon::PartlyCloudyDay : WeatherIcon::PartlyCloudyNight, L"多云"};
    }
    if (code == 104) {
        return {WeatherIcon::Cloudy, L"阴"};
    }
    if (code == 300 || code == 301 || code == 305 || code == 306 || code == 309 || code == 314 ||
        code == 350 || code == 351 || code == 399) {
        return {code == 309 ? WeatherIcon::Drizzle : WeatherIcon::Rain, L"雨"};
    }
    if (code == 302 || code == 303 || code == 304) {
        return {WeatherIcon::Thunderstorm, L"雷阵雨"};
    }
    if (code == 307 || code == 308 || code == 310 || code == 311 || code == 312 ||
        code == 315 || code == 316 || code == 317 || code == 318) {
        return {WeatherIcon::HeavyRain, L"大雨"};
    }
    if (code == 313 || code == 404 || code == 405 || code == 406 || code == 456) {
        return {WeatherIcon::Snow, L"雨夹雪"};
    }
    if (code >= 400 && code <= 499) {
        return {WeatherIcon::Snow, L"雪"};
    }
    if (code >= 500 && code <= 515) {
        return {WeatherIcon::Fog, L"雾霾"};
    }
    return {WeatherIcon::Unknown, L"未知"};
}

WeatherIcon MapMsnWeatherIcon(std::string_view symbol, int icon_code, bool is_day) {
    // Foreca / MSN 4-char symbol: [d|n][cloud 0-6][intensity 0-4][type 0-2]
    if (symbol.size() >= 4 && (symbol[0] == 'd' || symbol[0] == 'n')) {
        const bool sym_day = (symbol[0] != 'n');
        const char cloud = symbol[1];
        const char inten = symbol[2];
        const char ptype = symbol[3];
        if (cloud == '6') return WeatherIcon::Fog;
        if (inten == '4') return WeatherIcon::Thunderstorm;
        if (inten >= '1' && inten <= '3') {
            if (ptype == '2') return WeatherIcon::Snow;
            if (inten == '3') return WeatherIcon::HeavyRain;
            if (inten == '2') return WeatherIcon::Rain;
            return WeatherIcon::Drizzle;
        }
        if (cloud == '0') return sym_day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight;
        if (cloud == '1' || cloud == '2') return sym_day ? WeatherIcon::PartlyCloudyDay : WeatherIcon::PartlyCloudyNight;
        if (cloud == '3' || cloud == '4' || cloud == '5') return WeatherIcon::Cloudy;
    }

    // Fallback on MSN numeric icon codes
    switch (icon_code) {
        case 1:
        case 28:
            return is_day ? WeatherIcon::ClearDay : WeatherIcon::ClearNight;
        case 2:
        case 3:
        case 29:
        case 30:
        case 31:
            return is_day ? WeatherIcon::PartlyCloudyDay : WeatherIcon::PartlyCloudyNight;
        case 4:
        case 5:
        case 32:
            return WeatherIcon::Cloudy;
        case 6:
        case 7:
        case 8:
        case 9:
        case 10:
        case 11:
            return WeatherIcon::Fog;
        case 12:
        case 13:
        case 14:
        case 18:
        case 19:
        case 20:
            return WeatherIcon::Rain;
        case 21:
        case 22:
        case 23:
            return WeatherIcon::HeavyRain;
        case 15:
        case 16:
        case 17:
        case 24:
        case 25:
        case 26:
        case 45:
        case 46:
        case 47:
            return WeatherIcon::Snow;
        case 27:
        case 38:
        case 39:
        case 40:
        case 41:
        case 42:
        case 43:
        case 44:
            return WeatherIcon::Thunderstorm;
        default:
            return WeatherIcon::Unknown;
    }
}

std::wstring FormatTemp(double temp_c, bool use_fahrenheit, bool with_unit) {
    double val = use_fahrenheit ? (temp_c * 9.0 / 5.0 + 32.0) : temp_c;
    int rounded = static_cast<int>(std::llround(val));
    if (rounded == 0) rounded = 0; // avoid -0
    wchar_t buf[32]{};
    if (with_unit) {
        std::swprintf(buf, ARRAYSIZE(buf), L"%d°%c", rounded, use_fahrenheit ? L'F' : L'C');
    } else {
        std::swprintf(buf, ARRAYSIZE(buf), L"%d°", rounded);
    }
    return buf;
}

std::wstring FormatCoord(double val, int decimals) {
    wchar_t buf[64]{};
    wchar_t fmt[16]{};
    std::swprintf(fmt, ARRAYSIZE(fmt), L"%%.%df", decimals);
    std::swprintf(buf, ARRAYSIZE(buf), fmt, val);
    return buf;
}

static void ReplaceAll(std::wstring& s, std::wstring_view from, std::wstring_view to) {
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

std::wstring BuildWeatherWebUrl(const AppConfig& cfg, const WeatherData& data) {
    double lat = data.valid ? data.latitude : cfg.latitude;
    double lon = data.valid ? data.longitude : cfg.longitude;
    const std::wstring& city = (!data.city.empty()) ? data.city : cfg.city_name;

    std::wstring lat_str = FormatCoord(lat, 4);
    std::wstring lon_str = FormatCoord(lon, 4);

    switch (cfg.web_target) {
        case WebTarget::QWeather:
            if (!data.provider_fx_link.empty()) {
                return data.provider_fx_link;
            }
            return L"https://www.qweather.com/";
        case WebTarget::Windy:
            return L"https://www.windy.com/?" + lat_str + L"," + lon_str + L",10";
        case WebTarget::Custom:
            if (!cfg.custom_url.empty()) {
                std::wstring url = cfg.custom_url;
                ReplaceAll(url, L"{lat}", lat_str);
                ReplaceAll(url, L"{lon}", lon_str);
                ReplaceAll(url, L"{city}", UrlEncodeUtf8(city));
                return url;
            }
            [[fallthrough]];
        case WebTarget::Msn:
        default:
            return L"https://www.msn.com/zh-cn/weather/search?q=" + lat_str + L"," + lon_str;
    }
}

int DayOfWeek(int y, int m, int d) {
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 1 || m > 12) return 0;
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static bool ParseDigits(std::string_view s, size_t pos, size_t count, int& out) {
    if (pos + count > s.size()) return false;
    int v = 0;
    for (size_t i = 0; i < count; ++i) {
        char c = s[pos + i];
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

bool ParseIsoDate(std::string_view s, int& y, int& m, int& d) {
    if (s.size() < 10 || s[4] != '-' || s[7] != '-') return false;
    return ParseDigits(s, 0, 4, y) && ParseDigits(s, 5, 2, m) && ParseDigits(s, 8, 2, d);
}

int ParseIsoHour(std::string_view s) {
    size_t t = s.find('T');
    if (t == std::string_view::npos) return -1;
    int h = -1;
    if (!ParseDigits(s, t + 1, 2, h)) return -1;
    return (h >= 0 && h < 24) ? h : -1;
}

std::wstring ExtractHHMM(std::string_view s) {
    size_t t = s.find('T');
    size_t pos = (t == std::string_view::npos) ? 0 : t + 1;
    int h = 0, m = 0;
    if (!ParseDigits(s, pos, 2, h) || pos + 2 >= s.size() || s[pos + 2] != ':' || !ParseDigits(s, pos + 3, 2, m)) {
        return {};
    }
    wchar_t buf[8]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%02d:%02d", h, m);
    return buf;
}

std::wstring WindDirectionZh(int deg) {
    if (deg < 0) return L"风速";
    static const wchar_t* kDirs[] = {L"北风", L"东北风", L"东风", L"东南风", L"南风", L"西南风", L"西风", L"西北风"};
    int idx = static_cast<int>(std::lround((deg % 360) / 45.0)) % 8;
    return kDirs[idx];
}

std::wstring UvLevelZh(double uv) {
    if (uv < 0) return L"";
    if (uv < 3) return L"弱";
    if (uv < 6) return L"中等";
    if (uv < 8) return L"强";
    if (uv < 11) return L"很强";
    return L"极强";
}

std::wstring WeekdayLabelZh(int index_from_today, int weekday) {
    if (index_from_today == 0) return L"今天";
    if (index_from_today == 1) return L"明天";
    static const wchar_t* kNames[] = {L"周日", L"周一", L"周二", L"周三", L"周四", L"周五", L"周六"};
    return kNames[((weekday % 7) + 7) % 7];
}

std::wstring GetCurrentLocalTimeHHMM() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[16]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%02u:%02u", st.wHour, st.wMinute);
    return buf;
}
