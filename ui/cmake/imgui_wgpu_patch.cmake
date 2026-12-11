# Makes Dear ImGui's WebGPU backend (third_party/imgui, v1.91.9b) build against wgpu-native v29.
#
# wgpu-native v29 follows the newer webgpu.h that the backend handles only in its Dawn branch, so
# two places take that branch for wgpu-native as well. The submodule itself stays untouched: this
# script writes a patched copy into the build folder. Each change must match exactly once, so an
# ImGui update that already contains the fix (or moved the code) stops the configure step instead
# of building something half patched. Drop this file when ImGui covers wgpu-native v29 itself.
#
# In: PS2UI_IMGUI_WGPU_SRC (the backend's .cpp), PS2UI_IMGUI_WGPU_OUT (the patched copy).

file(READ "${PS2UI_IMGUI_WGPU_SRC}" text)
string(REPLACE "\r\n" "\n" text "${text}")

set(patch_old_1 [=[
#ifdef IMGUI_IMPL_WEBGPU_BACKEND_DAWN
// Dawn renamed WGPUProgrammableStageDescriptor to WGPUComputeState]=])
set(patch_new_1 [=[
// ps2-web-recomp patch 1: wgpu-native v29 follows the same webgpu.h as Dawn here (WGPUComputeState)
#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN) || defined(IMGUI_IMPL_WEBGPU_BACKEND_WGPU)
// Dawn renamed WGPUProgrammableStageDescriptor to WGPUComputeState]=])

set(patch_old_2 [=[
    WGPUVertexAttribute attribute_desc[] =
    {
#ifdef IMGUI_IMPL_WEBGPU_BACKEND_DAWN]=])
set(patch_new_2 [=[
    WGPUVertexAttribute attribute_desc[] =
    {
// ps2-web-recomp patch 2: WGPUVertexAttribute starts with nextInChain in wgpu-native v29 as in Dawn
#if defined(IMGUI_IMPL_WEBGPU_BACKEND_DAWN) || defined(IMGUI_IMPL_WEBGPU_BACKEND_WGPU)]=])

foreach(n 1 2)
    string(FIND "${text}" "${patch_old_${n}}" first)
    string(FIND "${text}" "${patch_old_${n}}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "imgui_wgpu_patch.cmake: change ${n} does not match ${PS2UI_IMGUI_WGPU_SRC} exactly once; check the ImGui version")
    endif()
    string(REPLACE "${patch_old_${n}}" "${patch_new_${n}}" text "${text}")
endforeach()

# rewrite only on change, so the object is not rebuilt at every configure
set(old "")
if(EXISTS "${PS2UI_IMGUI_WGPU_OUT}")
    file(READ "${PS2UI_IMGUI_WGPU_OUT}" old)
endif()
if(NOT old STREQUAL text)
    file(WRITE "${PS2UI_IMGUI_WGPU_OUT}" "${text}")
endif()
