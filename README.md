<div align="center">

<img src="docs/assets/hero-poster.jpg" alt="TaskbarWeather 二次元宣传海报" width="100%" />

# TaskbarWeather

**轻量、原生、高颜值的 Windows 11 多显示器任务栏天气组件**  
**专为替换 Windows 原生高开销、卡顿的小组件天气功能而生**

基于 **C++20 + Win32 + Direct2D / DirectWrite + WinHTTP** 原生开发  
静态链接 CRT · 单文件绿色运行 · 告别 WebView2 / Widgets.exe 卡顿与百兆级内存占用

<p>
  <img src="https://img.shields.io/badge/Platform-Windows%2011%20%7C%2010-0078D4?style=flat-square&logo=windows&logoColor=white" alt="Windows 11 | 10" />
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/UI-Direct2D%20%2F%20DirectWrite-38BDF8?style=flat-square" alt="Direct2D / DirectWrite" />
  <img src="https://img.shields.io/badge/Runtime-Zero%20Dependencies-10B981?style=flat-square" alt="Zero Dependencies" />
  <img src="https://img.shields.io/badge/Version-v2.0-F59E0B?style=flat-square" alt="v2.0" />
  <img src="https://img.shields.io/badge/License-MIT-6366F1?style=flat-square" alt="MIT License" />
</p>

<p>
  <strong>简体中文</strong> · <a href="README_EN.md">English</a>
</p>

<p>
  <a href="#-开发初衷替换-windows-原生小组件天气">开发初衷</a> ·
  <a href="#-核心亮点">核心亮点</a> ·
  <a href="#-实机界面预览">实机预览</a> ·
  <a href="#-多数据源对比">数据源</a> ·
  <a href="#-快速构建与运行">快速构建</a> ·
  <a href="#-配置与便携模式">配置说明</a> ·
  <a href="#-项目结构">项目结构</a> ·
  <a href="#-参与贡献">参与贡献</a>
</p>

</div>

---

## ✨ 开发初衷：替换 Windows 原生小组件天气

Windows 11 自带的任务栏天气依赖 **Widgets（小组件）+ WebView2** 网页内核：

- 🐘 **资源开销高**：后台常驻进程动辄占用上百 MB 内存，持续拖慢低配与多屏设备。
- 🐢 **响应卡顿迟缓**：悬停展开往往白屏转圈、掉帧严重，还夹杂大量不想看的新闻资讯流。
- 🖥️ **多屏体验糟糕**：难以自由指定只在副屏显示，在负坐标副屏与混合 DPI 环境下体验割裂。

因此诞生了 **TaskbarWeather**：**纯粹为了替换 Windows 原生高开销、卡顿的小组件天气功能**，让你关掉系统小组件后，依然拥有丝滑、干净、几乎零开销且真正懂多显示器的任务栏天气体验——纯 **C++20 + Direct2D** 原生打造，没有 WebView2、没有资讯流广告、只有即悬即开的天气。

<div align="center">
  <img src="docs/assets/promo-themes.jpg" alt="日夜双主题与悬停天气详情弹窗实机合成海报" width="100%" />
  <sub><em>昼夜双主题实机弹窗展示 · 24 小时平滑温度曲线 · 7 日温差范围条 · 自动适配 Windows 11 浅色 / 深色系统外观</em></sub>
</div>

---

## 🌟 核心亮点

