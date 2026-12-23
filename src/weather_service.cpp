#include "weather_service.h"

#include "http_client.h"
#include "json_lite.h"
#include "resource.h"

#include <algorithm>
#include <cstdio>

namespace {

std::wstring TrimWide(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\r' || s.front() == L'\n')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n')) {
        s.pop_back();
    }
    return s;
}

} // namespace

std::wstring NormalizeQWeatherHost(std::wstring host) {
    host = TrimWide(std::move(host));
    if (host.rfind(L"https://", 0) == 0) host.erase(0, 8);
    else if (host.rfind(L"http://", 0) == 0) host.erase(0, 7);
    while (!host.empty() && host.back() == L'/') host.pop_back();
    size_t slash = host.find(L'/');
    if (slash != std::wstring::npos) host.resize(slash);
    return host;
}

bool ParseOpenMeteoResponse(std::string_view json_body, const std::wstring& city, WeatherData& out) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;

    const auto* current = root->get("current");
    if (!current || !current->is_object()) return false;

    const auto* temp = current->get("temperature_2m");
    if (!temp || !temp->is_number()) return false;

    WeatherData data;
    data.valid = true;
    data.city = city;
    data.latitude = root->at_or("latitude").as_double(0.0);
    data.longitude = root->at_or("longitude").as_double(0.0);
    data.temp_c = temp->as_double(0.0);
    data.feels_like_c = current->at_or("apparent_temperature").as_double(data.temp_c);
    data.humidity = current->at_or("relative_humidity_2m").as_int(0);
    data.wind_kmh = current->at_or("wind_speed_10m").as_double(0.0);
    data.wind_dir_deg = current->contains("wind_direction_10m")
        ? current->at_or("wind_direction_10m").as_int(-1) : -1;
    data.pressure_hpa = current->at_or("surface_pressure").as_double(0.0);
    data.wmo_code = current->at_or("weather_code").as_int(-1);
    data.is_day = current->at_or("is_day").as_int(1) != 0;

    auto cond = MapWmoCodeToZh(data.wmo_code, data.is_day);
    data.icon = cond.icon;
    data.condition_text = std::move(cond.text);

    if (const auto* daily = root->get("daily"); daily && daily->is_object()) {
        const auto* mins = daily->get("temperature_2m_min");
        const auto* maxs = daily->get("temperature_2m_max");
        if (mins && mins->is_array() && maxs && maxs->is_array()) {
            const auto* min_arr = mins->as_array();
            const auto* max_arr = maxs->as_array();
            if (!min_arr->empty() && !max_arr->empty() &&
                (*min_arr)[0].is_number() && (*max_arr)[0].is_number()) {
                data.temp_min_c = (*min_arr)[0].as_double();
                data.temp_max_c = (*max_arr)[0].as_double();
                data.has_daily_range = true;
            }

            const auto* times = daily->get("time");
            const auto* codes = daily->get("weather_code");
            const auto* pops = daily->get("precipitation_probability_max");
            const auto* rises = daily->get("sunrise");
            const auto* sets = daily->get("sunset");
            const auto* uvs = daily->get("uv_index_max");
            auto arr_at = [](const json::Value* v, size_t i) -> const json::Value* {
                if (!v || !v->is_array() || i >= v->as_array()->size()) return nullptr;
                return &(*v->as_array())[i];
            };
            size_t n = std::min(min_arr->size(), max_arr->size());
            for (size_t i = 0; i < n && i < 7; ++i) {
                if (!(*min_arr)[i].is_number() || !(*max_arr)[i].is_number()) break;
                DailyPoint dp;
                dp.min_c = (*min_arr)[i].as_double();
                dp.max_c = (*max_arr)[i].as_double();
                if (const auto* t = arr_at(times, i)) {
                    if (ParseIsoDate(t->as_string(), dp.year, dp.month, dp.day)) {
                        dp.weekday = DayOfWeek(dp.year, dp.month, dp.day);
                    }
                }
                if (const auto* c = arr_at(codes, i)) {
                    auto dcond = MapWmoCodeToZh(c->as_int(-1), true);
                    dp.icon = dcond.icon;
                    dp.text = std::move(dcond.text);
                }
                if (const auto* p = arr_at(pops, i); p && p->is_number()) {
                    dp.precip_prob = p->as_int(-1);
                }
                data.daily.push_back(std::move(dp));
            }
            if (const auto* r = arr_at(rises, 0)) data.sunrise = ExtractHHMM(r->as_string());
            if (const auto* s = arr_at(sets, 0)) data.sunset = ExtractHHMM(s->as_string());
            if (const auto* u = arr_at(uvs, 0); u && u->is_number()) data.uv_index = u->as_double(-1.0);
        }
    }

    if (const auto* hourly = root->get("hourly"); hourly && hourly->is_object()) {
        const auto* times = hourly->get("time");
        const auto* temps = hourly->get("temperature_2m");
        const auto* codes = hourly->get("weather_code");
        const auto* pops = hourly->get("precipitation_probability");
        const auto* days = hourly->get("is_day");
        if (times && times->is_array() && temps && temps->is_array()) {
            const auto& t_arr = *times->as_array();
            const auto& v_arr = *temps->as_array();
            const std::string& now_str = current->at_or("time").as_string();
            const std::string now_prefix = now_str.size() >= 13 ? now_str.substr(0, 13) : std::string();
            size_t start = 0;
            if (!now_prefix.empty()) {
                for (size_t i = 0; i < t_arr.size(); ++i) {
                    const std::string& ts = t_arr[i].as_string();
                    if (ts.substr(0, 13) >= now_prefix) { start = i; break; }
                }
            }
            auto arr_at = [](const json::Value* v, size_t i) -> const json::Value* {
                if (!v || !v->is_array() || i >= v->as_array()->size()) return nullptr;
                return &(*v->as_array())[i];
            };
            for (size_t i = start; i < t_arr.size() && i < v_arr.size() && data.hourly.size() < 24; ++i) {
                if (!v_arr[i].is_number()) continue;
                HourlyPoint hp;
                hp.hour = std::max(0, ParseIsoHour(t_arr[i].as_string()));
                hp.temp_c = v_arr[i].as_double();
                bool day = true;
                if (const auto* d = arr_at(days, i)) day = d->as_int(1) != 0;
                if (const auto* c = arr_at(codes, i)) hp.icon = MapWmoCodeToZh(c->as_int(-1), day).icon;
                if (const auto* p = arr_at(pops, i); p && p->is_number()) hp.precip_prob = p->as_int(-1);
                data.hourly.push_back(hp);
            }
        }
    }

    out = std::move(data);
    return true;
}

