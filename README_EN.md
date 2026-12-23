<div align="center">

<img src="docs/assets/hero-poster.jpg" alt="TaskbarWeather Anime Promotional Poster" width="100%" />

# TaskbarWeather

**Ultra-lightweight, native Windows 11 multi-monitor taskbar weather widget**  
**Purpose-built to replace Windows' sluggish, high-overhead native Widgets weather**

Built natively with **C++20 + Win32 + Direct2D / DirectWrite + WinHTTP**  
Statically linked CRT · Single-file portable · Zero WebView2 / Widgets.exe bloat or news feed clutter

<p>
  <img src="https://img.shields.io/badge/Platform-Windows%2011%20%7C%2010-0078D4?style=flat-square&logo=windows&logoColor=white" alt="Windows 11 | 10" />
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/UI-Direct2D%20%2F%20DirectWrite-38BDF8?style=flat-square" alt="Direct2D / DirectWrite" />
  <img src="https://img.shields.io/badge/Runtime-Zero%20Dependencies-10B981?style=flat-square" alt="Zero Dependencies" />
  <img src="https://img.shields.io/badge/Version-v2.0-F59E0B?style=flat-square" alt="v2.0" />
  <img src="https://img.shields.io/badge/License-MIT-6366F1?style=flat-square" alt="MIT License" />
</p>

<p>
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

<p>
  <a href="#-why-replace-windows-native-widgets-weather">Why</a> ·
  <a href="#-highlights">Highlights</a> ·
  <a href="#-screenshots">Screenshots</a> ·
  <a href="#-weather-providers">Providers</a> ·
  <a href="#-build--run">Build &amp; Run</a> ·
  <a href="#-configuration--portable-mode">Configuration</a> ·
  <a href="#-project-structure">Structure</a> ·
  <a href="#-contributing">Contributing</a>
</p>

</div>

---

## ✨ Why Replace Windows Native Widgets Weather?

Windows 11's built-in taskbar weather runs on **Widgets + WebView2**:

- 🐘 **Heavy resource usage**: Background WebView2 processes easily consume hundreds of MB of RAM.
- 🐢 **Laggy & sluggish UX**: Hovering often causes blank flashes, stutter, slow rendering, and unwanted news feeds.
- 🖥️ **Poor multi-monitor control**: No clean way to keep weather strictly on secondary monitors, with rough negative-coordinate and mixed-DPI support.

**TaskbarWeather** was created specifically to **replace Windows' heavy, laggy native Widgets weather feature**. Turn off Windows Widgets and enjoy an instant, ad-free, multi-monitor-friendly taskbar weather widget built in pure **C++20 + Direct2D** — only a few MB of RAM, 0.0% idle CPU.

<div align="center">
  <img src="docs/assets/promo-themes.jpg" alt="Day and Night Themes with Real Hover Weather Popups" width="100%" />
  <sub><em>Real Light &amp; Dark Hover Popups · 24-Hour Temperature Spline · 7-Day Range Bars · Follows Windows 11 System Theme</em></sub>
</div>

---

## 🌟 Highlights

| Feature | Details |
| :--- | :--- |
| **🪶 Ultra-Lightweight Native** | Statically linked CRT, standalone executable, only a few MB of RAM, **0.0% idle CPU**. Repaints strictly on data refresh, hover interaction, or display changes. |
| **🎨 Custom Direct2D Popup** | Smooth hover detail card featuring a **24-hour temperature curve with precipitation bars**, humidity / wind / UV / pressure metrics, **7-day temperature range bars**, sunrise/sunset times, and interruptible fade animations. |
| **🖥️ Flexible Multi-Monitor** | Enumerates every display (model, resolution, independent DPI, primary/secondary) and `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`. Defaults to **secondary monitors only** (auto-falls back on single-monitor setups), with Primary, All, and Custom selection modes. |
| **🔍 Mixed DPI & Negative Coords** | Full **Per-Monitor V2 DPI** awareness and negative virtual-desktop coordinates with automatic repositioning on display changes. |
| **🎮 Per-Monitor Fullscreen Hide** | Automatically hides only the widget on a monitor running a fullscreen app or game, keeping widgets on other monitors visible. |
| **🌦️ Multi-Provider Weather** | Defaults to **MSN Weather** (no API key required). Also supports **Open-Meteo** (open-source models, no key) and **QWeather** (custom API Host + Key). Uses a **single background request** broadcast across all monitors. |
| **🔗 One-Click Forecast Link** | Left-click opens your default browser to **MSN Weather** (default), **Windy**, **QWeather fxLink**, or a custom `{lat}` / `{lon}` / `{city}` URL template. |
| **💾 Portable Mode & Auto-Start** | Toggle tray icon and run-on-startup from the native settings UI. Create an empty `portable.mode` file beside the `.exe` to store `config.ini` locally. |

<div align="center">
  <img src="docs/assets/promo-multimonitor.jpg" alt="Multi-Monitor Lightweight Workstation Illustration" width="100%" />
  <sub><em>Tailored for Multi-Monitor Windows 11 Taskbars · Feather-Light Native Performance</em></sub>
</div>

---

## 📸 Screenshots

All UI screenshots below are real high-DPI renders exported directly by `TaskbarWeather.exe --preview` using **Direct2D**.

### Hover Weather Popup (Dark / Light)

<table>
  <tr>
    <th align="center">Dark Theme</th>
    <th align="center">Light Theme</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/popup_dark.png" alt="Dark weather popup" width="360" /></td>
    <td align="center"><img src="docs/assets/screenshots/popup_light.png" alt="Light weather popup" width="360" /></td>
  </tr>