| 特性 | 说明 |
| :--- | :--- |
| **🪶 极致轻量原生** | 静态链接 CRT，单文件绿色运行；常驻内存仅数 MB，空闲 CPU **0.0%**，仅在数据刷新、悬停交互或屏幕状态变化时重绘。 |
| **🎨 Direct2D 精致弹窗** | 鼠标悬停任务栏组件即刻弹出高 DPI 自定义详情卡片，包含 **24 小时温度曲线 + 降水概率柱**、湿度 / 风向风速 / 紫外线 / 气压、**7 日温差范围条**及日出日落时间，支持丝滑淡入淡出与可中断回弹动画。 |
| **🖥️ 多显示器自由掌控** | 自动识别所有显示器（型号、分辨率、独立 DPI、主/副屏）与 `Shell_TrayWnd` / `Shell_SecondaryTrayWnd`。默认 **仅在副屏显示**（单屏自动回退主屏），也可切换仅主屏、全部或自定义勾选 1~N 块显示器。 |
| **🔍 混搭 DPI 与负坐标** | 完整支持 **Per-Monitor V2 DPI** 缩放与副屏负坐标虚拟桌面，跨屏拖放与分辨率切换自动重定位。 |
| **🎮 独立全屏隐藏** | 自动检测每块显示器的全屏应用，仅隐藏被全屏游戏/视频覆盖的那块屏幕上的组件，不影响其他副屏。 |
| **🌦️ 多源实时天气** | 默认内置 **MSN 天气**（微软实况，免 Key 即用），同时支持 **Open-Meteo**（免 Key 开源气象模型）与 **和风天气 QWeather**（专属 Host + Key）；多屏共享单次后台请求，节省流量。 |
| **🔗 网页直达与快捷交互** | 左键点击组件在默认浏览器直达天气详情页（默认 **MSN 天气中文页**，可选 **Windy**、**和风 fxLink** 或自定义 `{lat}` / `{lon}` / `{city}` URL 模板）。 |
| **💾 便携模式与自启** | 支持托盘图标开关、开机自启，默认配置位于 `%APPDATA%\TaskbarWeather\config.ini`；同目录创建空文件 `portable.mode` 即可切换便携模式。 |

<div align="center">
  <img src="docs/assets/promo-multimonitor.jpg" alt="多显示器与轻量原生桌面体验概念图" width="100%" />
  <sub><em>原生贴合多显示器任务栏布局 · 默认避让主屏监控组件 · 轻量如羽</em></sub>
</div>

---

## 📸 实机界面预览

以下均为 `TaskbarWeather.exe --preview` 直接由 **Direct2D 离屏渲染**导出的真实高 DPI 界面截图。

### 悬停天气详情弹窗（深色 / 浅色）

<table>
  <tr>
    <th align="center">深色主题（Dark）</th>
    <th align="center">浅色主题（Light）</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/popup_dark.png" alt="深色天气详情弹窗" width="360" /></td>
    <td align="center"><img src="docs/assets/screenshots/popup_light.png" alt="浅色天气详情弹窗" width="360" /></td>
  </tr>
</table>

### 原生 Direct2D 设置窗口

<table>
  <tr>
    <th align="center">显示与外观（深色）</th>
    <th align="center">显示与外观（浅色）</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/settings_tab0_dark.png" alt="设置 - 显示与外观（深色）" width="440" /></td>
    <td align="center"><img src="docs/assets/screenshots/settings_tab0_light.png" alt="设置 - 显示与外观（浅色）" width="440" /></td>
  </tr>
  <tr>
    <th align="center">城市与多数据源</th>
    <th align="center">刷新频率与点击跳转</th>
  </tr>
  <tr>
    <td align="center"><img src="docs/assets/screenshots/settings_tab1_dark.png" alt="设置 - 城市与数据源" width="440" /></td>
    <td align="center"><img src="docs/assets/screenshots/settings_tab2_dark.png" alt="设置 - 刷新与交互" width="440" /></td>
  </tr>
</table>

<div align="center">
  <img src="docs/assets/promo-weather-states.jpg" alt="晴朗、多云、细雨、晴夜四态天气二次元海报" width="100%" />
  <sub><em>晴朗 · 多云 · 细雨 · 晴夜 — 原生矢量天气图标与昼夜状态自动切换</em></sub>
</div>

---

## 🌤️ 多数据源对比

TaskbarWeather 支持在设置窗口的「城市与数据源」页面一键切换天气源：

| 数据源 | 默认 | 需要 Key | 特色与数据范围 |
| :--- | :---: | :---: | :--- |
| **MSN 天气** | ✅ 推荐 | 否 | 微软天气实况接口，支持体感温度、湿度、风速风向、气压、紫外线、日出日落、24 小时与多日预报。 |
| **Open-Meteo** | 可选 | 否 | 开源气象模型聚合，免注册即用，搭配 IP 自动定位与中文城市搜索。 |
| **和风天气 (QWeather)** | 可选 | 是 | 需填写专属 API Host 与 Key，支持 `fxLink` 直达和风天气详情页。 |

> 无论你启用了多少块显示器，后台定时刷新始终只发起 **一次** 网络请求，并广播渲染到所有目标任务栏组件。

---

## 🛠️ 快速构建与运行

### 环境要求

- **操作系统**：Windows 11（推荐）或 Windows 10
- **编译环境**：Visual Studio 2022 / 2026（勾选「使用 C++ 的桌面开发」与 Windows SDK）
- **构建工具**：CMake 3.20+、Ninja

