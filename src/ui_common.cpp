#include "ui_common.h"

#include "weather_types.h"

#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace ui {

D2D1_COLOR_F TemperatureColor(double t) {
    struct Stop { double t; int r, g, b; };
    static const Stop kStops[] = {
        {-15.0,  98, 120, 255},
        { -5.0,  80, 160, 255},
        {  5.0,  64, 200, 230},
        { 14.0,  92, 214, 160},
        { 22.0, 246, 200,  72},
        { 30.0, 255, 140,  60},
        { 38.0, 240,  76,  76},
    };
    if (t <= kStops[0].t) return Rgba(kStops[0].r, kStops[0].g, kStops[0].b);
    for (size_t i = 1; i < std::size(kStops); ++i) {
        if (t <= kStops[i].t) {
            const auto& a = kStops[i - 1];
            const auto& b = kStops[i];
            float k = static_cast<float>((t - a.t) / (b.t - a.t));
            return Lerp(Rgba(a.r, a.g, a.b), Rgba(b.r, b.g, b.b), k);
        }
    }
    const auto& last = kStops[std::size(kStops) - 1];
    return Rgba(last.r, last.g, last.b);
}

D2D1_COLOR_F ConditionTint(int icon) {
    switch (static_cast<WeatherIcon>(icon)) {
        case WeatherIcon::ClearDay:          return Rgba(255, 168, 52);
        case WeatherIcon::PartlyCloudyDay:   return Rgba(255, 186, 90);
        case WeatherIcon::ClearNight:
        case WeatherIcon::PartlyCloudyNight: return Rgba(120, 120, 255);
        case WeatherIcon::Cloudy:
        case WeatherIcon::Fog:               return Rgba(140, 160, 186);
        case WeatherIcon::Drizzle:
        case WeatherIcon::Rain:
        case WeatherIcon::HeavyRain:         return Rgba(64, 140, 255);
        case WeatherIcon::Snow:              return Rgba(150, 205, 255);
        case WeatherIcon::Thunderstorm:      return Rgba(176, 112, 255);
        default:                             return Rgba(120, 160, 220);
    }
}

bool IsAppsLightTheme() {
    DWORD val = 1;
    DWORD size = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &size) == ERROR_SUCCESS) {
        return val != 0;
    }
    return true;
}

std::wstring PickFontFamily(IDWriteFactory* factory, std::initializer_list<const wchar_t*> candidates) {
    const wchar_t* fallback = L"Segoe UI";
    for (const wchar_t* c : candidates) fallback = c;
    if (!factory) return fallback;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> fonts;
    if (FAILED(factory->GetSystemFontCollection(fonts.GetAddressOf(), FALSE))) return fallback;
    for (const wchar_t* c : candidates) {
        UINT32 idx = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(fonts->FindFamilyName(c, &idx, &exists)) && exists) return c;
    }
    return fallback;
}

// ---------------------------------------------------------------------------
Surface::~Surface() {
    Release();
}

void Surface::Release() {
    if (mem_dc_) {
        if (old_bmp_) SelectObject(mem_dc_, old_bmp_);
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
    }
    if (dib_) {
        DeleteObject(dib_);
        dib_ = nullptr;
    }
    old_bmp_ = nullptr;
    bits_ = nullptr;
    w_ = h_ = 0;
}

bool Surface::Ensure(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    if (mem_dc_ && width == w_ && height == h_) return true;
    Release();

    HDC screen = GetDC(nullptr);
    mem_dc_ = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!mem_dc_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib_ = CreateDIBSection(mem_dc_, &bmi, DIB_RGB_COLORS, &bits_, nullptr, 0);
    if (!dib_) {
        Release();
        return false;
    }
    old_bmp_ = SelectObject(mem_dc_, dib_);
    w_ = width;
    h_ = height;
    return true;
}

