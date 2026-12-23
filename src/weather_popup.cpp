#include "weather_popup.h"

#include "resource.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using Microsoft::WRL::ComPtr;
using ui::Rgba;
using ui::WithAlpha;

namespace {

constexpr wchar_t kPopupWndClass[] = L"TaskbarWeatherPopupClass";

constexpr UINT_PTR kTimerShow = 1;
constexpr UINT_PTR kTimerAnim = 2;
constexpr UINT_PTR kTimerPoll = 3;

constexpr UINT kShowDelayMs = 380;
constexpr UINT kPollMs = 80;
constexpr int kHideGraceMs = 320;
constexpr float kFadeInMs = 180.0f;
constexpr float kFadeOutMs = 120.0f;

// Layout (DIPs)
constexpr float kCardW = 356.0f;
constexpr float kMargin = 20.0f;   // room for the soft shadow
constexpr float kPad = 20.0f;
constexpr float kRadius = 10.0f;
constexpr float kHeaderH = 46.0f;
constexpr float kHeroH = 82.0f;
constexpr float kHourlyH = 158.0f;
constexpr float kStatsH = 68.0f;
constexpr float kDailyHeadH = 36.0f;
constexpr float kDailyRowH = 30.0f;
constexpr float kDailyBottom = 8.0f;
constexpr float kFooterH = 52.0f;
constexpr float kMessageH = 100.0f;

ComPtr<ID2D1StrokeStyle> RoundStroke(ID2D1Factory* f) {
    ComPtr<ID2D1StrokeStyle> s;
    if (f) {
        f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                         D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                             nullptr, 0, s.GetAddressOf());
    }
    return s;
}

} // namespace

WeatherPopup::WeatherPopup(HINSTANCE hInstance, HWND controller_hwnd, WeatherRenderer& renderer)
    : hInstance_(hInstance), controller_hwnd_(controller_hwnd), renderer_(renderer) {}

WeatherPopup::~WeatherPopup() {
    Destroy();
}

bool WeatherPopup::RegisterWindowClass(HINSTANCE hInstance) {
    static bool registered = false;
    if (registered) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WeatherPopup::WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kPopupWndClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    registered = true;
    return true;
}

bool WeatherPopup::Create() {
    if (hwnd_) return true;
    if (!RegisterWindowClass(hInstance_)) return false;
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                            kPopupWndClass, L"TaskbarWeatherPopup", WS_POPUP,
                            0, 0, 10, 10, nullptr, nullptr, hInstance_, this);
    return hwnd_ != nullptr;
}

void WeatherPopup::Destroy() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerShow);
        KillTimer(hwnd_, kTimerAnim);
        KillTimer(hwnd_, kTimerPoll);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    phase_ = Phase::Hidden;
}

void WeatherPopup::EnsureFonts() {
    if (fonts_ready_) return;
    fmts_.Init(renderer_.dwrite());
    ui_font_ = ui::PickFontFamily(renderer_.dwrite(), {L"Microsoft YaHei UI", L"Segoe UI"});
    num_display_ = ui::PickFontFamily(renderer_.dwrite(), {L"Segoe UI Variable Display", L"Segoe UI"});
    num_text_ = ui::PickFontFamily(renderer_.dwrite(), {L"Segoe UI Variable Text", L"Segoe UI"});
    fonts_ready_ = true;
}

WeatherPopup::Palette WeatherPopup::GetPalette() const {
    Palette p{};
    if (light_) {
        p.bg_top = Rgba(255, 255, 255, 0.985f);
        p.bg_bottom = Rgba(246, 247, 250, 0.985f);
        p.border = Rgba(0, 0, 0, 0.09f);
        p.text1 = Rgba(26, 27, 31);
        p.text2 = Rgba(88, 92, 104);
        p.text3 = Rgba(128, 133, 146);
        p.divider = Rgba(0, 0, 0, 0.07f);
        p.hover = Rgba(0, 0, 0, 0.05f);
        p.press = Rgba(0, 0, 0, 0.09f);
        p.track = Rgba(0, 0, 0, 0.07f);
        p.rain = Rgba(28, 120, 230);
        p.shadow_alpha = 0.20f;
    } else {
        p.bg_top = Rgba(40, 42, 50, 0.985f);
        p.bg_bottom = Rgba(30, 31, 37, 0.985f);
        p.border = Rgba(255, 255, 255, 0.09f);
        p.text1 = Rgba(240, 241, 245);
        p.text2 = Rgba(168, 173, 186);
        p.text3 = Rgba(122, 127, 140);
        p.divider = Rgba(255, 255, 255, 0.07f);
        p.hover = Rgba(255, 255, 255, 0.06f);
        p.press = Rgba(255, 255, 255, 0.10f);
        p.track = Rgba(255, 255, 255, 0.08f);
        p.rain = Rgba(96, 172, 255);
        p.shadow_alpha = 0.42f;
    }
    return p;
}

std::wstring WeatherPopup::TempNum(double c) const {
    double v = use_f_ ? (c * 9.0 / 5.0 + 32.0) : c;
    long long r = std::llround(v);
    if (r == 0) r = 0;
    return std::to_wstring(r);
}

// ---------------------------------------------------------------------------
// Layout

