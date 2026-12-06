find_package(imgui CONFIG REQUIRED)
find_package(unofficial-webview2 CONFIG REQUIRED)
find_package(wil CONFIG REQUIRED)
find_path(STB_INCLUDE_DIRS "stb_image_write.h" REQUIRED)

add_executable(GhostCore WIN32
    src/main.cpp
    src/capture/audio_loopback.cpp
    src/capture/clipboard_watch.cpp
    src/capture/dxgi_capture.cpp
    src/capture/region_overlay.cpp
    src/capture/whisper_engine.cpp
    src/core/agent_controller.cpp
    src/core/ai_worker.cpp
    src/core/desktop_bridge.cpp
    src/core/dpapi_vault.cpp
    src/core/logger.cpp
    src/core/overlay_window.cpp
    src/core/raw_hotkeys.cpp
    src/core/tray_icon.cpp
    src/input/armed_typer.cpp
    src/input/mouse_agent.cpp
    src/ui/dx11_renderer.cpp
    src/ui/hud_imgui.cpp
    src/ui/target_ring_overlay.cpp
    src/ui/webview_host.cpp
)

target_include_directories(GhostCore
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${STB_INCLUDE_DIRS}
)

target_compile_features(GhostCore PRIVATE cxx_std_20)

target_compile_definitions(GhostCore
    PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
)

target_link_libraries(GhostCore
    PRIVATE
        ghostcore::ai
        imgui::imgui
        unofficial::webview2::webview2
        WIL::WIL
        crypt32
        d2d1
        d3d11
        dwrite
        dxgi
        dwmapi
        shell32
        user32
        gdi32
        ole32
)

# Copy built Stitch web_ui/dist next to GhostCore.exe when present.
if(EXISTS "${CMAKE_SOURCE_DIR}/web_ui/dist")
    add_custom_command(TARGET GhostCore POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/web_ui/dist"
            "$<TARGET_FILE_DIR:GhostCore>/web_ui/dist"
        COMMENT "Copying web_ui/dist next to GhostCore.exe"
    )
endif()

if(GHOSTCORE_ENABLE_WHISPER)
    target_compile_definitions(GhostCore PRIVATE GHOSTCORE_ENABLE_WHISPER=1)
    target_link_libraries(GhostCore PRIVATE whisper)
endif()

if(MSVC)
    target_compile_options(GhostCore PRIVATE /W4 /permissive- /utf-8)
endif()
