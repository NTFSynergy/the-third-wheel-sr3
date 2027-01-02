cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
# Shown in the menu header and the log. Empty for a release.
set(MOD_STAGE " test 51")
project(TheThirdWheel VERSION 0.14.0 LANGUAGES CXX C RC)

include(FetchContent)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4)
FetchContent_MakeAvailable(minhook)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.8)
FetchContent_MakeAvailable(imgui)

configure_file(src/version.rc.in version.rc @ONLY)

add_library(TheThirdWheel SHARED
    ${CMAKE_CURRENT_BINARY_DIR}/version.rc
    src/main.cpp
    src/armory.cpp
    src/overlay.cpp
    src/bridge.cpp
    src/cheats.cpp
    src/city.cpp
    src/crime_hook.cpp
    src/collisions.cpp
    src/game_art.cpp
    src/input.cpp
    src/people_names.cpp
    src/keys.cpp
    src/menu.cpp
    src/packfile.cpp
    src/pad.cpp
    src/protect.cpp
    src/save_guard.cpp
    src/settings.cpp
    src/showroom.cpp
    src/homies.cpp
    src/people_test.cpp
    src/avatar.cpp
    src/body.cpp
    src/stall.cpp
    src/suits.cpp
    src/voice.cpp
    src/teleport.cpp
    src/upgrades.cpp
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
# The menu never opens links, so ImGui does not need its code for that.
target_compile_definitions(TheThirdWheel PRIVATE IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
    MOD_VERSION="${PROJECT_VERSION}${MOD_STAGE}"
    MOD_STAGE="${MOD_STAGE}")
set_target_properties(TheThirdWheel PROPERTIES SUFFIX ".asi")
