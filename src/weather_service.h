#pragma once

#include "config.h"
#include "weather_types.h"

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// Pure JSON parsing functions (exported for unit tests)
bool ParseOpenMeteoResponse(std::string_view json_body, const std::wstring& city, WeatherData& out);
std::vector<GeoLocation> ParseOpenMeteoGeocoding(std::string_view json_body);
bool ParseIpWhoIsResponse(std::string_view json_body, GeoLocation& out);
bool ParseIpApiResponse(std::string_view json_body, GeoLocation& out);
bool ParseQWeatherNowResponse(std::string_view json_body, const std::wstring& city, WeatherData& out);
// Fills today's min/max, sunrise/sunset, UV and the multi-day forecast list
bool ParseQWeatherDailyResponse(std::string_view json_body, WeatherData& io);
// Fills the next-24h hourly forecast list
bool ParseQWeatherHourlyResponse(std::string_view json_body, WeatherData& io);
bool ParseMsnOverviewResponse(std::string_view json_body, const std::wstring& city, WeatherData& out);

std::wstring NormalizeQWeatherHost(std::wstring host);

// Live network fetch functions
bool FetchAutoLocation(GeoLocation& out, std::wstring& error, const std::atomic<bool>* cancel_flag = nullptr);
std::vector<GeoLocation> SearchCity(const std::wstring& query, std::wstring& error, const std::atomic<bool>* cancel_flag = nullptr);
WeatherData FetchWeather(const AppConfig& cfg, GeoLocation& cached_auto_loc, bool& has_cached_auto_loc,
                         const std::atomic<bool>* cancel_flag = nullptr);

// Reusable single-thread background worker
class WeatherWorker {
public:
    WeatherWorker();
    ~WeatherWorker();

    WeatherWorker(const WeatherWorker&) = delete;
    WeatherWorker& operator=(const WeatherWorker&) = delete;

    void Start(HWND notify_hwnd);
    void Stop();
    void RequestRefresh(const AppConfig& cfg, bool force_relocate = false);

    // Ownership transferred to receiver of WM_APP_WEATHER_UPDATED via lParam (delete after reading)
private:
    void ThreadMain();

    HWND notify_hwnd_ = nullptr;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool stopping_ = false;
    bool pending_ = false;
    bool force_relocate_ = false;
    AppConfig pending_cfg_;
    std::atomic<bool> cancel_flag_{false};

    GeoLocation cached_auto_loc_;
    bool has_cached_auto_loc_ = false;
};
