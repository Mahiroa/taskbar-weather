cmake_minimum_required(VERSION 3.20)
project(TaskbarWeather LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /W4 /EHsc /permissive-)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
endif()

add_library(taskbar_weather_core STATIC
    src/weather_types.cpp
    src/config.cpp
    src/http_client.cpp
    src/weather_service.cpp
)
target_include_directories(taskbar_weather_core PUBLIC src)
target_link_libraries(taskbar_weather_core PUBLIC
    winhttp
    shlwapi
    advapi32
    shell32
    user32
)

add_executable(TaskbarWeather WIN32
    src/main.cpp
    src/app_controller.cpp
    src/taskbar_tracker.cpp
    src/ui_common.cpp
    src/weather_renderer.cpp
    src/weather_popup.cpp
    src/weather_window.cpp
    src/tray_icon.cpp
    src/settings_dialog.cpp
    src/app.rc
)
target_link_libraries(TaskbarWeather PRIVATE
    taskbar_weather_core
    d2d1
    dwrite
    dwmapi
    shcore
    comctl32
    uxtheme
    gdi32
    ole32
    windowscodecs
)
if(MSVC)
    target_link_options(TaskbarWeather PRIVATE /MANIFEST:NO)
endif()

add_executable(TaskbarWeatherTests
    tests/unit_tests.cpp
    src/taskbar_tracker.cpp
)
target_link_libraries(TaskbarWeatherTests PRIVATE
    taskbar_weather_core
    dwmapi
    shcore
    gdi32
)