float WeatherPopup::BuildLayout(float max_h) {
    EnsureFonts();
    float h = 0.0f;
    if (!data_.valid) {
        show_hourly_ = false;
        show_stats_ = false;
        daily_rows_ = 0;
        h = kHeaderH + kMessageH + kFooterH;
    } else {
        show_hourly_ = data_.hourly.size() >= 6;
        show_stats_ = true;
        daily_rows_ = static_cast<int>(std::min<size_t>(7, data_.daily.size()));
        auto total = [&]() {
            return kHeaderH + kHeroH + (show_hourly_ ? kHourlyH : 0.0f) + (show_stats_ ? kStatsH : 0.0f) +
                   (daily_rows_ > 0 ? kDailyHeadH + daily_rows_ * kDailyRowH + kDailyBottom : 0.0f) + kFooterH;
        };
        while (total() > max_h && daily_rows_ > 3) --daily_rows_;
        if (total() > max_h) show_hourly_ = false;
        while (total() > max_h && daily_rows_ > 0) --daily_rows_;
        if (total() > max_h) show_stats_ = false;
        h = total();
    }

    buttons_.clear();
    IDWriteTextFormat* bf = fmts_.Get(ui_font_, 12.5f);
    const float by = h - kFooterH + 10.0f;
    auto make_btn = [&](UINT cmd, const std::wstring& text, BtnIcon icon) {
        Button b;
        b.cmd = cmd;
        b.text = text;
        b.icon = icon;
        float w = 10.0f + 14.0f + 7.0f + fmts_.Measure(bf, text) + 12.0f;
        b.rc = D2D1::RectF(0, by, w, by + 32.0f);
        return b;
    };
    float x = kPad - 10.0f;
    for (Button b : {make_btn(IDM_OPEN_WEB, L"打开天气网页", BtnIcon::External),
                     make_btn(IDM_REFRESH, refreshing_ ? L"刷新中…" : L"刷新", BtnIcon::Refresh)}) {
        float w = b.rc.right - b.rc.left;
        b.rc.left = x;
        b.rc.right = x + w;
        x += w + 2.0f;
        buttons_.push_back(std::move(b));
    }
    Button s = make_btn(IDM_SETTINGS, L"设置", BtnIcon::Settings);
    float sw = s.rc.right - s.rc.left;
    s.rc.right = kCardW - (kPad - 10.0f);
    s.rc.left = s.rc.right - sw;
    buttons_.push_back(std::move(s));
    return h;
}

// ---------------------------------------------------------------------------
// Painting

void WeatherPopup::Paint(ID2D1RenderTarget* rt) {
    const Palette p = GetPalette();
    const float W = kCardW;
    const float H = card_h_;

    rt->SetTransform(D2D1::Matrix3x2F::Identity());

    // Soft shadow (stacked translucent rounded rects)
    ComPtr<ID2D1SolidColorBrush> sb;
    rt->CreateSolidColorBrush(Rgba(0, 0, 0, 0.0f), sb.GetAddressOf());
    constexpr int kLayers = 14;
    for (int k = kLayers; k >= 1; --k) {
        float e = static_cast<float>(k);
        float a = p.shadow_alpha / kLayers * (1.0f - (k - 1) / static_cast<float>(kLayers)) * 1.6f;
        sb->SetColor(Rgba(0, 0, 0, a));
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
            D2D1::RectF(kMargin - e * 0.8f, kMargin - e * 0.5f + 3.0f, kMargin + W + e * 0.8f, kMargin + H + e + 3.0f),
            kRadius + e, kRadius + e);
        rt->FillRoundedRectangle(rr, sb.Get());
    }

    rt->SetTransform(D2D1::Matrix3x2F::Translation(kMargin, kMargin));
    const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(0, 0, W, H), kRadius, kRadius);

    // Background gradient
    {
        D2D1_GRADIENT_STOP stops[] = {{0.0f, p.bg_top}, {1.0f, p.bg_bottom}};
        auto bg = ui::MakeLinearBrush(rt, D2D1::Point2F(0, 0), D2D1::Point2F(0, H), stops, 2);
        if (bg) rt->FillRoundedRectangle(card, bg.Get());
    }
    // Condition-tinted glow at the top
    if (data_.valid) {
        D2D1_COLOR_F tint = ui::ConditionTint(static_cast<int>(data_.icon));
        D2D1_GRADIENT_STOP stops[] = {{0.0f, WithAlpha(tint, light_ ? 0.16f : 0.20f)},
                                      {1.0f, WithAlpha(tint, 0.0f)}};
        auto glow = ui::MakeLinearBrush(rt, D2D1::Point2F(0, 0), D2D1::Point2F(W * 0.25f, 200.0f), stops, 2);
        if (glow) rt->FillRoundedRectangle(card, glow.Get());
    }
    // Hairline border
    {
        ComPtr<ID2D1SolidColorBrush> b;
        rt->CreateSolidColorBrush(p.border, b.GetAddressOf());
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, W - 0.5f, H - 0.5f), kRadius, kRadius),
                                 b.Get(), 1.0f);
    }

    ComPtr<ID2D1SolidColorBrush> div;
    rt->CreateSolidColorBrush(p.divider, div.GetAddressOf());
    auto divider = [&](float y) {
        float px = 1.0f / scale_;
        float snapped = std::round((kMargin + y) * scale_) / scale_ - kMargin + px * 0.5f;
        rt->DrawLine(D2D1::Point2F(1.0f, snapped), D2D1::Point2F(W - 1.0f, snapped), div.Get(), px);
    };

    float y = 0.0f;
    PaintHeader(rt, p, y);
    y += kHeaderH;
    if (data_.valid) {
        PaintHero(rt, p, y);
        y += kHeroH;
        if (show_hourly_) {
            PaintHourly(rt, p, y);
            y += kHourlyH;
        }
        if (show_stats_) {
            divider(y);
            PaintStats(rt, p, y);
            y += kStatsH;
        }
        if (daily_rows_ > 0) {
            divider(y);
            PaintDaily(rt, p, y);
            y += kDailyHeadH + daily_rows_ * kDailyRowH + kDailyBottom;
        }
    } else {
        PaintMessage(rt, p, y);
        y += kMessageH;
    }
    divider(y);
    PaintFooter(rt, p, y);

    rt->SetTransform(D2D1::Matrix3x2F::Identity());
}

void WeatherPopup::PaintHeader(ID2D1RenderTarget* rt, const Palette& p, float y) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text1, b.GetAddressOf());

    // Location pin
    const float cx = kPad + 5.0f;
    const float cy = y + 22.0f;
    ComPtr<ID2D1PathGeometry> pin;
    renderer_.factory()->CreatePathGeometry(pin.GetAddressOf());
    ComPtr<ID2D1GeometrySink> sink;
    if (pin && SUCCEEDED(pin->Open(sink.GetAddressOf()))) {
        sink->BeginFigure(D2D1::Point2F(cx, cy + 6.8f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(D2D1::Point2F(cx - 3.9f, cy + 1.4f));
        sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + 3.9f, cy + 1.4f), D2D1::SizeF(4.6f, 4.6f), 0.0f,
                                      D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        ComPtr<ID2D1SolidColorBrush> accent;
        D2D1_COLOR_F ac = data_.valid ? ui::ConditionTint(static_cast<int>(data_.icon)) : p.text2;
        rt->CreateSolidColorBrush(ac, accent.GetAddressOf());
        rt->FillGeometry(pin.Get(), accent.Get());
        ComPtr<ID2D1SolidColorBrush> hole;
        rt->CreateSolidColorBrush(p.bg_top, hole.GetAddressOf());
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy - 1.0f), 1.7f, 1.7f), hole.Get());
    }

    std::wstring city = data_.city.empty() ? (data_.valid ? L"当前位置" : L"TaskbarWeather") : data_.city;
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD), city,
                   D2D1::RectF(kPad + 16.0f, y + 11.0f, kCardW - kPad - 118.0f, y + 33.0f), b.Get());

    std::wstring right;
    if (refreshing_) right = L"正在刷新…";
    else if (data_.valid && !data_.updated_time.empty()) right = L"更新于 " + data_.updated_time;
    if (!right.empty()) {
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                       right, D2D1::RectF(kCardW - kPad - 118.0f, y + 11.0f, kCardW - kPad, y + 33.0f), b.Get());
    }
}

