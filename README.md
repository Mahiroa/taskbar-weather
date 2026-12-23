# TaskbarWeather（Windows 11 多显示器原生任务栏天气组件）

极轻量、高性能的 Windows 11 任务栏左下角天气组件，基于 **C++20 + Win32 + Direct2D/DirectWrite + WinHTTP** 原生开发，静态链接 CRT，单文件绿色运行，零 .NET / Electron / WebView2 依赖。

## 核心特性

- **极低开销**：常驻内存仅数 MB，空闲 CPU 0.0%，仅在天气更新、悬停或屏幕状态变化时重绘。
- **多显示器自由指定**：
  - 自动枚举所有显示器（硬件型号、分辨率、独立 DPI、主/副屏）及 `Shell_TrayWnd` / `Shell_SecondaryTrayWnd` 任务栏。
  - **默认仅在副显示器显示**（避让主显示器上 Argus 等第三方监控组件）；单屏环境自动回退显示在主屏。
  - 支持在设置中切换：**仅副屏 / 仅主屏 / 全部显示器 / 自定义勾选任意 1~N 块显示器**。
  - **单次请求、多屏广播**：无论显示在几块屏幕，后台天气请求始终只有一次。
  - **独立全屏隐藏**：仅隐藏当前存在全屏应用的显示器上的组件，不影响其他显示器。
  - 完整支持副屏负坐标虚拟桌面与不同 DPI 混搭缩放。
- **原生质感绘制**：
  - 提供 **柔和圆角卡片**（默认，贴合 Argus 浅色磨砂风格）与 **纯透明（悬停高亮）** 两种外观。
  - Direct2D 矢量天气图标 + DirectWrite 灰度抗锯齿字体，自动跟随 Win11 浅/深色任务栏主题。
  - 鼠标悬停显示完整天气 Tooltip（体感温度、今日高低温、湿度、风速、更新时间）。
- **可靠天气源与网页直达**：
  - 默认使用 **Open-Meteo API**（免 API Key，聚合全球/CMA 气象模型），支持 IP 自动定位与中文城市搜索。
  - 可选配置 **和风天气 (QWeather)** 专属 API Host + Key。
  - 左键点击组件直接打开默认浏览器访问天气预报网页（默认 **MSN 天气中文页**，可选 **Windy**、**和风 fxLink** 或自定义 URL 模板）。
- **轻量化设置与持久化**：
  - 原生 Win32 设置窗口，支持更新频率（5/10/15/30/60/120 分钟）、温度单位（°C/°F）、左侧偏移量、托盘图标开关、开机自启动。
  - 配置默认保存在 `%APPDATA%\TaskbarWeather\config.ini`；在 `.exe` 同目录创建空文件 `portable.mode` 可切换为便携模式。

## 构建方法

需要 Visual Studio 2022/2026（含 C++ 桌面开发工具与 Windows SDK）。

```powershell
cmd /c "call `"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build"
```

运行单元测试：

```powershell
.\build\TaskbarWeatherTests.exe
```

启动程序：

```powershell
.\build\TaskbarWeather.exe
```