std::vector<GeoLocation> ParseOpenMeteoGeocoding(std::string_view json_body) {
    std::vector<GeoLocation> results;
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return results;

    const auto* arr_val = root->get("results");
    if (!arr_val || !arr_val->is_array()) return results;

    for (const auto& item : *arr_val->as_array()) {
        if (!item.is_object()) continue;
        const auto* lat = item.get("latitude");
        const auto* lon = item.get("longitude");
        if (!lat || !lon || !lat->is_number() || !lon->is_number()) continue;
        GeoLocation loc;
        loc.name = Utf8ToWide(item.at_or("name").as_string());
        loc.region = Utf8ToWide(item.at_or("admin1").as_string());
        loc.country = Utf8ToWide(item.at_or("country").as_string());
        loc.lat = lat->as_double();
        loc.lon = lon->as_double();
        if (!loc.name.empty()) {
            results.push_back(std::move(loc));
        }
    }
    return results;
}

bool ParseIpWhoIsResponse(std::string_view json_body, GeoLocation& out) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;
    if (root->contains("success") && !root->at_or("success").as_bool(false)) return false;

    const auto* lat = root->get("latitude");
    const auto* lon = root->get("longitude");
    if (!lat || !lon || !lat->is_number() || !lon->is_number()) return false;

    GeoLocation loc;
    loc.name = Utf8ToWide(root->at_or("city").as_string());
    loc.region = Utf8ToWide(root->at_or("region").as_string());
    loc.country = Utf8ToWide(root->at_or("country").as_string());
    loc.lat = lat->as_double();
    loc.lon = lon->as_double();
    if (loc.name.empty()) loc.name = loc.region.empty() ? L"当前位置" : loc.region;
    out = std::move(loc);
    return true;
}

