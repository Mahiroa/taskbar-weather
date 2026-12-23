#include "weather_renderer.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr float kPi = 3.14159265358979323846f;

D2D1_COLOR_F ColorRGBA(int r, int g, int b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

void GetWidgetStrings(const WeatherData& data, bool use_fahrenheit, std::wstring& line1, std::wstring& line2) {
    if (data.valid) {
        line1 = FormatTemp(data.temp_c, use_fahrenheit, true);
        line2 = data.condition_text.empty() ? L"未知" : data.condition_text;
    } else if (!data.error_message.empty()) {
        line1 = L"离线";
        line2 = L"点击重试";
    } else {
        line1 = L"--°";
        line2 = L"加载中";
    }
}

} // namespace

WeatherRenderer::WeatherRenderer() = default;
WeatherRenderer::~WeatherRenderer() = default;

bool WeatherRenderer::Initialize() {
    if (initialized_) return true;

    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_factory_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                             reinterpret_cast<IUnknown**>(dwrite_factory_.GetAddressOf()));
    if (FAILED(hr)) return false;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    hr = d2d_factory_->CreateDCRenderTarget(&props, dc_rt_.GetAddressOf());
    if (FAILED(hr)) {
        props.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        hr = d2d_factory_->CreateDCRenderTarget(&props, dc_rt_.GetAddressOf());
    }
    if (FAILED(hr)) return false;

    // Crucial: ClearType produces dark/colored fringes on alpha-layered windows
    dc_rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc_rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    hr = dwrite_factory_->CreateTextFormat(
        L"Microsoft YaHei UI", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        12.5f, L"zh-CN", temp_format_.GetAddressOf());
    if (FAILED(hr)) return false;

    hr = dwrite_factory_->CreateTextFormat(
        L"Microsoft YaHei UI", nullptr,
        DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10.5f, L"zh-CN", cond_format_.GetAddressOf());
    if (FAILED(hr)) return false;

    temp_format_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    temp_format_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    temp_format_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    cond_format_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    cond_format_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    cond_format_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    initialized_ = true;
    return true;
}

SIZE WeatherRenderer::MeasureWidgetSize(const WeatherData& data,
                                        bool use_fahrenheit,
                                        int taskbar_height_px,
                                        UINT dpi) const {
    const float scale = (dpi > 0 ? dpi : 96) / 96.0f;
    const float tb_h_dip = taskbar_height_px / scale;
    const float h_dip = std::clamp(tb_h_dip - 8.0f, 32.0f, 44.0f);

    std::wstring line1, line2;
    GetWidgetStrings(data, use_fahrenheit, line1, line2);

    float text_w = 46.0f;
    if (dwrite_factory_ && temp_format_ && cond_format_) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> l1, l2;
        if (SUCCEEDED(dwrite_factory_->CreateTextLayout(line1.c_str(), static_cast<UINT32>(line1.size()),
                                                        temp_format_.Get(), 200.0f, 24.0f, l1.GetAddressOf()))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(l1->GetMetrics(&m))) {
                text_w = std::max(text_w, m.widthIncludingTrailingWhitespace);
            }
        }
        if (SUCCEEDED(dwrite_factory_->CreateTextLayout(line2.c_str(), static_cast<UINT32>(line2.size()),
                                                        cond_format_.Get(), 200.0f, 24.0f, l2.GetAddressOf()))) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(l2->GetMetrics(&m))) {
                text_w = std::max(text_w, m.widthIncludingTrailingWhitespace);
            }
        }
    }

    // Left padding (10) + icon (24) + gap (8) + text + right padding (12)
    float w_dip = std::clamp(10.0f + 24.0f + 8.0f + text_w + 12.0f, 92.0f, 168.0f);
    return SIZE{
        static_cast<LONG>(std::ceil(w_dip * scale)),
        static_cast<LONG>(std::ceil(h_dip * scale))
    };
}

void WeatherRenderer::DrawSun(ID2D1RenderTarget* rt, float cx, float cy, float r) const {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> core, ray;
    rt->CreateSolidColorBrush(ColorRGBA(255, 184, 34), core.GetAddressOf());
    rt->CreateSolidColorBrush(ColorRGBA(255, 162, 18, 0.92f), ray.GetAddressOf());

    float inner = r * 0.50f;
    float r1 = r * 0.72f;
    float r2 = r * 0.96f;
    for (int i = 0; i < 8; ++i) {
        float ang = i * (kPi / 4.0f);
        float c = std::cos(ang), s = std::sin(ang);
        rt->DrawLine(D2D1::Point2F(cx + c * r1, cy + s * r1),
                     D2D1::Point2F(cx + c * r2, cy + s * r2),
                     ray.Get(), std::max(1.3f, r * 0.14f));
    }
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), inner, inner), core.Get());
}