### 编译命令

```powershell
# 配置并编译 Release 单文件版本（路径以 VS 2026 Community 为例）
cmd /c "call `"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build"
```

### 运行单元测试

```powershell
.\build\TaskbarWeatherTests.exe
```

### 启动程序

```powershell
.\build\TaskbarWeather.exe
```

### 导出 UI 预览截图（开发者模式）

```powershell
New-Item -ItemType Directory -Force -Path preview_out | Out-Null
.\build\TaskbarWeather.exe --preview preview_out
```

---

## ⚙️ 配置与便携模式

- **默认配置路径**：`%APPDATA%\TaskbarWeather\config.ini`
- **便携模式**：在 `TaskbarWeather.exe` 同级目录创建一个名为 `portable.mode` 的空文件，程序会自动将配置读写切换到同目录的 `config.ini`。
- **可自定义项**：
  - 界面主题：`深色` / `浅色` / `跟随系统`
  - 任务栏样式：`柔和圆角卡片`（默认） / `纯透明（悬停高亮）`
  - 左侧偏移量、多显示器策略（仅副屏 / 仅主屏 / 全部 / 自定义）
  - 定位方式（自动 IP / 手动搜索城市或输入经纬度）
  - 刷新周期（5 / 10 / 15 / 30 / 60 / 120 分钟）、温度单位（°C / °F）
  - 左键点击跳转网页模板、托盘图标开关、开机自启

---

## 📁 项目结构

```text
taskbar-weather/
├── CMakeLists.txt             # CMake 构建脚本（静态 CRT + 零外部运行时依赖）
├── LICENSE                    # MIT 开源协议
├── CONTRIBUTING.md            # 贡献指南
├── README.md                  # 中文说明文档
├── README_EN.md               # 英文说明文档
├── docs/
│   └── assets/                # 宣传海报与 Direct2D 实机 UI 截图
├── src/
│   ├── main.cpp               # 程序入口、Per-Monitor V2 DPI 初始化与 --preview 模式
│   ├── app_controller.*       # 主控制器、多屏同步、托盘与全屏隐藏调度
│   ├── taskbar_tracker.*      # 多显示器枚举与任务栏位置/主题追踪
│   ├── weather_window.*       # 任务栏贴合组件窗口
│   ├── weather_popup.*        # Direct2D 悬停详情弹窗与平滑动画
│   ├── weather_renderer.*     # 矢量天气图标与 Direct2D/DirectWrite 绘制封装
│   ├── settings_dialog.*      # 四分页 Direct2D 原生设置窗口
│   ├── weather_service.*      # MSN / Open-Meteo / 和风天气请求与解析
│   ├── weather_types.*        # 天气数据结构、图标映射与格式化工具
│   ├── http_client.*          # 基于 WinHTTP 的轻量 HTTP 客户端
│   ├── json_lite.h            # 零依赖轻量 JSON 解析器
│   ├── config.*               # INI 配置读写、便携模式与开机自启
│   ├── tray_icon.*            # 系统托盘图标与右键菜单
│   ├── ui_common.*            # 公共 UI 辅助函数
│   ├── app.manifest           # DPI 感知与现代控件清单
│   └── app.rc                 # 资源文件（保持纯 ASCII）
└── tests/
    └── unit_tests.cpp         # 单元测试（覆盖解析、配置、多屏策略等）
```

---

## 🤝 参与贡献

欢迎提交 Issue 或 Pull Request！在发起 PR 前，请先阅读 [CONTRIBUTING.md](CONTRIBUTING.md) 并确认 `.\build\TaskbarWeatherTests.exe` 全部通过。

## 🔒 隐私说明

- 除向你选择的天气源（及可选的 IP 定位服务）发起必要的 HTTPS 请求外，TaskbarWeather **不收集、不上传任何遥测或个人数据**。
- 如果配置了和风天气 API Key，它仅保存在你本机的 `config.ini` 中。

## 📄 开源协议

本项目基于 [MIT License](LICENSE) 开源。

---

<div align="center">
  <sub>本 README 中的二次元风格宣传海报与概念插画由 <strong>Nano Banana</strong> 生成，界面弹窗与设置窗口截图均由 <code>TaskbarWeather --preview</code> 实机渲染导出。</sub>
  <br />
  <sub>如果你喜欢这个项目，欢迎点一个 ⭐ Star 支持一下！</sub>
</div>