void WeatherPopup::PaintHero(ID2D1RenderTarget* rt, const Palette& p, float y) {
    renderer_.DrawWeatherIcon(rt, data_.icon, kPad + 26.0f, y + 38.0f, 25.0f, light_);

    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text1, b.GetAddressOf());

    const std::wstring big = TempNum(data_.temp_c);
    IDWriteTextFormat* big_fmt = fmts_.Get(num_display_, 54.0f, DWRITE_FONT_WEIGHT_SEMI_LIGHT);
    const float tx = kPad + 64.0f;
    const float tw = fmts_.Measure(big_fmt, big);
    ui::DrawTextIn(rt, big_fmt, big, D2D1::RectF(tx, y - 2.0f, tx + tw + 6.0f, y + 76.0f), b.Get());

    const std::wstring unit = use_f_ ? L"°F" : L"°C";
    IDWriteTextFormat* unit_fmt = fmts_.Get(num_text_, 17.0f);
    const float uw = fmts_.Measure(unit_fmt, unit);
    b->SetColor(p.text2);
    ui::DrawTextIn(rt, unit_fmt, unit, D2D1::RectF(tx + tw + 2.0f, y + 12.0f, tx + tw + 2.0f + uw + 4.0f, y + 34.0f),
                   b.Get());

    const float ix = tx + tw + std::max(uw, 20.0f) + 18.0f;
    b->SetColor(p.text1);
    std::wstring cond = data_.condition_text.empty() ? L"未知" : data_.condition_text;
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 17.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD), cond,
                   D2D1::RectF(ix, y + 12.0f, kCardW - kPad, y + 36.0f), b.Get());

    IDWriteTextFormat* small_fmt = fmts_.Get(ui_font_, 12.5f);
    b->SetColor(p.text2);
    ui::DrawTextIn(rt, small_fmt, L"体感 " + FormatTemp(data_.feels_like_c, use_f_, false),
                   D2D1::RectF(ix, y + 38.0f, kCardW - kPad, y + 56.0f), b.Get());
    if (data_.has_daily_range) {
        std::wstring range = L"最高 " + FormatTemp(data_.temp_max_c, use_f_, false) +
                             L"  ·  最低 " + FormatTemp(data_.temp_min_c, use_f_, false);
        ui::DrawTextIn(rt, small_fmt, range, D2D1::RectF(ix, y + 56.0f, kCardW - kPad, y + 74.0f), b.Get());
    }
}

void WeatherPopup::PaintMessage(ID2D1RenderTarget* rt, const Palette& p, float y) {
    const bool error = !data_.error_message.empty();
    renderer_.DrawWeatherIcon(rt, error ? WeatherIcon::Unknown : WeatherIcon::PartlyCloudyDay,
                              kPad + 24.0f, y + 40.0f, 22.0f, light_);
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text1, b.GetAddressOf());
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD),
                   error ? L"天气获取失败" : L"正在获取天气…",
                   D2D1::RectF(kPad + 62.0f, y + 14.0f, kCardW - kPad, y + 38.0f), b.Get());
    b->SetColor(p.text2);
    std::wstring desc = error ? (data_.error_message + L"\n可点击下方「刷新」重试，或在设置中检查数据源。")
                              : L"首次加载可能需要几秒钟，请稍候。";
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING,
                                 DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true),
                   desc, D2D1::RectF(kPad + 62.0f, y + 42.0f, kCardW - kPad, y + kMessageH - 6.0f), b.Get());
}