void WeatherRenderer::DrawMoon(ID2D1RenderTarget* rt, float cx, float cy, float r, bool light_theme) const {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> moon;
    D2D1_COLOR_F col = light_theme ? ColorRGBA(108, 128, 210) : ColorRGBA(240, 212, 118);
    rt->CreateSolidColorBrush(col, moon.GetAddressOf());

    Microsoft::WRL::ComPtr<ID2D1EllipseGeometry> outer, cut;
    d2d_factory_->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(cx, cy), r * 0.74f, r * 0.74f), outer.GetAddressOf());
    d2d_factory_->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(cx + r * 0.34f, cy - r * 0.24f), r * 0.62f, r * 0.62f), cut.GetAddressOf());

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> crescent;
    d2d_factory_->CreatePathGeometry(crescent.GetAddressOf());
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(crescent->Open(sink.GetAddressOf()))) {
        outer->CombineWithGeometry(cut.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.Get());
        sink->Close();
        rt->FillGeometry(crescent.Get(), moon.Get());
    }
}

void WeatherRenderer::DrawCloud(ID2D1RenderTarget* rt, float cx, float cy, float r,
                                D2D1_COLOR_F fill, D2D1_COLOR_F edge) const {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> fill_b, edge_b;
    rt->CreateSolidColorBrush(fill, fill_b.GetAddressOf());
    rt->CreateSolidColorBrush(edge, edge_b.GetAddressOf());

    D2D1_ROUNDED_RECT base = D2D1::RoundedRect(
        D2D1::RectF(cx - r * 0.78f, cy - r * 0.02f, cx + r * 0.78f, cy + r * 0.56f),
        r * 0.30f, r * 0.29f);
    rt->FillRoundedRectangle(base, fill_b.Get());
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - r * 0.28f, cy - r * 0.06f), r * 0.42f, r * 0.38f), fill_b.Get());
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + r * 0.22f, cy - r * 0.16f), r * 0.46f, r * 0.44f), fill_b.Get());
    rt->DrawRoundedRectangle(base, edge_b.Get(), 0.6f);
}