bool ParseIpApiResponse(std::string_view json_body, GeoLocation& out) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;
    if (root->at_or("status").as_string() != "success") return false;

    const auto* lat = root->get("lat");
    const auto* lon = root->get("lon");
    if (!lat || !lon || !lat->is_number() || !lon->is_number()) return false;

    GeoLocation loc;
    loc.name = Utf8ToWide(root->at_or("city").as_string());
    loc.region = Utf8ToWide(root->at_or("regionName").as_string());
    loc.country = Utf8ToWide(root->at_or("country").as_string());
    loc.lat = lat->as_double();
    loc.lon = lon->as_double();
    if (loc.name.empty()) loc.name = loc.region.empty() ? L"当前位置" : loc.region;
    out = std::move(loc);
    return true;
}

bool ParseQWeatherNowResponse(std::string_view json_body, const std::wstring& city, WeatherData& out) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;
    if (root->at_or("code").as_string() != "200") return false;

    const auto* now = root->get("now");
    if (!now || !now->is_object()) return false;

    WeatherData data;
    data.valid = true;
    data.city = city;
    data.temp_c = now->at_or("temp").as_double(0.0);
    data.feels_like_c = now->at_or("feelsLike").as_double(data.temp_c);
    data.humidity = now->at_or("humidity").as_int(0);
    data.wind_kmh = now->at_or("windSpeed").as_double(0.0);
    data.wind_dir_deg = now->contains("wind360") ? now->at_or("wind360").as_int(-1) : -1;
    data.pressure_hpa = now->at_or("pressure").as_double(0.0);

    int icon_code = now->at_or("icon").as_int(-1);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    data.is_day = (st.wHour >= 6 && st.wHour < 19);
    auto cond = MapQWeatherIconCode(icon_code, data.is_day);
    data.icon = cond.icon;

    std::wstring text = Utf8ToWide(now->at_or("text").as_string());
    data.condition_text = text.empty() ? cond.text : std::move(text);
    data.provider_fx_link = Utf8ToWide(root->at_or("fxLink").as_string());

    out = std::move(data);
    return true;
}

static bool IsQWeatherNightIcon(int code) {
    return (code >= 150 && code <= 153) || code == 350 || code == 351 || code == 456 || code == 457;
}

bool ParseQWeatherDailyResponse(std::string_view json_body, WeatherData& io) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;
    if (root->at_or("code").as_string() != "200") return false;

    const auto* daily = root->get("daily");
    if (!daily || !daily->is_array() || daily->as_array()->empty()) return false;
    const auto& today = (*daily->as_array())[0];
    if (!today.is_object()) return false;
    if (!today.contains("tempMin") || !today.contains("tempMax")) return false;

    io.temp_min_c = today.at_or("tempMin").as_double(0.0);
    io.temp_max_c = today.at_or("tempMax").as_double(0.0);
    io.has_daily_range = true;
    io.sunrise = ExtractHHMM(today.at_or("sunrise").as_string());
    io.sunset = ExtractHHMM(today.at_or("sunset").as_string());
    if (today.contains("uvIndex")) io.uv_index = today.at_or("uvIndex").as_double(-1.0);

    io.daily.clear();
    for (const auto& item : *daily->as_array()) {
        if (!item.is_object() || io.daily.size() >= 7) break;
        if (!item.contains("tempMin") || !item.contains("tempMax")) break;
        DailyPoint dp;
        dp.min_c = item.at_or("tempMin").as_double(0.0);
        dp.max_c = item.at_or("tempMax").as_double(0.0);
        if (ParseIsoDate(item.at_or("fxDate").as_string(), dp.year, dp.month, dp.day)) {
            dp.weekday = DayOfWeek(dp.year, dp.month, dp.day);
        }
        auto cond = MapQWeatherIconCode(item.at_or("iconDay").as_int(-1), true);
        dp.icon = cond.icon;
        std::wstring text = Utf8ToWide(item.at_or("textDay").as_string());
        dp.text = text.empty() ? cond.text : std::move(text);
        io.daily.push_back(std::move(dp));
    }
    return true;
}

