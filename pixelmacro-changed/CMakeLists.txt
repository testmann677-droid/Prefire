cmake_minimum_required(VERSION 3.21)
project(PixelMacro VERSION 2.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR "Dear ImGui sources are missing from third_party/imgui (expected v1.93.0).")
endif()

add_library(imgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_compile_definitions(imgui PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

set(PM_COMMON_SOURCES
    src/main.cpp
    src/GUI.cpp
    src/GUIPanels.cpp
    src/TutorialPanel.cpp
    src/TutorialImages.cpp
    src/I18n.cpp
    src/License.cpp
    src/ConfigManager.cpp
    src/ColorMatcher.cpp
    src/ScreenCapture.cpp
    src/DxgiSnapshot.cpp
    src/InputSimulator.cpp
    src/KeyUtils.cpp
    src/Controller.cpp
    src/ViGEmOut.cpp
    src/HotkeyManager.cpp
    src/MacroEngine.cpp
    src/ScanBoxOverlay.cpp
    src/ScreenColorPicker.cpp
    src/AutoPick.cpp
    src/Update.cpp
)

function(configure_pm_target target)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    target_link_libraries(${target} PRIVATE imgui d3d11 dxgi d3dcompiler dwmapi winmm user32 gdi32 gdiplus shell32 winhttp ole32 dinput8 dxguid)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 $<$<CONFIG:Release>:/O2>)
        target_link_options(${target} PRIVATE "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/assets/app.manifest")
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        target_link_options(${target} PRIVATE -municode -static -static-libgcc -static-libstdc++)
    endif()
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}"
    )
endfunction()

# Normal app: PixelMacro.exe with the PixelMacro icon and identity.
add_executable(PixelMacro WIN32
    ${PM_COMMON_SOURCES}
    src/Invis.cpp
    src/Selftest.cpp
    assets/app.rc
)
target_compile_definitions(PixelMacro PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00 WINVER=0x0A00
)
configure_pm_target(PixelMacro)
set_target_properties(PixelMacro PROPERTIES OUTPUT_NAME "PixelMacro")

# Secret build: Runtime Broker.exe, same code, no custom icon resource, hidden
# startup, and no PixelMacro name in the UI.
add_executable(RuntimeBroker WIN32
    ${PM_COMMON_SOURCES}
    assets/app_secret.rc
)
target_compile_definitions(RuntimeBroker PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0A00 WINVER=0x0A00
    PM_SECRET_BUILD=1
)
configure_pm_target(RuntimeBroker)
set_target_properties(RuntimeBroker PROPERTIES OUTPUT_NAME "Runtime Broker")
