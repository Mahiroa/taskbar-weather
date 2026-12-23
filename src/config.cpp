#include "config.h"

#include "weather_types.h"

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"TaskbarWeather";

std::string TrimAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return std::string(s.substr(start, end - start));
}

bool ToBool(std::string_view v, bool def) {
    if (v == "1" || v == "true" || v == "TRUE" || v == "yes") return true;
    if (v == "0" || v == "false" || v == "FALSE" || v == "no") return false;
    return def;
}

int ToInt(const std::string& v, int def) {
    if (v.empty()) return def;
    char* end = nullptr;
    long n = std::strtol(v.c_str(), &end, 10);
    return (end != v.c_str()) ? static_cast<int>(n) : def;
}

double ToDouble(const std::string& v, double def) {
    if (v.empty()) return def;
    char* end = nullptr;
    double n = std::strtod(v.c_str(), &end);
    return (end != v.c_str()) ? n : def;
}

std::string JoinWideList(const std::vector<std::wstring>& list, char delim) {
    std::string out;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) out.push_back(delim);
        out += WideToUtf8(list[i]);
    }
    return out;
}

std::vector<std::wstring> SplitWideList(std::string_view s, char delim) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t pos = s.find(delim, start);
        std::string_view part = (pos == std::string_view::npos) ? s.substr(start) : s.substr(start, pos - start);
        std::string trimmed = TrimAscii(part);
        if (!trimmed.empty()) {
            out.push_back(Utf8ToWide(trimmed));
        }
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return out;
}

const char* ProviderToStr(WeatherProvider p) {
    switch (p) {
        case WeatherProvider::QWeather: return "qweather";
        case WeatherProvider::OpenMeteo: return "open-meteo";
        case WeatherProvider::Msn:
        default: return "msn";
    }
}
WeatherProvider StrToProvider(std::string_view s) {
    if (s == "qweather") return WeatherProvider::QWeather;
    if (s == "open-meteo") return WeatherProvider::OpenMeteo;
    return WeatherProvider::Msn;
}

const char* LocationModeToStr(LocationMode m) {
    return m == LocationMode::Manual ? "manual" : "auto";
}
LocationMode StrToLocationMode(std::string_view s) {
    return (s == "manual") ? LocationMode::Manual : LocationMode::AutoIp;
}

const char* WebTargetToStr(WebTarget t) {
    switch (t) {
        case WebTarget::Windy: return "windy";
        case WebTarget::QWeather: return "qweather";
        case WebTarget::Custom: return "custom";
        case WebTarget::Msn:
        default: return "msn";
    }
}
WebTarget StrToWebTarget(std::string_view s) {
    if (s == "windy") return WebTarget::Windy;
    if (s == "qweather") return WebTarget::QWeather;
    if (s == "custom") return WebTarget::Custom;
    return WebTarget::Msn;
}

const char* MonitorModeToStr(MonitorMode m) {
    switch (m) {
        case MonitorMode::PrimaryOnly: return "primary";
        case MonitorMode::All: return "all";
        case MonitorMode::Custom: return "custom";
        case MonitorMode::SecondaryOnly:
        default: return "secondary";
    }
}
MonitorMode StrToMonitorMode(std::string_view s) {
    if (s == "primary") return MonitorMode::PrimaryOnly;
    if (s == "all") return MonitorMode::All;
    if (s == "custom") return MonitorMode::Custom;
    return MonitorMode::SecondaryOnly;
}

const char* VisualStyleToStr(VisualStyle v) {
    return (v == VisualStyle::Transparent) ? "transparent" : "card";
}
VisualStyle StrToVisualStyle(std::string_view s) {
    return (s == "transparent") ? VisualStyle::Transparent : VisualStyle::Card;
}

const char* UiThemeToStr(UiTheme t) {
    switch (t) {
        case UiTheme::Auto: return "auto";
        case UiTheme::Light: return "light";
        case UiTheme::Dark:
        default: return "dark";
    }
}
UiTheme StrToUiTheme(std::string_view s) {
    if (s == "auto") return UiTheme::Auto;
    if (s == "light") return UiTheme::Light;
    return UiTheme::Dark;
}

} // namespace

void ClampConfig(AppConfig& cfg) {
    cfg.refresh_minutes = std::clamp(cfg.refresh_minutes, 5, 120);
    cfg.offset_x = std::clamp(cfg.offset_x, 0, 1000);
    cfg.latitude = std::clamp(cfg.latitude, -90.0, 90.0);
    cfg.longitude = std::clamp(cfg.longitude, -180.0, 180.0);
}

std::string SerializeConfig(const AppConfig& cfg_in) {
    AppConfig cfg = cfg_in;
    ClampConfig(cfg);

    std::ostringstream oss;
    char num_buf[64]{};

    oss << "[General]\n";
    oss << "provider=" << ProviderToStr(cfg.provider) << "\n";
    oss << "location_mode=" << LocationModeToStr(cfg.location_mode) << "\n";
    oss << "city_name=" << WideToUtf8(cfg.city_name) << "\n";
    std::snprintf(num_buf, sizeof(num_buf), "%.6f", cfg.latitude);
    oss << "latitude=" << num_buf << "\n";
    std::snprintf(num_buf, sizeof(num_buf), "%.6f", cfg.longitude);
    oss << "longitude=" << num_buf << "\n";
    oss << "refresh_minutes=" << cfg.refresh_minutes << "\n";
    oss << "temp_unit=" << (cfg.use_fahrenheit ? "F" : "C") << "\n";
    oss << "web_target=" << WebTargetToStr(cfg.web_target) << "\n";
    oss << "custom_url=" << WideToUtf8(cfg.custom_url) << "\n";
    oss << "qweather_host=" << WideToUtf8(cfg.qweather_host) << "\n";
    oss << "qweather_key=" << WideToUtf8(cfg.qweather_key) << "\n";
    oss << "monitor_mode=" << MonitorModeToStr(cfg.monitor_mode) << "\n";
    oss << "selected_monitors=" << JoinWideList(cfg.selected_monitors, '|') << "\n";
    oss << "offset_x=" << cfg.offset_x << "\n";
    oss << "visual_style=" << VisualStyleToStr(cfg.visual_style) << "\n";
    oss << "ui_theme=" << UiThemeToStr(cfg.ui_theme) << "\n";
    oss << "show_tray_icon=" << (cfg.show_tray_icon ? "1" : "0") << "\n";
    oss << "auto_start=" << (cfg.auto_start ? "1" : "0") << "\n";
    return oss.str();
}

