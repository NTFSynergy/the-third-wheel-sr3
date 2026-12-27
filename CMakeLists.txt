cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
project(TheThirdWheel VERSION 0.9.0 LANGUAGES CXX C)

include(FetchContent)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4)
FetchContent_MakeAvailable(minhook)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.8)
FetchContent_MakeAvailable(imgui)

# Optional pictures: assets/logo.png, mark_st.png and mark_fleur.png are packed into
# a header, so they end up inside the .asi. They are not part of this repository.
set(MENU_ART "#pragma once\n")
foreach(name logo mark_st mark_fleur)
    set(file ${CMAKE_CURRENT_SOURCE_DIR}/assets/${name}.png)
    set(bytes "00") # one byte = no picture
    if(EXISTS ${file})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
        file(READ ${file} bytes HEX)
    endif()
    string(REGEX REPLACE "(................................)" "\\1\n" bytes "${bytes}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
    string(TOUPPER ${name} upper)
    string(APPEND MENU_ART "static const unsigned char ART_${upper}[] = {\n${bytes}\n};\n")
endforeach()
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/menu_art.h CONTENT "${MENU_ART}")

add_library(TheThirdWheel SHARED
    src/main.cpp
    src/overlay.cpp
    src/bridge.cpp
    src/cheats.cpp
    src/crime_hook.cpp
    src/input.cpp
    src/logo.cpp
    src/menu.cpp
    src/pad.cpp
    src/settings.cpp
    src/vehicles.cpp
    src/version_check.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(TheThirdWheel PRIVATE
    ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends
    ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(TheThirdWheel PRIVATE minhook user32 d3d11 dxgi d3dcompiler dinput8 dxguid
    ole32 windowscodecs)
target_compile_definitions(TheThirdWheel PRIVATE MOD_VERSION="${PROJECT_VERSION}")
set_target_properties(TheThirdWheel PROPERTIES SUFFIX ".asi")
