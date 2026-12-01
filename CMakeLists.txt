cmake_minimum_required(VERSION 3.21)

project(DesktopSecretary VERSION 0.3.6 LANGUAGES CXX RC)

add_executable(desktop-secretary WIN32
    src/main.cpp
    src/app.cpp
    src/core/desktop.cpp
    src/core/state.cpp
    src/core/strings.cpp
    src/core/app_paths.cpp
    src/core/worker.cpp
    src/ui/group_window.cpp
    src/ui/drop_target.cpp
    src/ui/drag_source.cpp
    src/ui/settings_dialog.cpp
    src/update/updater.cpp
    resources/app.rc
)

target_compile_features(desktop-secretary PRIVATE cxx_std_20)
target_include_directories(desktop-secretary PRIVATE src)
target_compile_definitions(desktop-secretary PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)
target_compile_options(desktop-secretary PRIVATE /W4 /permissive- /utf-8)
target_link_options(desktop-secretary PRIVATE /MANIFEST:NO)
target_link_libraries(desktop-secretary PRIVATE
    user32
    gdi32
    shell32
    shlwapi
    ole32
    comctl32
    d2d1
    dwrite
    windowscodecs
    uuid
    winhttp
)

set_target_properties(desktop-secretary PROPERTIES
    OUTPUT_NAME "DesktopSecretary"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