bool ParseQWeatherHourlyResponse(std::string_view json_body, WeatherData& io) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;
    if (root->at_or("code").as_string() != "200") return false;

    const auto* hourly = root->get("hourly");
    if (!hourly || !hourly->is_array() || hourly->as_array()->empty()) return false;

    io.hourly.clear();
    for (const auto& item : *hourly->as_array()) {
        if (!item.is_object() || io.hourly.size() >= 24) break;
        if (!item.contains("temp")) continue;
        HourlyPoint hp;
        hp.hour = std::max(0, ParseIsoHour(item.at_or("fxTime").as_string()));
        hp.temp_c = item.at_or("temp").as_double(0.0);
        int code = item.at_or("icon").as_int(-1);
        bool day = !IsQWeatherNightIcon(code) && hp.hour >= 6 && hp.hour < 19;
        hp.icon = MapQWeatherIconCode(code, day).icon;
        if (item.contains("pop") && !item.at_or("pop").as_string().empty()) {
            hp.precip_prob = item.at_or("pop").as_int(-1);
        }
        io.hourly.push_back(hp);
    }
    return !io.hourly.empty();
}

bool ParseMsnOverviewResponse(std::string_view json_body, const std::wstring& city, WeatherData& out) {
    auto root = json::parse(json_body);
    if (!root || !root->is_object()) return false;

    // Support both root.value[0].responses[0].weather[0] and root.responses[0].weather[0]
    const json::Value* resp_container = root->get("responses");
    if (!resp_container) {
        if (const auto* val = root->get("value"); val && val->is_array() && !val->as_array()->empty()) {
            const auto& v0 = (*val->as_array())[0];
            if (v0.is_object()) resp_container = v0.get("responses");
        }
    }
    if (!resp_container || !resp_container->is_array() || resp_container->as_array()->empty()) return false;
    const auto& r0 = (*resp_container->as_array())[0];
    if (!r0.is_object()) return false;
    const auto* w_arr = r0.get("weather");
    if (!w_arr || !w_arr->is_array() || w_arr->as_array()->empty()) return false;
    const auto& w0 = (*w_arr->as_array())[0];
    if (!w0.is_object()) return false;

    const auto* current = w0.get("current");
    if (!current || !current->is_object()) return false;
    const auto* temp = current->get("temp");
    if (!temp || !temp->is_number()) return false;

    WeatherData data;
    data.valid = true;
    data.city = city;
    data.temp_c = temp->as_double(0.0);
    data.feels_like_c = current->at_or("feels").as_double(data.temp_c);
    data.humidity = current->at_or("rh").as_int(0);
    data.wind_kmh = current->at_or("windSpd").as_double(0.0);
    data.wind_dir_deg = current->contains("windDir") ? current->at_or("windDir").as_int(-1) : -1;
    data.pressure_hpa = current->at_or("baro").as_double(0.0);
    data.uv_index = current->contains("uv") ? current->at_or("uv").as_double(-1.0) : -1.0;

    const std::string& daytime = current->at_or("daytime").as_string();
    data.is_day = (daytime != "n");
    data.icon = MapMsnWeatherIcon(current->at_or("symbol").as_string(),
                                  current->at_or("icon").as_int(-1),
                                  data.is_day);

    std::wstring cap = Utf8ToWide(current->at_or("cap").as_string());
    if (cap.empty()) cap = Utf8ToWide(current->at_or("pvdrCap").as_string());
    data.condition_text = cap.empty() ? L"未知" : std::move(cap);

    const int cur_hour = ParseIsoHour(current->at_or("created").as_string());

    if (const auto* forecast = w0.get("forecast"); forecast && forecast->is_object()) {
        if (const auto* days_val = forecast->get("days"); days_val && days_val->is_array()) {
            const auto& days = *days_val->as_array();
            for (size_t i = 0; i < days.size() && i < 7; ++i) {
                const auto& day_obj = days[i];
                if (!day_obj.is_object()) continue;
                const auto* daily = day_obj.get("daily");
                if (!daily || !daily->is_object()) continue;
                const auto* lo = daily->get("tempLo");
                const auto* hi = daily->get("tempHi");
                if (!lo || !hi || !lo->is_number() || !hi->is_number()) continue;

                DailyPoint dp;
                dp.min_c = lo->as_double(0.0);
                dp.max_c = hi->as_double(0.0);
                if (ParseIsoDate(daily->at_or("valid").as_string(), dp.year, dp.month, dp.day)) {
                    dp.weekday = DayOfWeek(dp.year, dp.month, dp.day);
                }

                std::string sym = daily->at_or("symbol").as_string();
                int ic = daily->at_or("icon").as_int(-1);
                dp.icon = MapMsnWeatherIcon(sym, ic, true);

                std::wstring dcap = Utf8ToWide(daily->at_or("pvdrCap").as_string());
                if (dcap.empty()) {
                    if (const auto* dsub = daily->get("day"); dsub && dsub->is_object()) {
                        dcap = Utf8ToWide(dsub->at_or("cap").as_string());
                    }
                }
                dp.text = std::move(dcap);

                int p = daily->contains("precip") ? daily->at_or("precip").as_int(-1) : -1;
                if (const auto* dsub = daily->get("day"); dsub && dsub->is_object() && dsub->contains("precip")) {
                    p = std::max(p, dsub->at_or("precip").as_int(-1));
                }
                if (const auto* nsub = daily->get("night"); nsub && nsub->is_object() && nsub->contains("precip")) {
                    p = std::max(p, nsub->at_or("precip").as_int(-1));
                }
                dp.precip_prob = p;

                if (i == 0) {
                    data.temp_min_c = dp.min_c;
                    data.temp_max_c = dp.max_c;
                    data.has_daily_range = true;
                    if (data.uv_index < 0.0 && daily->contains("uv")) {
                        data.uv_index = daily->at_or("uv").as_double(-1.0);
                    }
                    if (const auto* alm = day_obj.get("almanac"); alm && alm->is_object()) {
                        data.sunrise = ExtractHHMM(alm->at_or("sunrise").as_string());
                        data.sunset = ExtractHHMM(alm->at_or("sunset").as_string());
                    }
                }

                data.daily.push_back(std::move(dp));
            }

            // Build 24h hourly curve: point 0 = current, then days[0..2].hourly
            int first_pop = 0;
            if (!days.empty() && days[0].is_object()) {
                if (const auto* h0 = days[0].get("hourly"); h0 && h0->is_array() && !h0->as_array()->empty()) {
                    const auto& item0 = (*h0->as_array())[0];
                    if (item0.is_object() && item0.contains("precip")) {
                        first_pop = item0.at_or("precip").as_int(0);
                    }
                }
            }
            if (cur_hour >= 0) {
                HourlyPoint hp0;
                hp0.hour = cur_hour;
                hp0.temp_c = data.temp_c;
                hp0.precip_prob = first_pop;
                hp0.icon = data.icon;
                data.hourly.push_back(hp0);
            }

            bool checked_dup = false;
            for (size_t d = 0; d < days.size() && d < 3 && data.hourly.size() < 24; ++d) {
                if (!days[d].is_object()) continue;
                const auto* h_val = days[d].get("hourly");
                if (!h_val || !h_val->is_array()) continue;
                for (const auto& item : *h_val->as_array()) {
                    if (data.hourly.size() >= 24) break;
                    if (!item.is_object() || !item.contains("temp")) continue;
                    int hr = ParseIsoHour(item.at_or("valid").as_string());
                    if (d == 0 && !checked_dup) {
                        checked_dup = true;
                        if (cur_hour >= 0 && hr == cur_hour) continue;
                    }
                    HourlyPoint hp;
                    hp.hour = std::max(0, hr);
                    hp.temp_c = item.at_or("temp").as_double(data.temp_c);
                    const std::string& sym = item.at_or("symbol").as_string();
                    bool day_flag = !sym.empty() ? (sym[0] != 'n') : (hp.hour >= 6 && hp.hour < 19);
                    hp.icon = MapMsnWeatherIcon(sym, item.at_or("icon").as_int(-1), day_flag);
                    hp.precip_prob = item.contains("precip") ? item.at_or("precip").as_int(-1) : -1;
                    data.hourly.push_back(hp);
                }
            }
        }
    }

    out = std::move(data);
    return true;
}