void WeatherPopup::PaintHourly(ID2D1RenderTarget* rt, const Palette& p, float y) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text2, b.GetAddressOf());

    const size_t n = std::min<size_t>(24, data_.hourly.size());
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD),
                   std::to_wstring(n) + L" 小时预报",
                   D2D1::RectF(kPad, y + 4.0f, kCardW * 0.5f, y + 24.0f), b.Get());

    int max_pop = -1;
    for (size_t i = 0; i < n; ++i) max_pop = std::max(max_pop, data_.hourly[i].precip_prob);
    if (max_pop >= 0) {
        wchar_t buf[64]{};
        if (max_pop >= 20) std::swprintf(buf, ARRAYSIZE(buf), L"降水概率最高 %d%%", max_pop);
        else std::swprintf(buf, ARRAYSIZE(buf), L"短期内无明显降水");
        b->SetColor(max_pop >= 20 ? p.rain : p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                       buf, D2D1::RectF(kCardW * 0.4f, y + 4.0f, kCardW - kPad, y + 24.0f), b.Get());
    }

    const float left = kPad + 8.0f;
    const float right = kCardW - kPad - 8.0f;
    const float chart_top = y + 30.0f;
    const float chart_bot = y + 110.0f;
    const float y_top = chart_top + 18.0f;
    const float y_bot = chart_bot - 20.0f;
    const float step = (right - left) / static_cast<float>(n - 1);

    double tmin = data_.hourly[0].temp_c, tmax = tmin, tsum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        tmin = std::min(tmin, data_.hourly[i].temp_c);
        tmax = std::max(tmax, data_.hourly[i].temp_c);
        tsum += data_.hourly[i].temp_c;
    }
    if (tmax - tmin < 4.0) {
        double mid = (tmax + tmin) * 0.5;
        tmin = mid - 2.0;
        tmax = mid + 2.0;
    }
    auto px = [&](size_t i) { return left + step * static_cast<float>(i); };
    auto py = [&](double t) {
        return y_bot - static_cast<float>((t - tmin) / (tmax - tmin)) * (y_bot - y_top);
    };

    // Precipitation probability bars
    {
        ComPtr<ID2D1SolidColorBrush> rb;
        rt->CreateSolidColorBrush(p.rain, rb.GetAddressOf());
        const float bw = std::max(3.0f, step * 0.52f);
        for (size_t i = 0; i < n; ++i) {
            int pop = data_.hourly[i].precip_prob;
            if (pop <= 0) continue;
            float h = 2.0f + 13.0f * pop / 100.0f;
            rb->SetOpacity(0.25f + 0.45f * pop / 100.0f);
            rt->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(px(i) - bw * 0.5f, chart_bot - h, px(i) + bw * 0.5f, chart_bot), 1.5f, 1.5f),
                rb.Get());
        }
    }

    // Smooth curve (Catmull-Rom -> cubic Bezier)
    std::vector<D2D1_POINT_2F> pts(n);
    for (size_t i = 0; i < n; ++i) pts[i] = D2D1::Point2F(px(i), py(data_.hourly[i].temp_c));
    auto build_curve = [&](ID2D1GeometrySink* sink) {
        for (size_t i = 0; i + 1 < n; ++i) {
            D2D1_POINT_2F p0 = pts[i == 0 ? 0 : i - 1];
            D2D1_POINT_2F p1 = pts[i];
            D2D1_POINT_2F p2 = pts[i + 1];
            D2D1_POINT_2F p3 = pts[std::min(n - 1, i + 2)];
            D2D1_POINT_2F c1 = D2D1::Point2F(p1.x + (p2.x - p0.x) / 6.0f, p1.y + (p2.y - p0.y) / 6.0f);
            D2D1_POINT_2F c2 = D2D1::Point2F(p2.x - (p3.x - p1.x) / 6.0f, p2.y - (p3.y - p1.y) / 6.0f);
            sink->AddBezier(D2D1::BezierSegment(c1, c2, p2));
        }
    };

    const D2D1_COLOR_F avg_col = ui::TemperatureColor(tsum / static_cast<double>(n));
    ComPtr<ID2D1PathGeometry> area, line;
    renderer_.factory()->CreatePathGeometry(area.GetAddressOf());
    renderer_.factory()->CreatePathGeometry(line.GetAddressOf());
    ComPtr<ID2D1GeometrySink> sink;
    if (area && SUCCEEDED(area->Open(sink.GetAddressOf()))) {
        sink->BeginFigure(D2D1::Point2F(pts[0].x, chart_bot), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(pts[0]);
        build_curve(sink.Get());
        sink->AddLine(D2D1::Point2F(pts[n - 1].x, chart_bot));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        D2D1_GRADIENT_STOP stops[] = {{0.0f, WithAlpha(avg_col, light_ ? 0.26f : 0.30f)},
                                      {1.0f, WithAlpha(avg_col, 0.0f)}};
        auto fill = ui::MakeLinearBrush(rt, D2D1::Point2F(0, y_top), D2D1::Point2F(0, chart_bot), stops, 2);
        if (fill) rt->FillGeometry(area.Get(), fill.Get());
    }
    sink.Reset();
    if (line && SUCCEEDED(line->Open(sink.GetAddressOf()))) {
        sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_HOLLOW);
        build_curve(sink.Get());
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        std::vector<D2D1_GRADIENT_STOP> stops;
        for (size_t i = 0; i < n; i += 3) {
            stops.push_back({static_cast<float>(i) / static_cast<float>(n - 1),
                             ui::TemperatureColor(data_.hourly[i].temp_c)});
        }
        stops.push_back({1.0f, ui::TemperatureColor(data_.hourly[n - 1].temp_c)});
        auto stroke = ui::MakeLinearBrush(rt, D2D1::Point2F(left, 0), D2D1::Point2F(right, 0), stops.data(),
                                          static_cast<UINT32>(stops.size()));
        auto round = RoundStroke(renderer_.factory());
        if (stroke) rt->DrawGeometry(line.Get(), stroke.Get(), 2.2f, round.Get());
    }

    // Labelled points every 3 hours
    IDWriteTextFormat* tf = fmts_.Get(num_text_, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    IDWriteTextFormat* hf = fmts_.Get(ui_font_, 11.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER);
    ComPtr<ID2D1SolidColorBrush> ring, dot;
    rt->CreateSolidColorBrush(p.bg_top, ring.GetAddressOf());
    rt->CreateSolidColorBrush(p.text1, dot.GetAddressOf());
    for (size_t i = 0; i < n; i += 3) {
        const float x = pts[i].x;
        const float yy = pts[i].y;
        const bool now = (i == 0);
        const float r = now ? 4.0f : 2.8f;
        dot->SetColor(ui::TemperatureColor(data_.hourly[i].temp_c));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, yy), r + 1.8f, r + 1.8f), ring.Get());
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, yy), r, r), dot.Get());

        b->SetColor(p.text1);
        ui::DrawTextIn(rt, tf, FormatTemp(data_.hourly[i].temp_c, use_f_, false),
                       D2D1::RectF(x - 22.0f, yy - 23.0f, x + 22.0f, yy - 7.0f), b.Get());

        renderer_.DrawWeatherIcon(rt, data_.hourly[i].icon, x, chart_bot + 15.0f, 8.0f, light_);

        wchar_t hb[16]{};
        if (now) std::swprintf(hb, ARRAYSIZE(hb), L"现在");
        else std::swprintf(hb, ARRAYSIZE(hb), L"%d时", data_.hourly[i].hour);
        b->SetColor(now ? p.text1 : p.text3);
        ui::DrawTextIn(rt, hf, hb, D2D1::RectF(x - 24.0f, chart_bot + 27.0f, x + 24.0f, chart_bot + 43.0f), b.Get());
    }
}