</table>

### Native Direct2D Settings Window

<table>
  <tr>
    <th align="center">Display &amp; Appearance (Dark)</th>
    <th align="center">Display &amp; Appearance (Light)</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/settings_tab0_dark.png" alt="Settings - Appearance (Dark)" width="440" /></td>
    <td align="center"><img src="docs/assets/screenshots/settings_tab0_light.png" alt="Settings - Appearance (Light)" width="440" /></td>
  </tr>
  <tr>
    <th align="center">City &amp; Weather Providers</th>
    <th align="center">Refresh &amp; Interaction</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/settings_tab1_dark.png" alt="Settings - City and Providers" width="440" /></td>
    <td align="center"><img src="docs/assets/screenshots/settings_tab2_dark.png" alt="Settings - Refresh and Interaction" width="440" /></td>
  </tr>
</table>

<div align="center">
  <img src="docs/assets/promo-weather-states.jpg" alt="Sunny, Partly Cloudy, Rain, and Starry Night Anime Showcase" width="100%" />
  <sub><em>Sunny · Partly Cloudy · Rain · Clear Night — Native Vector Weather Icons with Automatic Day/Night States</em></sub>
</div>

---

## 🌤️ Weather Providers

| Provider | Default | API Key | Notes |
| :--- | :---: | :---: | :--- |
| **MSN Weather** | ✅ Recommended | No | Rich current conditions, feels-like, humidity, wind, UV, pressure, sunrise/sunset, 24h & multi-day forecasts. |
| **Open-Meteo** | Optional | No | Open-source meteorological models with IP auto-location and city search. |
| **QWeather** | Optional | Yes | Bring your own API Host & Key; supports opening `fxLink` forecast pages. |

---

## 🛠️ Build & Run

### Prerequisites

- Windows 11 (recommended) or Windows 10
- Visual Studio 2022 / 2026 with **Desktop development with C++** and Windows SDK
- CMake 3.20+ and Ninja

### Build (Release)

```powershell
cmd /c "call `"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build"
```

### Run Unit Tests

```powershell
.\build\TaskbarWeatherTests.exe
```

### Launch

```powershell
.\build\TaskbarWeather.exe
```

### Offscreen UI Preview

```powershell
New-Item -ItemType Directory -Force -Path preview_out | Out-Null
.\build\TaskbarWeather.exe --preview preview_out
```

---

## ⚙️ Configuration & Portable Mode

- **Default config**: `%APPDATA%\TaskbarWeather\config.ini`
- **Portable mode**: Place an empty file named `portable.mode` next to `TaskbarWeather.exe` to read/write `config.ini` beside the executable.
- **Options include**: UI theme (Dark / Light / Auto), taskbar card style (Rounded Card / Transparent), horizontal offset, monitor selection, IP or manual city/coordinates, refresh interval (5–120 min), °C/°F unit, click-through web target, tray icon toggle, and launch on startup.

---

## 📁 Project Structure

```text
taskbar-weather/
├── CMakeLists.txt             # CMake build (static CRT, zero runtime deps)
├── LICENSE                    # MIT License
├── CONTRIBUTING.md            # Contribution guide
├── README.md                  # Chinese README
├── README_EN.md               # English README
├── docs/
│   └── assets/                # Promotional artwork & real Direct2D screenshots
├── src/
│   ├── main.cpp               # Entry point, Per-Monitor V2 DPI, --preview mode
│   ├── app_controller.*       # Controller, multi-monitor sync, tray & fullscreen guard
│   ├── taskbar_tracker.*      # Display enumeration & taskbar rect/theme tracking
│   ├── weather_window.*       # Taskbar-docked weather widget window
│   ├── weather_popup.*        # Direct2D hover forecast popup & animations
│   ├── weather_renderer.*     # Vector weather icons & Direct2D/DirectWrite helpers
│   ├── settings_dialog.*      # 4-tab native Direct2D settings window
│   ├── weather_service.*      # MSN / Open-Meteo / QWeather API clients & parsers
│   ├── weather_types.*        # Data models, icon mapping, formatting helpers
│   ├── http_client.*          # Lightweight WinHTTP wrapper
│   ├── json_lite.h            # Zero-dependency JSON parser
│   ├── config.*               # INI persistence, portable mode & auto-start
│   ├── tray_icon.*            # System tray icon & context menu
│   ├── ui_common.*            # Shared UI utilities
│   ├── app.manifest           # DPI awareness & visual styles manifest
│   └── app.rc                 # Resource script (strictly ASCII)
└── tests/
    └── unit_tests.cpp         # Unit tests (parsers, config, multi-monitor rules)
```

---

## 🤝 Contributing

Issues and Pull Requests are welcome! Please check [CONTRIBUTING.md](CONTRIBUTING.md) and ensure `.\build\TaskbarWeatherTests.exe` passes before opening a PR.

## 🔒 Privacy

TaskbarWeather collects **no telemetry**. It only contacts your chosen weather provider (and optional IP geolocation service). Any QWeather API key is stored solely in your local `config.ini`.

## 📄 License

Released under the [MIT License](LICENSE).

---

<div align="center">
  <sub>Anime promotional poster and concept illustrations generated with <strong>Nano Banana</strong>. UI popup and settings screenshots are real renders from <code>TaskbarWeather --preview</code>.</sub>
  <br />
  <sub>If you enjoy TaskbarWeather, consider giving it a ⭐ Star!</sub>
</div>