bool FetchAutoLocation(GeoLocation& out, std::wstring& error, const std::atomic<bool>* cancel_flag) {
    auto r1 = HttpGet(L"https://ipwho.is/", {}, cancel_flag);
    if (r1.ok() && ParseIpWhoIsResponse(r1.body, out)) {
        return true;
    }
    if (cancel_flag && cancel_flag->load()) {
        error = L"已取消";
        return false;
    }
    auto r2 = HttpGet(L"http://ip-api.com/json/?lang=zh-CN", {}, cancel_flag);
    if (r2.ok() && ParseIpApiResponse(r2.body, out)) {
        return true;
    }
    error = !r2.error.empty() ? r2.error : (!r1.error.empty() ? r1.error : L"IP 定位失败");
    return false;
}

std::vector<GeoLocation> SearchCity(const std::wstring& query, std::wstring& error, const std::atomic<bool>* cancel_flag) {
    std::wstring trimmed = TrimWide(query);
    if (trimmed.empty()) {
        error = L"请输入城市名称";
        return {};
    }
    std::wstring url = L"https://geocoding-api.open-meteo.com/v1/search?name=" +
                       UrlEncodeUtf8(trimmed) + L"&count=5&language=zh&format=json";
    auto resp = HttpGet(url, {}, cancel_flag);
    if (!resp.ok()) {
        error = !resp.error.empty() ? resp.error : L"搜索失败 (HTTP " + std::to_wstring(resp.status_code) + L")";
        return {};
    }
    auto results = ParseOpenMeteoGeocoding(resp.body);
    if (results.empty()) {
        error = L"未找到匹配城市";
    }
    return results;
}