// ---------------------------------------------------------------------------
IDWriteTextFormat* TextFormats::Get(const std::wstring& family, float size, DWRITE_FONT_WEIGHT weight,
                                    DWRITE_TEXT_ALIGNMENT align, DWRITE_PARAGRAPH_ALIGNMENT para, bool wrap) {
    Key key{family, static_cast<int>(std::lround(size * 100)), static_cast<int>(weight),
            static_cast<int>(align), static_cast<int>(para), wrap};
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.Get();
    if (!factory_) return nullptr;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
    if (FAILED(factory_->CreateTextFormat(family.c_str(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", fmt.GetAddressOf()))) {
        return nullptr;
    }
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(para);
    fmt->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!wrap) {
        Microsoft::WRL::ComPtr<IDWriteInlineObject> sign;
        if (SUCCEEDED(factory_->CreateEllipsisTrimmingSign(fmt.Get(), sign.GetAddressOf()))) {
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            fmt->SetTrimming(&trim, sign.Get());
        }
    }
    IDWriteTextFormat* raw = fmt.Get();
    cache_.emplace(std::move(key), std::move(fmt));
    return raw;
}

float TextFormats::Measure(IDWriteTextFormat* fmt, const std::wstring& text, float max_width) const {
    if (!factory_ || !fmt || text.empty()) return 0.0f;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                                          max_width, 100.0f, layout.GetAddressOf()))) {
        return 0.0f;
    }
    layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    DWRITE_TEXT_METRICS m{};
    if (FAILED(layout->GetMetrics(&m))) return 0.0f;
    return m.widthIncludingTrailingWhitespace;
}

float TextFormats::MeasureHeight(IDWriteTextFormat* fmt, const std::wstring& text, float max_width) const {
    if (!factory_ || !fmt || text.empty()) return 0.0f;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                                          max_width, 2000.0f, layout.GetAddressOf()))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS m{};
    if (FAILED(layout->GetMetrics(&m))) return 0.0f;
    return m.height;
}

void DrawTextIn(ID2D1RenderTarget* rt, IDWriteTextFormat* fmt, const std::wstring& text,
                const D2D1_RECT_F& rc, ID2D1Brush* brush) {
    if (!rt || !fmt || !brush || text.empty()) return;
    rt->DrawText(text.c_str(), static_cast<UINT32>(text.size()), fmt, rc, brush,
                 D2D1_DRAW_TEXT_OPTIONS_NONE);
}

Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> MakeLinearBrush(
    ID2D1RenderTarget* rt, D2D1_POINT_2F p0, D2D1_POINT_2F p1,
    const D2D1_GRADIENT_STOP* stops, UINT32 count) {
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> coll;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> brush;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, count, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP,
                                                   coll.GetAddressOf()))) {
        rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), coll.Get(),
                                      brush.GetAddressOf());
    }
    return brush;
}

bool SaveBgraToPng(const wchar_t* path, const void* bits, int width, int height, bool premultiplied) {
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.GetAddressOf())))) {
        return false;
    }
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(wic->CreateStream(stream.GetAddressOf()))) return false;
    if (FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE))) return false;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf()))) return false;
    if (FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    if (FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr))) return false;
    if (FAILED(frame->Initialize(nullptr))) return false;
    if (FAILED(frame->SetSize(width, height))) return false;
    WICPixelFormatGUID fmt = premultiplied ? GUID_WICPixelFormat32bppPBGRA : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;

    Microsoft::WRL::ComPtr<IWICBitmap> bmp;
    WICPixelFormatGUID src_fmt = premultiplied ? GUID_WICPixelFormat32bppPBGRA : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(wic->CreateBitmapFromMemory(width, height, src_fmt, width * 4, width * height * 4,
                                           static_cast<BYTE*>(const_cast<void*>(bits)), bmp.GetAddressOf()))) {
        return false;
    }
    if (FAILED(frame->WriteSource(bmp.Get(), nullptr))) return false;
    if (FAILED(frame->Commit())) return false;
    return SUCCEEDED(encoder->Commit());
}

} // namespace ui