AppConfig DeserializeConfig(std::string_view ini_utf8) {
    AppConfig cfg;

    // Strip optional UTF-8 BOM
    if (ini_utf8.size() >= 3 &&
        static_cast<unsigned char>(ini_utf8[0]) == 0xEF &&
        static_cast<unsigned char>(ini_utf8[1]) == 0xBB &&
        static_cast<unsigned char>(ini_utf8[2]) == 0xBF) {
        ini_utf8.remove_prefix(3);
    }

    size_t pos = 0;
    while (pos < ini_utf8.size()) {
        size_t nl = ini_utf8.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos) ? ini_utf8.substr(pos) : ini_utf8.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? ini_utf8.size() : nl + 1;

        std::string trimmed = TrimAscii(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#' || trimmed[0] == '[') {
            continue;
        }
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        std::string key = TrimAscii(std::string_view(trimmed).substr(0, eq));
        std::string val = TrimAscii(std::string_view(trimmed).substr(eq + 1));

        if (key == "provider") cfg.provider = StrToProvider(val);
        else if (key == "location_mode") cfg.location_mode = StrToLocationMode(val);
        else if (key == "city_name") cfg.city_name = Utf8ToWide(val);
        else if (key == "latitude") cfg.latitude = ToDouble(val, cfg.latitude);
        else if (key == "longitude") cfg.longitude = ToDouble(val, cfg.longitude);
        else if (key == "refresh_minutes") cfg.refresh_minutes = ToInt(val, cfg.refresh_minutes);
        else if (key == "temp_unit") cfg.use_fahrenheit = (val == "F" || val == "f");
        else if (key == "web_target") cfg.web_target = StrToWebTarget(val);
        else if (key == "custom_url") cfg.custom_url = Utf8ToWide(val);
        else if (key == "qweather_host") cfg.qweather_host = Utf8ToWide(val);
        else if (key == "qweather_key") cfg.qweather_key = Utf8ToWide(val);
        else if (key == "monitor_mode") cfg.monitor_mode = StrToMonitorMode(val);
        else if (key == "selected_monitors") cfg.selected_monitors = SplitWideList(val, '|');
        else if (key == "offset_x") cfg.offset_x = ToInt(val, cfg.offset_x);
        else if (key == "visual_style") cfg.visual_style = StrToVisualStyle(val);
        else if (key == "ui_theme") cfg.ui_theme = StrToUiTheme(val);
        else if (key == "show_tray_icon") cfg.show_tray_icon = ToBool(val, cfg.show_tray_icon);
        else if (key == "auto_start") cfg.auto_start = ToBool(val, cfg.auto_start);
    }

    ClampConfig(cfg);
    return cfg;
}

std::wstring GetExecutablePath() {
    std::wstring buf(MAX_PATH, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

std::wstring GetConfigFilePath() {
    std::wstring exe_path = GetExecutablePath();
    if (!exe_path.empty()) {
        std::wstring exe_dir = exe_path;
        size_t slash = exe_dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            exe_dir.resize(slash);
            std::wstring portable_marker = exe_dir + L"\\portable.mode";
            if (GetFileAttributesW(portable_marker.c_str()) != INVALID_FILE_ATTRIBUTES) {
                return exe_dir + L"\\config.ini";
            }
        }
    }

    PWSTR appdata = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata) {
        dir = appdata;
        CoTaskMemFree(appdata);
        dir += L"\\TaskbarWeather";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\config.ini";
    }
    return L"config.ini";
}

AppConfig LoadConfig() {
    std::wstring path = GetConfigFilePath();
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    AppConfig cfg;
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD size = GetFileSize(hf, nullptr);
        if (size > 0 && size < 1024 * 1024) {
            std::string content(size, '\0');
            DWORD read = 0;
            if (ReadFile(hf, content.data(), size, &read, nullptr)) {
                content.resize(read);
                cfg = DeserializeConfig(content);
            }
        }
        CloseHandle(hf);
    }
    cfg.auto_start = IsAutoStartEnabled();
    return cfg;
}

bool SaveConfig(const AppConfig& cfg) {
    std::wstring path = GetConfigFilePath();
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirectoryW(path.substr(0, slash).c_str(), nullptr);
    }
    std::string data = SerializeConfig(cfg);
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(hf, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    CloseHandle(hf);
    return ok && written == data.size();
}

bool IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t buf[1024]{};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LONG rc = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0';
}

bool SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if (enable) {
        std::wstring exe = GetExecutablePath();
        if (exe.empty()) {
            RegCloseKey(hKey);
            return false;
        }
        std::wstring cmd = L"\"" + exe + L"\"";
        rc = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(hKey, kRunValueName);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}