WeatherData FetchWeather(const AppConfig& cfg, GeoLocation& cached_auto_loc, bool& has_cached_auto_loc,
                         const std::atomic<bool>* cancel_flag) {
    WeatherData result;
    std::wstring city = cfg.city_name;
    double lat = cfg.latitude;
    double lon = cfg.longitude;

    if (cfg.location_mode == LocationMode::AutoIp) {
        if (!has_cached_auto_loc) {
            GeoLocation auto_loc;
            std::wstring loc_err;
            if (FetchAutoLocation(auto_loc, loc_err, cancel_flag)) {
                cached_auto_loc = auto_loc;
                has_cached_auto_loc = true;
            } else {
                // Keep configured fallback coordinates if IP geolocation fails
                if (cancel_flag && cancel_flag->load()) {
                    result.error_message = L"已取消";
                    return result;
                }
            }
        }
        if (has_cached_auto_loc) {
            city = cached_auto_loc.name;
            lat = cached_auto_loc.lat;
            lon = cached_auto_loc.lon;
        }
    }

    if (cfg.provider == WeatherProvider::Msn) {
        std::wstring query = L"?apikey=0QfOX3Vn51YCzitbLaRkTTBadtWpgTN8NZLW0C1SEM&cm=zh-cn&units=C"
                             L"&lat=" + FormatCoord(lat, 4) +
                             L"&lon=" + FormatCoord(lon, 4) +
                             L"&days=7&includeHourly=true";
        std::wstring url1 = L"https://assets.msn.com/service/Weather/Overview" + query;
        auto resp = HttpGet(url1, {}, cancel_flag, true);
        if (!resp.ok() && !(cancel_flag && cancel_flag->load())) {
            std::wstring url2 = L"https://api.msn.com/weather/overview" + query;
            resp = HttpGet(url2, {}, cancel_flag, true);
        }
        if (!resp.ok()) {
            result.error_message = !resp.error.empty() ? resp.error : (L"MSN 请求失败 " + std::to_wstring(resp.status_code));
            return result;
        }
        if (!ParseMsnOverviewResponse(resp.body, city, result)) {
            result.error_message = L"MSN 数据解析失败";
            return result;
        }
        result.latitude = lat;
        result.longitude = lon;
    } else if (cfg.provider == WeatherProvider::QWeather) {
        std::wstring host = NormalizeQWeatherHost(cfg.qweather_host);
        std::wstring key = TrimWide(cfg.qweather_key);
        if (host.empty() || key.empty()) {
            result.error_message = L"请配置和风 Host 和 Key";
            return result;
        }

        std::wstring loc_param = FormatCoord(lon, 2) + L"," + FormatCoord(lat, 2);
        std::wstring now_url = L"https://" + host + L"/v7/weather/now?location=" + loc_param + L"&lang=zh";
        std::vector<std::pair<std::wstring, std::wstring>> headers = {
            {L"X-QW-Api-Key", key}
        };
        auto resp = HttpGet(now_url, headers, cancel_flag, true);
        if (!resp.ok()) {
            result.error_message = !resp.error.empty() ? resp.error : (L"和风请求失败 " + std::to_wstring(resp.status_code));
            return result;
        }
        if (!ParseQWeatherNowResponse(resp.body, city, result)) {
            result.error_message = L"和风数据解析失败";
            return result;
        }
        result.latitude = lat;
        result.longitude = lon;

        // Optional daily forecast (7d, falling back to 3d for restricted plans)
        bool got_daily = false;
        for (const wchar_t* span : {L"7d", L"3d"}) {
            std::wstring day_url = L"https://" + host + L"/v7/weather/" + span + L"?location=" + loc_param + L"&lang=zh";
            auto day_resp = HttpGet(day_url, headers, cancel_flag, true);
            if (day_resp.ok() && ParseQWeatherDailyResponse(day_resp.body, result)) {
                got_daily = true;
                break;
            }
            if (cancel_flag && cancel_flag->load()) break;
        }
        (void)got_daily;

        // Optional hourly forecast
        std::wstring hour_url = L"https://" + host + L"/v7/weather/24h?location=" + loc_param + L"&lang=zh";
        auto hour_resp = HttpGet(hour_url, headers, cancel_flag, true);
        if (hour_resp.ok()) {
            ParseQWeatherHourlyResponse(hour_resp.body, result);
        }
    } else {
        std::wstring url = L"https://api.open-meteo.com/v1/forecast?latitude=" + FormatCoord(lat, 4) +
                           L"&longitude=" + FormatCoord(lon, 4) +
                           L"&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,wind_direction_10m,surface_pressure,is_day" +
                           L"&hourly=temperature_2m,weather_code,precipitation_probability,is_day" +
                           L"&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset,uv_index_max" +
                           L"&timezone=auto&forecast_days=7";
        auto resp = HttpGet(url, {}, cancel_flag);
        if (!resp.ok()) {
            result.error_message = !resp.error.empty() ? resp.error : (L"HTTP " + std::to_wstring(resp.status_code));
            return result;
        }
        if (!ParseOpenMeteoResponse(resp.body, city, result)) {
            result.error_message = L"天气数据解析失败";
            return result;
        }
        // Preserve higher-precision requested coordinates for web links
        result.latitude = lat;
        result.longitude = lon;
    }

    result.updated_time = GetCurrentLocalTimeHHMM();
    result.web_url = BuildWeatherWebUrl(cfg, result);
    return result;
}