void WeatherRenderer::DrawWeatherIcon(ID2D1RenderTarget* rt,
                                      WeatherIcon icon,
                                      float cx,
                                      float cy,
                                      float r,
                                      bool light_theme) const {
    const D2D1_COLOR_F cloud_light = light_theme ? ColorRGBA(248, 250, 253) : ColorRGBA(225, 232, 240);
    const D2D1_COLOR_F cloud_gray  = light_theme ? ColorRGBA(186, 198, 214) : ColorRGBA(172, 186, 206);
    const D2D1_COLOR_F cloud_dark  = light_theme ? ColorRGBA(138, 152, 174) : ColorRGBA(132, 146, 168);
    const D2D1_COLOR_F cloud_edge  = light_theme ? ColorRGBA(120, 134, 156, 0.28f) : ColorRGBA(255, 255, 255, 0.18f);

    switch (icon) {
        case WeatherIcon::ClearDay:
            DrawSun(rt, cx, cy, r);
            break;
        case WeatherIcon::ClearNight:
            DrawMoon(rt, cx, cy, r, light_theme);
            break;
        case WeatherIcon::PartlyCloudyDay:
            DrawSun(rt, cx - r * 0.28f, cy - r * 0.24f, r * 0.66f);
            DrawCloud(rt, cx + r * 0.10f, cy + r * 0.12f, r * 0.80f, cloud_light, cloud_edge);
            break;
        case WeatherIcon::PartlyCloudyNight:
            DrawMoon(rt, cx - r * 0.26f, cy - r * 0.24f, r * 0.64f, light_theme);
            DrawCloud(rt, cx + r * 0.10f, cy + r * 0.14f, r * 0.78f, cloud_light, cloud_edge);
            break;
        case WeatherIcon::Cloudy:
            DrawCloud(rt, cx - r * 0.18f, cy - r * 0.16f, r * 0.68f, cloud_gray, cloud_edge);
            DrawCloud(rt, cx + r * 0.10f, cy + r * 0.12f, r * 0.82f, cloud_light, cloud_edge);
            break;
        case WeatherIcon::Fog: {
            DrawCloud(rt, cx, cy - r * 0.18f, r * 0.72f, cloud_gray, cloud_edge);
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> fog_b;
            rt->CreateSolidColorBrush(light_theme ? ColorRGBA(120, 136, 156, 0.85f) : ColorRGBA(185, 198, 214, 0.85f),
                                      fog_b.GetAddressOf());
            rt->DrawLine(D2D1::Point2F(cx - r * 0.64f, cy + r * 0.42f),
                         D2D1::Point2F(cx + r * 0.56f, cy + r * 0.42f), fog_b.Get(), 1.5f);
            rt->DrawLine(D2D1::Point2F(cx - r * 0.44f, cy + r * 0.70f),
                         D2D1::Point2F(cx + r * 0.72f, cy + r * 0.70f), fog_b.Get(), 1.5f);
            break;
        }
        case WeatherIcon::Drizzle:
        case WeatherIcon::Rain:
        case WeatherIcon::HeavyRain: {
            DrawCloud(rt, cx, cy - r * 0.16f, r * 0.80f,
                      icon == WeatherIcon::HeavyRain ? cloud_dark : cloud_gray, cloud_edge);
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> drop_b;
            rt->CreateSolidColorBrush(ColorRGBA(52, 148, 240), drop_b.GetAddressOf());
            int count = (icon == WeatherIcon::HeavyRain) ? 3 : (icon == WeatherIcon::Rain ? 3 : 2);
            float start_x = cx - r * (count == 3 ? 0.36f : 0.22f);
            float step_x = r * (count == 3 ? 0.36f : 0.44f);
            for (int i = 0; i < count; ++i) {
                float x = start_x + i * step_x;
                float y1 = cy + r * 0.36f;
                float y2 = cy + r * (icon == WeatherIcon::HeavyRain ? 0.82f : 0.68f);
                rt->DrawLine(D2D1::Point2F(x, y1), D2D1::Point2F(x - r * 0.12f, y2), drop_b.Get(), 1.45f);
            }
            break;
        }
        case WeatherIcon::Snow: {
            DrawCloud(rt, cx, cy - r * 0.16f, r * 0.80f, cloud_light, cloud_edge);
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> snow_b;
            rt->CreateSolidColorBrush(light_theme ? ColorRGBA(108, 174, 232) : ColorRGBA(228, 242, 255),
                                      snow_b.GetAddressOf());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx - r * 0.36f, cy + r * 0.56f), r * 0.13f, r * 0.13f), snow_b.Get());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy + r * 0.70f), r * 0.13f, r * 0.13f), snow_b.Get());
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + r * 0.36f, cy + r * 0.56f), r * 0.13f, r * 0.13f), snow_b.Get());
            break;
        }
        case WeatherIcon::Thunderstorm: {
            DrawCloud(rt, cx, cy - r * 0.18f, r * 0.82f, cloud_dark, cloud_edge);
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bolt_b;
            rt->CreateSolidColorBrush(ColorRGBA(255, 198, 28), bolt_b.GetAddressOf());
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> bolt;
            d2d_factory_->CreatePathGeometry(bolt.GetAddressOf());
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(bolt->Open(sink.GetAddressOf()))) {
                sink->BeginFigure(D2D1::Point2F(cx + r * 0.08f, cy + r * 0.18f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(cx - r * 0.22f, cy + r * 0.56f));
                sink->AddLine(D2D1::Point2F(cx + r * 0.02f, cy + r * 0.56f));
                sink->AddLine(D2D1::Point2F(cx - r * 0.12f, cy + r * 0.92f));
                sink->AddLine(D2D1::Point2F(cx + r * 0.28f, cy + r * 0.46f));
                sink->AddLine(D2D1::Point2F(cx + r * 0.04f, cy + r * 0.46f));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                rt->FillGeometry(bolt.Get(), bolt_b.Get());
            }
            break;
        }
        case WeatherIcon::Unknown:
        default:
            DrawCloud(rt, cx, cy, r * 0.76f, cloud_gray, cloud_edge);
            break;
    }
}

