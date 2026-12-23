# 参与贡献 / Contributing

感谢你对 **TaskbarWeather** 的关注！欢迎通过 Issue、Feature Request 或 Pull Request 参与改进。

## 开发环境

- **操作系统**：Windows 10 / Windows 11（推荐 Windows 11）
- **编译器**：Visual Studio 2022 / 2026（含「使用 C++ 的桌面开发」工作负载与 Windows SDK）
- **构建工具**：CMake 3.20+、Ninja

## 构建与测试

```powershell
# 配置并构建 Release 版本（示例路径对应 VS 2026 Community）
cmd /c "call `"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build"

# 运行单元测试
.\build\TaskbarWeatherTests.exe
```

## UI 离屏预览

开发或调整 Direct2D 弹窗与设置界面时，可以使用内置的 `--preview` 参数离屏导出高 DPI 截图（无需替换当前正在运行的实例）：

```powershell
New-Item -ItemType Directory -Force -Path preview_out | Out-Null
.\build\TaskbarWeather.exe --preview preview_out
```

> **提示**：提交截图到文档前，请确保不要包含个人路径（如 `settings_tab3_dark.png` 中显示的本机用户名配置路径）。

## 代码规范

- 使用 **C++20** 标准，启用 `/utf-8 /W4 /EHsc /permissive-`，请保持零警告。
- 保持静态 CRT（`MultiThreaded`）与零第三方运行时依赖。
- `src/app.rc` 必须保持纯 ASCII，以避免 `rc.exe` 代码页问题。
- 核心逻辑（解析、配置、HTTP、天气服务）放在 `taskbar_weather_core` 静态库中，并尽量在 `tests/unit_tests.cpp` 中补充单元测试。
- 不要提交构建产物、本地配置（`config.ini` / `portable.mode`）或任何 API Key。

## 提交 PR

1. Fork 本仓库并从 `main` 创建功能分支。
2. 完成修改后运行 `.\build\TaskbarWeatherTests.exe` 确保全部测试通过。
3. 使用清晰的提交信息（如 `feat: ...`、`fix: ...`、`docs: ...`）发起 Pull Request。

---

Thank you for contributing to **TaskbarWeather**!

- Build with **C++20**, **CMake 3.20+**, **Ninja**, and **MSVC** (Visual Studio 2022/2026 with Windows SDK).
- Keep `/utf-8 /W4 /EHsc /permissive-` clean and maintain zero external runtime dependencies.
- Keep `src/app.rc` strictly ASCII.
- Add unit tests in `tests/unit_tests.cpp` for changes in `taskbar_weather_core` and verify `.\build\TaskbarWeatherTests.exe` passes before opening a PR.
- Never commit build outputs, local configs, API keys, or screenshots containing personal paths.