WeatherWorker::WeatherWorker() = default;

WeatherWorker::~WeatherWorker() {
    Stop();
}

void WeatherWorker::Start(HWND notify_hwnd) {
    Stop();
    notify_hwnd_ = notify_hwnd;
    stopping_ = false;
    cancel_flag_.store(false);
    thread_ = std::thread(&WeatherWorker::ThreadMain, this);
}

void WeatherWorker::Stop() {
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!thread_.joinable()) return;
        stopping_ = true;
        cancel_flag_.store(true);
    }
    cv_.notify_all();
    thread_.join();
}

void WeatherWorker::RequestRefresh(const AppConfig& cfg, bool force_relocate) {
    {
        std::lock_guard<std::mutex> lock(mu_);
        pending_cfg_ = cfg;
        pending_ = true;
        if (force_relocate) force_relocate_ = true;
    }
    cv_.notify_one();
}

void WeatherWorker::ThreadMain() {
    while (true) {
        AppConfig cfg;
        bool relocate = false;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [this] { return stopping_ || pending_; });
            if (stopping_) break;
            cfg = pending_cfg_;
            relocate = force_relocate_;
            pending_ = false;
            force_relocate_ = false;
        }

        if (relocate) {
            has_cached_auto_loc_ = false;
        }

        WeatherData data = FetchWeather(cfg, cached_auto_loc_, has_cached_auto_loc_, &cancel_flag_);
        if (stopping_) break;

        if (notify_hwnd_ && IsWindow(notify_hwnd_)) {
            auto* heap_data = new WeatherData(std::move(data));
            if (!PostMessageW(notify_hwnd_, WM_APP_WEATHER_UPDATED, 0, reinterpret_cast<LPARAM>(heap_data))) {
                delete heap_data;
            }
        }
    }
}
