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
    "${PS2UI_RECOMP_UI}/common/backends/imgui/runtime_ui_imgui.cpp")
target_include_directories(ps2ui_vendor PUBLIC
    "${PS2UI_IMGUI}" "${PS2UI_IMGUI}/backends" "${PS2UI_RECOMP_UI}"
    PRIVATE "${PS2UI_RECOMP_UI}/common" "${PS2_WGPU_DIR}/include")
target_compile_definitions(ps2ui_vendor PUBLIC IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
set_target_properties(ps2ui_vendor PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON CXX_STANDARD 17)
target_link_libraries(ps2ui_vendor PUBLIC SDL2::SDL2)

add_library(ps2ui STATIC src/ps2ui.cpp src/recomp_adapter.cpp)
target_include_directories(ps2ui PUBLIC include PRIVATE "${PS2_WGPU_DIR}/include")
target_compile_options(ps2ui PRIVATE -Wall -Wextra)
target_link_libraries(ps2ui PUBLIC ps2runtime SDL2::SDL2 PRIVATE ps2ui_vendor)