void WeatherPopup::PaintStats(ID2D1RenderTarget* rt, const Palette& p, float y) {
    struct Cell {
        std::wstring label, value, unit;
    };
    wchar_t buf[32]{};
    Cell cells[4];
    std::swprintf(buf, ARRAYSIZE(buf), L"%d", data_.humidity);
    cells[0] = {L"湿度", buf, L"%"};
    std::swprintf(buf, ARRAYSIZE(buf), L"%.0f", data_.wind_kmh);
    cells[1] = {WindDirectionZh(data_.wind_dir_deg), buf, L"km/h"};
    if (data_.uv_index >= 0) {
        std::swprintf(buf, ARRAYSIZE(buf), L"%.0f", data_.uv_index);
        cells[2] = {L"紫外线", buf, UvLevelZh(data_.uv_index)};
    } else {
        cells[2] = {L"紫外线", L"--", L""};
    }
    if (data_.pressure_hpa > 0) {
        std::swprintf(buf, ARRAYSIZE(buf), L"%.0f", data_.pressure_hpa);
        cells[3] = {L"气压", buf, L"hPa"};
    } else {
        cells[3] = {L"体感", FormatTemp(data_.feels_like_c, use_f_, false), L""};
    }

    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text3, b.GetAddressOf());
    IDWriteTextFormat* lf = fmts_.Get(ui_font_, 11.5f);
    IDWriteTextFormat* vf = fmts_.Get(num_text_, 17.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    IDWriteTextFormat* uf = fmts_.Get(ui_font_, 11.5f);
    const float cw = (kCardW - 2 * kPad) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        const float x = kPad + cw * i;
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, lf, cells[i].label, D2D1::RectF(x, y + 13.0f, x + cw, y + 30.0f), b.Get());
        b->SetColor(p.text1);
        float vw = fmts_.Measure(vf, cells[i].value);
        ui::DrawTextIn(rt, vf, cells[i].value, D2D1::RectF(x, y + 31.0f, x + vw + 4.0f, y + 56.0f), b.Get());
        if (!cells[i].unit.empty()) {
            b->SetColor(p.text2);
            ui::DrawTextIn(rt, uf, cells[i].unit, D2D1::RectF(x + vw + 3.0f, y + 35.0f, x + cw, y + 56.0f), b.Get());
        }
    }
}

void WeatherPopup::PaintDaily(ID2D1RenderTarget* rt, const Palette& p, float y) {
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(p.text2, b.GetAddressOf());
    ui::DrawTextIn(rt, fmts_.Get(ui_font_, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD),
                   std::to_wstring(daily_rows_) + L" 日预报",
                   D2D1::RectF(kPad, y + 12.0f, kCardW * 0.5f, y + 32.0f), b.Get());
    if (!data_.sunrise.empty() && !data_.sunset.empty()) {
        b->SetColor(p.text3);
        ui::DrawTextIn(rt, fmts_.Get(ui_font_, 11.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING),
                       L"日出 " + data_.sunrise + L"   日落 " + data_.sunset,
                       D2D1::RectF(kCardW * 0.35f, y + 12.0f, kCardW - kPad, y + 32.0f), b.Get());
    }

    double wmin = data_.temp_c, wmax = data_.temp_c;
    for (int i = 0; i < daily_rows_; ++i) {
        wmin = std::min(wmin, data_.daily[i].min_c);
        wmax = std::max(wmax, data_.daily[i].max_c);
    }
    if (wmax - wmin < 1.0) wmax = wmin + 1.0;

    IDWriteTextFormat* day_fmt = fmts_.Get(ui_font_, 13.0f);
    IDWriteTextFormat* day_fmt_b = fmts_.Get(ui_font_, 13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    IDWriteTextFormat* pop_fmt = fmts_.Get(ui_font_, 11.5f);
    IDWriteTextFormat* min_fmt = fmts_.Get(num_text_, 13.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_TRAILING);
    IDWriteTextFormat* max_fmt = fmts_.Get(num_text_, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);

    ComPtr<ID2D1SolidColorBrush> track, ring, knob;
    rt->CreateSolidColorBrush(p.track, track.GetAddressOf());
    rt->CreateSolidColorBrush(p.bg_top, ring.GetAddressOf());
    rt->CreateSolidColorBrush(light_ ? Rgba(255, 255, 255) : Rgba(250, 250, 252), knob.GetAddressOf());

    const float bx0 = kPad + 162.0f;
    const float bx1 = kCardW - kPad - 44.0f;
    auto bar_x = [&](double t) { return bx0 + static_cast<float>((t - wmin) / (wmax - wmin)) * (bx1 - bx0); };

    for (int i = 0; i < daily_rows_; ++i) {
        const DailyPoint& d = data_.daily[i];
        const float ry = y + kDailyHeadH + i * kDailyRowH;
        const float cy = ry + kDailyRowH * 0.5f;

        b->SetColor(p.text1);
        ui::DrawTextIn(rt, i == 0 ? day_fmt_b : day_fmt, WeekdayLabelZh(i, d.weekday),
                       D2D1::RectF(kPad, ry, kPad + 46.0f, ry + kDailyRowH), b.Get());

        renderer_.DrawWeatherIcon(rt, d.icon, kPad + 62.0f, cy, 9.5f, light_);

        if (d.precip_prob >= 10) {
            wchar_t buf[16]{};
            std::swprintf(buf, ARRAYSIZE(buf), L"%d%%", d.precip_prob);
            b->SetColor(p.rain);
            ui::DrawTextIn(rt, pop_fmt, buf, D2D1::RectF(kPad + 78.0f, ry, kPad + 116.0f, ry + kDailyRowH), b.Get());
        }

        b->SetColor(p.text2);
        ui::DrawTextIn(rt, min_fmt, FormatTemp(d.min_c, use_f_, false),
                       D2D1::RectF(kPad + 112.0f, ry, kPad + 152.0f, ry + kDailyRowH), b.Get());

        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(bx0, cy - 2.5f, bx1, cy + 2.5f), 2.5f, 2.5f),
                                 track.Get());
        float s0 = bar_x(d.min_c);
        float s1 = bar_x(d.max_c);
        if (s1 - s0 < 6.0f) {
            float mid = (s0 + s1) * 0.5f;
            s0 = std::max(bx0, mid - 3.0f);
            s1 = std::min(bx1, s0 + 6.0f);
        }
        D2D1_GRADIENT_STOP stops[] = {{0.0f, ui::TemperatureColor(d.min_c)}, {1.0f, ui::TemperatureColor(d.max_c)}};
        auto seg = ui::MakeLinearBrush(rt, D2D1::Point2F(s0, 0), D2D1::Point2F(s1, 0), stops, 2);
        if (seg) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(s0, cy - 2.5f, s1, cy + 2.5f), 2.5f, 2.5f),
                                     seg.Get());
        }
        if (i == 0) {
            float cx = std::clamp(bar_x(data_.temp_c), bx0 + 2.0f, bx1 - 2.0f);
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 5.6f, 5.6f), ring.Get());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.8f, 3.8f), knob.Get());
            if (light_) {
                ComPtr<ID2D1SolidColorBrush> edge;
                rt->CreateSolidColorBrush(Rgba(0, 0, 0, 0.25f), edge.GetAddressOf());
                rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 3.8f, 3.8f), edge.Get(), 0.8f);
            }
        }

        b->SetColor(p.text1);
        ui::DrawTextIn(rt, max_fmt, FormatTemp(d.max_c, use_f_, false),
                       D2D1::RectF(kCardW - kPad - 40.0f, ry, kCardW - kPad, ry + kDailyRowH), b.Get());
    }
}

