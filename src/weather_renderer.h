#pragma once

#include "config.h"
#include "weather_types.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

class WeatherRenderer {
public:
    WeatherRenderer();
    ~WeatherRenderer();

    WeatherRenderer(const WeatherRenderer&) = delete;
    WeatherRenderer& operator=(const WeatherRenderer&) = delete;

    bool Initialize();

    SIZE MeasureWidgetSize(const WeatherData& data,
                           bool use_fahrenheit,
                           int taskbar_height_px,
                           UINT dpi) const;

    bool RenderToLayeredWindow(HWND hwnd,
                               POINT screen_pos,
                               SIZE size_px,
                               const WeatherData& data,
                               bool use_fahrenheit,
                               VisualStyle style,
                               bool light_theme,
                               bool hovered,
                               bool pressed,
                               UINT dpi);

    bool RenderToPng(const wchar_t* path,
                     const WeatherData& data,
                     bool use_fahrenheit,
                     VisualStyle style,
                     bool light_theme,
                     int taskbar_height_px,
                     UINT dpi);

    // Shared resources for the popup / settings UI
    ID2D1Factory* factory() const noexcept { return d2d_factory_.Get(); }
    IDWriteFactory* dwrite() const noexcept { return dwrite_factory_.Get(); }
    ID2D1DCRenderTarget* dc_target() const noexcept { return dc_rt_.Get(); }

    // Vector weather icon usable on any render target created from factory()
    void DrawWeatherIcon(ID2D1RenderTarget* rt,
                         WeatherIcon icon,
                         float cx,
                         float cy,
                         float r,
                         bool light_theme) const;

private:
    void DrawWidget(ID2D1RenderTarget* rt,
                    float w_dip,
                    float h_dip,
                    const WeatherData& data,
                    bool use_fahrenheit,
                    VisualStyle style,
                    bool light_theme,
                    bool hovered,
                    bool pressed) const;
    void DrawCloud(ID2D1RenderTarget* rt, float cx, float cy, float r, D2D1_COLOR_F fill, D2D1_COLOR_F edge) const;
    void DrawSun(ID2D1RenderTarget* rt, float cx, float cy, float r) const;
    void DrawMoon(ID2D1RenderTarget* rt, float cx, float cy, float r, bool light_theme) const;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2d_factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_factory_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> dc_rt_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> temp_format_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> cond_format_;
    bool initialized_ = false;
};