bool WeatherRenderer::RenderToLayeredWindow(HWND hwnd,
                                            POINT screen_pos,
                                            SIZE size_px,
                                            const WeatherData& data,
                                            bool use_fahrenheit,
                                            VisualStyle style,
                                            bool light_theme,
                                            bool hovered,
                                            bool pressed,
                                            UINT dpi) {
    if (!initialized_ && !Initialize()) return false;
    if (size_px.cx <= 0 || size_px.cy <= 0) return false;

    HDC screen_dc = GetDC(nullptr);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    if (!mem_dc) {
        ReleaseDC(nullptr, screen_dc);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size_px.cx;
    bmi.bmiHeader.biHeight = -size_px.cy; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) {
        DeleteDC(mem_dc);
        ReleaseDC(nullptr, screen_dc);
        return false;
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, dib);

    RECT bind_rc{0, 0, size_px.cx, size_px.cy};
    HRESULT hr = dc_rt_->BindDC(mem_dc, &bind_rc);
    if (SUCCEEDED(hr)) {
        const float eff_dpi = static_cast<float>(dpi > 0 ? dpi : 96);
        const float scale = eff_dpi / 96.0f;
        const float w_dip = size_px.cx / scale;
        const float h_dip = size_px.cy / scale;

        dc_rt_->SetDpi(eff_dpi, eff_dpi);
        dc_rt_->BeginDraw();
        dc_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));

        // Background pill (always alpha >= 1/255 so layered hit-testing catches clicks everywhere)
        D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(
            D2D1::RectF(0.5f, 0.5f, w_dip - 0.5f, h_dip - 0.5f),
            6.0f, 6.0f);

        D2D1_COLOR_F bg{};
        D2D1_COLOR_F border{};
        bool draw_border = false;

        if (style == VisualStyle::Card) {
            draw_border = true;
            if (light_theme) {
                if (pressed) bg = ColorRGBA(255, 255, 255, 0.78f);
                else if (hovered) bg = ColorRGBA(255, 255, 255, 0.64f);
                else bg = ColorRGBA(240, 236, 228, 0.44f);
                border = ColorRGBA(0, 0, 0, hovered ? 0.10f : 0.06f);
            } else {
                if (pressed) bg = ColorRGBA(255, 255, 255, 0.22f);
                else if (hovered) bg = ColorRGBA(255, 255, 255, 0.16f);
                else bg = ColorRGBA(255, 255, 255, 0.08f);
                border = ColorRGBA(255, 255, 255, hovered ? 0.14f : 0.08f);
            }
        } else {
            if (light_theme) {
                if (pressed) bg = ColorRGBA(255, 255, 255, 0.66f);
                else if (hovered) bg = ColorRGBA(255, 255, 255, 0.48f);
                else bg = D2D1::ColorF(0, 0, 0, 0.004f);
                if (hovered || pressed) {
                    draw_border = true;
                    border = ColorRGBA(0, 0, 0, 0.06f);
                }
            } else {
                if (pressed) bg = ColorRGBA(255, 255, 255, 0.18f);
                else if (hovered) bg = ColorRGBA(255, 255, 255, 0.12f);
                else bg = D2D1::ColorF(0, 0, 0, 0.004f);
                if (hovered || pressed) {
                    draw_border = true;
                    border = ColorRGBA(255, 255, 255, 0.10f);
                }
            }
        }

        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> bg_b, border_b;
        dc_rt_->CreateSolidColorBrush(bg, bg_b.GetAddressOf());
        dc_rt_->FillRoundedRectangle(pill, bg_b.Get());
        if (draw_border) {
            dc_rt_->CreateSolidColorBrush(border, border_b.GetAddressOf());
            dc_rt_->DrawRoundedRectangle(pill, border_b.Get(), 0.8f);
        }

        // Vector weather icon on the left
        DrawWeatherIcon(dc_rt_.Get(), data.valid ? data.icon : WeatherIcon::PartlyCloudyDay,
                        21.0f, h_dip * 0.5f, 10.5f, light_theme);

        // Two-line text on the right
        std::wstring line1, line2;
        GetWidgetStrings(data, use_fahrenheit, line1, line2);

        D2D1_COLOR_F primary_ink = light_theme ? ColorRGBA(28, 28, 28) : ColorRGBA(246, 246, 246);
        D2D1_COLOR_F secondary_ink = light_theme ? ColorRGBA(84, 84, 84) : ColorRGBA(200, 206, 214);
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> p_brush, s_brush;
        dc_rt_->CreateSolidColorBrush(primary_ink, p_brush.GetAddressOf());
        dc_rt_->CreateSolidColorBrush(secondary_ink, s_brush.GetAddressOf());

        const float text_left = 38.0f;
        const float text_right = w_dip - 8.0f;
        const float mid_y = h_dip * 0.5f;

        dc_rt_->DrawText(line1.c_str(), static_cast<UINT32>(line1.size()),
                         temp_format_.Get(),
                         D2D1::RectF(text_left, mid_y - 15.0f, text_right, mid_y + 1.0f),
                         p_brush.Get());
        dc_rt_->DrawText(line2.c_str(), static_cast<UINT32>(line2.size()),
                         cond_format_.Get(),
                         D2D1::RectF(text_left, mid_y - 1.0f, text_right, mid_y + 14.5f),
                         s_brush.Get());

        hr = dc_rt_->EndDraw();
    }

    bool ok = false;
    if (SUCCEEDED(hr)) {
        POINT src_pt{0, 0};
        BLENDFUNCTION blend{};
        blend.BlendOp = AC_SRC_OVER;
        blend.BlendFlags = 0;
        blend.SourceConstantAlpha = 255;
        blend.AlphaFormat = AC_SRC_ALPHA;

        ok = UpdateLayeredWindow(hwnd, screen_dc, &screen_pos, &size_px, mem_dc, &src_pt, 0, &blend, ULW_ALPHA) != FALSE;
    }

    SelectObject(mem_dc, old_bmp);
    DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
    return ok;
}