void WeatherPopup::PaintButtonIcon(ID2D1RenderTarget* rt, BtnIcon icon, float x, float y, ID2D1Brush* brush) {
    ID2D1Factory* f = renderer_.factory();
    auto round = RoundStroke(f);
    ComPtr<ID2D1PathGeometry> g;
    f->CreatePathGeometry(g.GetAddressOf());
    ComPtr<ID2D1GeometrySink> s;
    if (!g || FAILED(g->Open(s.GetAddressOf()))) return;
    const float w = 1.3f;
    switch (icon) {
        case BtnIcon::External:
            s->BeginFigure(D2D1::Point2F(x + 6.0f, y + 2.0f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(x + 2.0f, y + 2.0f));
            s->AddLine(D2D1::Point2F(x + 2.0f, y + 12.0f));
            s->AddLine(D2D1::Point2F(x + 12.0f, y + 12.0f));
            s->AddLine(D2D1::Point2F(x + 12.0f, y + 8.0f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            s->BeginFigure(D2D1::Point2F(x + 6.8f, y + 7.2f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(x + 12.5f, y + 1.5f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            s->BeginFigure(D2D1::Point2F(x + 8.5f, y + 1.5f), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(D2D1::Point2F(x + 12.5f, y + 1.5f));
            s->AddLine(D2D1::Point2F(x + 12.5f, y + 5.5f));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            break;
        case BtnIcon::Refresh: {
            const float cx = x + 7.0f, cy = y + 7.0f, r = 5.0f;
            const float a0 = 20.0f * 3.14159265f / 180.0f;
            const float a1 = 310.0f * 3.14159265f / 180.0f;
            D2D1_POINT_2F p0 = D2D1::Point2F(cx + r * std::cos(a0), cy + r * std::sin(a0));
            D2D1_POINT_2F p1 = D2D1::Point2F(cx + r * std::cos(a1), cy + r * std::sin(a1));
            s->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(r, r), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            // Arrowhead at p1 pointing clockwise along tangent (dir at 310 deg = 40 deg)
            const float ta = 40.0f * 3.14159265f / 180.0f;
            const float bx = -std::cos(ta), by = -std::sin(ta);
            const float nx = -std::sin(ta), ny = std::cos(ta);
            s->BeginFigure(D2D1::Point2F(p1.x + 3.2f * bx + 2.4f * nx, p1.y + 3.2f * by + 2.4f * ny), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddLine(p1);
            s->AddLine(D2D1::Point2F(p1.x + 3.2f * bx - 2.4f * nx, p1.y + 3.2f * by - 2.4f * ny));
            s->EndFigure(D2D1_FIGURE_END_OPEN);
            break;
        }
        case BtnIcon::Settings: {
            const float cx = x + 7.0f, cy = y + 7.0f;
            for (int i = 0; i < 8; ++i) {
                float a = i * 3.14159265f / 4.0f;
                s->BeginFigure(D2D1::Point2F(cx + 4.6f * std::cos(a), cy + 4.6f * std::sin(a)), D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddLine(D2D1::Point2F(cx + 6.6f * std::cos(a), cy + 6.6f * std::sin(a)));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
            }
            s->Close();
            rt->DrawGeometry(g.Get(), brush, 1.8f, round.Get());
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 4.2f, 4.2f), brush, w);
            rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), 1.6f, 1.6f), brush, w);
            return;
        }
    }
    s->Close();
    rt->DrawGeometry(g.Get(), brush, w, round.Get());
}

void WeatherPopup::PaintFooter(ID2D1RenderTarget* rt, const Palette& p, float y) {
    (void)y;
    ComPtr<ID2D1SolidColorBrush> bg, fg;
    rt->CreateSolidColorBrush(p.hover, bg.GetAddressOf());
    rt->CreateSolidColorBrush(p.text2, fg.GetAddressOf());
    IDWriteTextFormat* tf = fmts_.Get(ui_font_, 12.5f);
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const Button& btn = buttons_[i];
        const bool hot = (static_cast<int>(i) == hot_btn_);
        const bool down = hot && (static_cast<int>(i) == pressed_btn_);
        if (hot) {
            bg->SetColor(down ? p.press : p.hover);
            rt->FillRoundedRectangle(D2D1::RoundedRect(btn.rc, 6.0f, 6.0f), bg.Get());
        }
        fg->SetColor(hot ? p.text1 : p.text2);
        const float cy = (btn.rc.top + btn.rc.bottom) * 0.5f;
        PaintButtonIcon(rt, btn.icon, btn.rc.left + 10.0f, cy - 7.0f, fg.Get());
        ui::DrawTextIn(rt, tf, btn.text, D2D1::RectF(btn.rc.left + 31.0f, btn.rc.top, btn.rc.right, btn.rc.bottom), fg.Get());
    }
}

// ---------------------------------------------------------------------------
// Surface / presentation

bool WeatherPopup::RenderSurface(UINT dpi) {
    ID2D1DCRenderTarget* rt = renderer_.dc_target();
    if (!rt) return false;
    if (!surface_.Ensure(win_size_.cx, win_size_.cy)) return false;
    std::memset(surface_.bits(), 0, static_cast<size_t>(win_size_.cx) * win_size_.cy * 4);

    RECT rc{0, 0, win_size_.cx, win_size_.cy};
    if (FAILED(rt->BindDC(surface_.dc(), &rc))) return false;
    rt->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    Paint(rt);
    HRESULT hr = rt->EndDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    return SUCCEEDED(hr);
}

bool WeatherPopup::ComputeGeometry(HWND anchor) {
    if (!anchor || !IsWindow(anchor)) return false;
    RECT ar{};
    GetWindowRect(anchor, &ar);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromWindow(anchor, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    UINT dpi = GetDpiForWindow(anchor);
    dpi_ = dpi ? dpi : 96;
    scale_ = dpi_ / 96.0f;

    const RECT& work = mi.rcWork;
    const int gap = static_cast<int>(std::lround(10.0f * scale_));
    const int edge = static_cast<int>(std::lround(10.0f * scale_));
    above_anchor_ = (ar.top + ar.bottom) / 2 > (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2;

    int card_edge_px = 0;
    float avail_px = 0;
    if (above_anchor_) {
        card_edge_px = std::min<LONG>(ar.top, work.bottom) - gap;
        avail_px = static_cast<float>(card_edge_px - work.top - edge);
    } else {
        card_edge_px = std::max<LONG>(ar.bottom, work.top) + gap;
        avail_px = static_cast<float>(work.bottom - edge - card_edge_px);
    }
    max_h_dip_ = std::max(160.0f, avail_px / scale_);
    card_h_ = BuildLayout(max_h_dip_);

    const int m_px = static_cast<int>(std::lround(kMargin * scale_));
    const int card_w_px = static_cast<int>(std::ceil(kCardW * scale_));
    const int card_h_px = static_cast<int>(std::ceil(card_h_ * scale_));
    win_size_.cx = static_cast<int>(std::ceil((kCardW + 2 * kMargin) * scale_));
    win_size_.cy = static_cast<int>(std::ceil((card_h_ + 2 * kMargin) * scale_));

    int card_left = std::clamp<int>(ar.left, work.left + edge, std::max<int>(work.left + edge, work.right - edge - card_w_px));
    int card_top = above_anchor_ ? card_edge_px - card_h_px : card_edge_px;
    win_pos_.x = card_left - m_px;
    win_pos_.y = card_top - m_px;
    return true;
}

void WeatherPopup::Present(BYTE alpha, int offset_px) {
    if (!hwnd_ || !surface_.dc()) return;
    alpha_ = alpha;
    offset_px_ = offset_px;
    HDC screen = GetDC(nullptr);
    POINT pos{win_pos_.x, win_pos_.y + offset_px};
    POINT src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &pos, &win_size_, surface_.dc(), &src, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

void WeatherPopup::BeginShow(HWND anchor) {
    if (!hwnd_ && !Create()) return;
    if (!ComputeGeometry(anchor)) return;
    anchor_ = anchor;
    hot_btn_ = -1;
    pressed_btn_ = -1;
    outside_ms_ = 0;
    if (!RenderSurface(dpi_)) return;

    const int off = static_cast<int>(std::lround(10.0f * scale_)) * (above_anchor_ ? 1 : -1);
    Present(0, off);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    phase_ = Phase::FadingIn;
    anim_start_ = GetTickCount64();
    SetTimer(hwnd_, kTimerAnim, 10, nullptr);
    SetTimer(hwnd_, kTimerPoll, kPollMs, nullptr);
}

void WeatherPopup::BeginHide() {
    if (phase_ == Phase::Hidden || phase_ == Phase::FadingOut) return;
    phase_ = Phase::FadingOut;
    anim_start_ = GetTickCount64();
    SetTimer(hwnd_, kTimerAnim, 10, nullptr);
}

void WeatherPopup::HideImmediate() {
    if (hwnd_) {
        KillTimer(hwnd_, kTimerShow);
        KillTimer(hwnd_, kTimerAnim);
        KillTimer(hwnd_, kTimerPoll);
        if (IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
    }
    phase_ = Phase::Hidden;
    anchor_ = nullptr;
    pending_anchor_ = nullptr;
    mouse_inside_ = false;
    hot_btn_ = -1;
    pressed_btn_ = -1;
    alpha_ = 0;
    offset_px_ = 0;
}

void WeatherPopup::ResumeFadeIn() {
    const float cur = std::clamp(alpha_ / 255.0f, 0.0f, 1.0f);
    // Inverse of EaseOutCubic(t) = 1 - (1 - t)^3
    const float t = 1.0f - std::cbrt(1.0f - cur);
    phase_ = Phase::FadingIn;
    anim_start_ = GetTickCount64() - static_cast<ULONGLONG>(t * kFadeInMs);
    SetTimer(hwnd_, kTimerAnim, 10, nullptr);
}

void WeatherPopup::HideNow() {
    HideImmediate();
}

void WeatherPopup::OnAnimTick() {
    const float elapsed = static_cast<float>(GetTickCount64() - anim_start_);
    if (phase_ == Phase::FadingIn) {
        float t = std::min(1.0f, elapsed / kFadeInMs);
        float e = ui::EaseOutCubic(t);
        int off = static_cast<int>(std::lround((1.0f - e) * 10.0f * scale_)) * (above_anchor_ ? 1 : -1);
        Present(static_cast<BYTE>(std::lround(255.0f * e)), off);
        if (t >= 1.0f) {
            phase_ = Phase::Shown;
            KillTimer(hwnd_, kTimerAnim);
        }
    } else if (phase_ == Phase::FadingOut) {
        float t = std::min(1.0f, elapsed / kFadeOutMs);
        int off = static_cast<int>(std::lround(t * 5.0f * scale_)) * (above_anchor_ ? 1 : -1);
        Present(static_cast<BYTE>(std::lround(255.0f * (1.0f - t))), off);
        if (t >= 1.0f) {
            phase_ = Phase::Hidden;
            KillTimer(hwnd_, kTimerAnim);
            KillTimer(hwnd_, kTimerPoll);
            ShowWindow(hwnd_, SW_HIDE);
            anchor_ = nullptr;
            mouse_inside_ = false;
            hot_btn_ = -1;
            pressed_btn_ = -1;
        }
    } else {
        KillTimer(hwnd_, kTimerAnim);
    }
}

void WeatherPopup::OnPollTick() {
    if (phase_ == Phase::Hidden || phase_ == Phase::FadingOut) return;
    POINT pt{};
    GetCursorPos(&pt);
    bool inside = false;
    if (anchor_ && IsWindow(anchor_) && IsWindowVisible(anchor_)) {
        RECT ar{};
        GetWindowRect(anchor_, &ar);
        inside = PtInRect(&ar, pt) != FALSE;
    } else {
        BeginHide();
        return;
    }
    if (!inside) {
        const int m_px = static_cast<int>(std::lround(kMargin * scale_));
        RECT card{win_pos_.x + m_px, win_pos_.y + m_px, win_pos_.x + win_size_.cx - m_px,
                  win_pos_.y + win_size_.cy - m_px};
        // Include the gap between the card and the anchor so the pointer can travel across
        InflateRect(&card, 0, static_cast<int>(12 * scale_));
        inside = PtInRect(&card, pt) != FALSE;
    }
    if (inside || GetCapture() == hwnd_) {
        outside_ms_ = 0;
    } else {
        outside_ms_ += kPollMs;
        if (outside_ms_ >= kHideGraceMs) BeginHide();
    }
}

void WeatherPopup::RefreshIfShown() {
    if (phase_ == Phase::Hidden || !anchor_) return;
    if (!ComputeGeometry(anchor_)) return;
    if (hot_btn_ >= static_cast<int>(buttons_.size())) hot_btn_ = -1;
    if (RenderSurface(dpi_)) Present(alpha_, offset_px_);
}

// ---------------------------------------------------------------------------
// Public API

void WeatherPopup::SetData(const WeatherData& data, bool use_fahrenheit) {
    data_ = data;
    use_f_ = use_fahrenheit;
    refreshing_ = false;
    RefreshIfShown();
}

void WeatherPopup::SetTheme(bool light_theme) {
    if (light_ == light_theme) return;
    light_ = light_theme;
    RefreshIfShown();
}

void WeatherPopup::SetRefreshing(bool refreshing) {
    if (refreshing_ == refreshing) return;
    refreshing_ = refreshing;
    RefreshIfShown();
}

void WeatherPopup::AnchorEnter(HWND anchor) {
    if (!hwnd_ && !Create()) return;
    anchor_hovered_ = true;
    if (phase_ == Phase::Shown || phase_ == Phase::FadingIn) {
        outside_ms_ = 0;
        if (anchor_ != anchor) {
            anchor_ = anchor;
            RefreshIfShown();
        }
        return;
    }
    if (phase_ == Phase::FadingOut) {
        if (anchor_ == anchor) {
            outside_ms_ = 0;
            ResumeFadeIn();
        } else {
            anchor_ = anchor;
            BeginShow(anchor);
        }
        return;
    }
    pending_anchor_ = anchor;
    SetTimer(hwnd_, kTimerShow, kShowDelayMs, nullptr);
}

void WeatherPopup::AnchorLeave(HWND anchor) {
    (void)anchor;
    anchor_hovered_ = false;
    if (phase_ == Phase::Hidden && hwnd_) {
        KillTimer(hwnd_, kTimerShow);
        pending_anchor_ = nullptr;
    }
}

void WeatherPopup::AnchorGone(HWND anchor) {
    if (pending_anchor_ == anchor) {
        if (hwnd_) KillTimer(hwnd_, kTimerShow);
        pending_anchor_ = nullptr;
    }
    if (anchor_ == anchor && phase_ != Phase::Hidden) {
        BeginHide();
    }
}

bool WeatherPopup::RenderToPng(const wchar_t* path, UINT dpi, float max_height_dip) {
    dpi_ = dpi;
    scale_ = dpi / 96.0f;
    card_h_ = BuildLayout(max_height_dip);
    win_size_.cx = static_cast<int>(std::ceil((kCardW + 2 * kMargin) * scale_));
    win_size_.cy = static_cast<int>(std::ceil((card_h_ + 2 * kMargin) * scale_));
    if (!RenderSurface(dpi)) return false;
    return ui::SaveBgraToPng(path, surface_.bits(), win_size_.cx, win_size_.cy, true);
}

int WeatherPopup::HitButton(POINT client_pt) const {
    const float x = client_pt.x / scale_ - kMargin;
    const float y = client_pt.y / scale_ - kMargin;
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (ui::PtIn(buttons_[i].rc, x, y)) return static_cast<int>(i);
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Window procedure

LRESULT CALLBACK WeatherPopup::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WeatherPopup* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<WeatherPopup*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<WeatherPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT WeatherPopup::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_TIMER:
            if (wParam == kTimerShow) {
                KillTimer(hwnd, kTimerShow);
                HWND a = pending_anchor_;
                pending_anchor_ = nullptr;
                if (anchor_hovered_ && a && IsWindow(a) && IsWindowVisible(a)) BeginShow(a);
            } else if (wParam == kTimerAnim) {
                OnAnimTick();
            } else if (wParam == kTimerPoll) {
                OnPollTick();
            }
            return 0;

        case WM_MOUSEMOVE: {
            if (phase_ == Phase::Hidden) return 0;
            if (!mouse_inside_) {
                mouse_inside_ = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
            }
            outside_ms_ = 0;
            if (phase_ == Phase::FadingOut) {
                ResumeFadeIn();
            }
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            int hit = HitButton(pt);
            if (hit != hot_btn_) {
                hot_btn_ = hit;
                if (RenderSurface(dpi_)) Present(alpha_, offset_px_);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_inside_ = false;
            if (hot_btn_ != -1 || pressed_btn_ != -1) {
                hot_btn_ = -1;
                pressed_btn_ = -1;
                if (RenderSurface(dpi_)) Present(alpha_, offset_px_);
            }
            return 0;

        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(LoadCursorW(nullptr, HitButton(pt) >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }

        case WM_LBUTTONDOWN: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            pressed_btn_ = HitButton(pt);
            if (pressed_btn_ >= 0) {
                SetCapture(hwnd);
                if (RenderSurface(dpi_)) Present(alpha_, offset_px_);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            int hit = HitButton(pt);
            int pressed = pressed_btn_;
            pressed_btn_ = -1;
            if (GetCapture() == hwnd) ReleaseCapture();
            if (pressed >= 0 && pressed == hit) {
                UINT cmd = buttons_[pressed].cmd;
                if (cmd == IDM_REFRESH) {
                    refreshing_ = true;
                    RefreshIfShown();
                } else {
                    HideImmediate();
                }
                if (controller_hwnd_) PostMessageW(controller_hwnd_, WM_COMMAND, cmd, 0);
            } else if (RenderSurface(dpi_)) {
                Present(alpha_, offset_px_);
            }
            return 0;
        }

        case WM_RBUTTONUP:
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}
