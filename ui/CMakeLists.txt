# ps2ui: optional native UI for the SDL2 window host (option PS2_UI in the top-level CMakeLists).
# Dear ImGui and recomp-ui's renderer-independent runtime menu, drawn with the renderer's own
# WebGPU device. No OpenGL. The web and headless builds never reach this file.

enable_language(C)

set(PS2UI_RECOMP_UI "${CMAKE_SOURCE_DIR}/third_party/recomp-ui/src")
set(PS2UI_IMGUI "${CMAKE_SOURCE_DIR}/third_party/imgui")
if(NOT EXISTS "${PS2UI_IMGUI}/imgui.cpp")
    message(FATAL_ERROR "PS2_UI needs Dear ImGui in third_party/imgui: git submodule update --init third_party/imgui")
endif()

# ImGui's WebGPU backend with the two changes wgpu-native v29 needs (cmake/imgui_wgpu_patch.cmake)
set(PS2UI_IMGUI_WGPU_SRC "${PS2UI_IMGUI}/backends/imgui_impl_wgpu.cpp")
set(PS2UI_IMGUI_WGPU_OUT "${CMAKE_CURRENT_BINARY_DIR}/imgui_impl_wgpu_patched.cpp")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/imgui_wgpu_patch.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PS2UI_IMGUI_WGPU_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/imgui_wgpu_patch.cmake")

# vendored code builds as it comes, without the project's warnings
add_library(ps2ui_vendor STATIC
    "${PS2UI_IMGUI}/imgui.cpp"
    "${PS2UI_IMGUI}/imgui_draw.cpp"
    "${PS2UI_IMGUI}/imgui_tables.cpp"
    "${PS2UI_IMGUI}/imgui_widgets.cpp"
    "${PS2UI_IMGUI}/backends/imgui_impl_sdl2.cpp"
    "${PS2UI_IMGUI_WGPU_OUT}"
    "${PS2UI_RECOMP_UI}/common/recomp_runtime_ui.c"
    "${PS2UI_RECOMP_UI}/common/recomp_runtime_settings.c"
    "${PS2UI_RECOMP_UI}/common/launcher_theme_overrides.c"
    "${PS2UI_RECOMP_UI}/common/backends/imgui/runtime_ui_imgui.cpp"
    # stb_image (public domain / MIT), PNG only: the menus' theme pictures
    src/stb_image_impl.c)
target_include_directories(ps2ui_vendor PUBLIC
    "${PS2UI_IMGUI}" "${PS2UI_IMGUI}/backends" "${PS2UI_RECOMP_UI}" "${CMAKE_SOURCE_DIR}/third_party/stb"
    PRIVATE "${PS2UI_RECOMP_UI}/common" "${PS2_WGPU_DIR}/include")
target_compile_definitions(ps2ui_vendor PUBLIC IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
set_target_properties(ps2ui_vendor PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON CXX_STANDARD 17)
target_link_libraries(ps2ui_vendor PUBLIC SDL2::SDL2)

# the menus' font, Inter (SIL OFL 1.1), built into the program
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake")
set(PS2UI_FONTS_OUT "${CMAKE_CURRENT_BINARY_DIR}/inter_fonts.cpp")
ps2ui_embed_fonts("${PS2UI_FONTS_OUT}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake")

add_library(ps2ui STATIC src/ps2ui.cpp src/recomp_adapter.cpp src/recomp_view.cpp src/file_dialog.cpp src/file_browser.cpp src/theme_file.cpp
    "${PS2UI_FONTS_OUT}")
# recomp_view.cpp draws recomp-ui's menu model itself, through the model's internal header
target_include_directories(ps2ui PUBLIC include PRIVATE "${PS2_WGPU_DIR}/include" "${PS2UI_RECOMP_UI}/common")
target_compile_options(ps2ui PRIVATE -Wall -Wextra)
target_link_libraries(ps2ui PUBLIC ps2runtime SDL2::SDL2 PRIVATE ps2ui_vendor)
if(PS2_TEST_HOOKS)
    target_compile_definitions(ps2ui PRIVATE PS2_TEST_HOOKS)
endif()

# Native file dialog: Native File Dialog Extended (zlib), pinned submodule third_party/nfd.
# Windows: COM (no extra library). macOS: AppKit. Linux: the xdg-desktop-portal over D-Bus
# (libdbus-1), not GTK, to keep the dependency small. Without it the main menu still takes a typed
# path or a file dropped onto the window.
option(PS2_UI_NATIVE_DIALOG "Native file dialog in the main menu (Native File Dialog Extended)" ON)
set(PS2UI_NFD "${CMAKE_SOURCE_DIR}/third_party/nfd")
set(PS2UI_HAS_DIALOG OFF)
if(PS2_UI_NATIVE_DIALOG)
    if(NOT EXISTS "${PS2UI_NFD}/src/include/nfd.h")
        message(WARNING "PS2_UI_NATIVE_DIALOG needs third_party/nfd: git submodule update --init third_party/nfd; building without the file dialog")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(PS2UI_DBUS QUIET dbus-1)
        endif()
        if(PS2UI_DBUS_FOUND)
            set(NFD_PORTAL ON CACHE BOOL "" FORCE)
            # NFD's Wayland part only ties the dialog to its parent window and needs the nested
            # wayland-protocols submodule and wayland-scanner; the portal dialog works without it
            set(NFD_WAYLAND OFF CACHE BOOL "" FORCE)
            set(PS2UI_HAS_DIALOG ON)
        else()
            message(WARNING "PS2_UI_NATIVE_DIALOG on Linux needs libdbus-1 (the xdg-desktop-portal); building without the file dialog")
        endif()
    else()
        set(PS2UI_HAS_DIALOG ON)
    endif()
endif()
if(PS2UI_HAS_DIALOG)
    set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF)
    add_subdirectory("${PS2UI_NFD}" "${CMAKE_CURRENT_BINARY_DIR}/nfd" EXCLUDE_FROM_ALL)
    target_link_libraries(ps2ui PRIVATE nfd)
    target_compile_definitions(ps2ui PRIVATE PS2UI_NATIVE_DIALOG)
    message(STATUS "ps2ui: native file dialog (Native File Dialog Extended)")
else()
    message(STATUS "ps2ui: no native file dialog")
endif()
