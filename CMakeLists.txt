cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
# Shown in the menu header and the log. Empty for a release.
set(MOD_STAGE " test 1")
project(TheThirdWheel VERSION 0.12.0 LANGUAGES CXX C)

include(FetchContent)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4)
FetchContent_MakeAvailable(minhook)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.8)
FetchContent_MakeAvailable(imgui)

add_library(TheThirdWheel SHARED
    src/main.cpp
    src/overlay.cpp
    src/bridge.cpp
    src/cheats.cpp
    src/crime_hook.cpp
    src/game_art.cpp
    src/input.cpp
    src/menu.cpp
    src/packfile.cpp
    src/pad.cpp
    src/protect.cpp
    src/settings.cpp
    src/teleport.cpp
    src/timers.cpp
    src/vehicles.cpp
    src/version_check.cpp
    src/weapons.cpp
    src/world.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(TheThirdWheel PRIVATE
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(TheThirdWheel PRIVATE minhook user32 d3d11 dxgi d3dcompiler dinput8 dxguid)
target_compile_definitions(TheThirdWheel PRIVATE MOD_VERSION="${PROJECT_VERSION}${MOD_STAGE}"
    MOD_STAGE="${MOD_STAGE}")
set_target_properties(TheThirdWheel PROPERTIES SUFFIX ".asi")
