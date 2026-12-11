# ps2ui: optional native UI

`ps2ui` draws a user interface over the game's picture in the native SDL2 runner (`ps2run`).
It uses Dear ImGui and the renderer-independent in-game menu of
[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), and draws with the renderer's own
WebGPU device (wgpu-native). It needs no OpenGL and no thread of its own.

Status: **M1 prototype.** The panel and the menu prove that the parts work together. Settings in
the menu have no effect yet, and the game keeps running while they are open.

## Building

The UI is off by default. Turn it on with `-DPS2_UI=ON`. It needs the SDL2 window host,
wgpu-native, a C compiler for recomp-ui's C files and the ImGui submodule
(`git submodule update --init third_party/imgui`):

```powershell
cmake -S . -B build/native-<name>-ui -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_CXX_COMPILER=<llvm>/bin/clang++.exe -DCMAKE_C_COMPILER=<llvm>/bin/clang.exe `
  -DCMAKE_RC_COMPILER=<llvm>/bin/llvm-rc.exe -DCMAKE_PREFIX_PATH=<vcpkg>/installed/x64-windows `
  -DPS2_GENERATED=<checkout>/generated/<name> -DPS2_UI=ON
ninja -C build/native-<name>-ui ps2run
```

The web build (`ps2web`) and a runner without SDL2 never include the UI, whatever `PS2_UI` says.

## Running

| Key or variable | Effect |
|---|---|
| F1 | show or hide the prototype panel |
| F2 | open or close the recomp-ui menu (arrows, Enter, Esc; D-pad, A, B on a controller) |
| `PS2_UI=0` | start a UI build without its UI |
| `PS2_UI_SHOW=1` | show the panel from the first frame |
| `PS2_UI_TRACE=1` | print the input events the UI sees and what reaches the emulated pads |
| `PS2_GPU_VALIDATION=1` | turn on the GPU backend's validation (D3D12 debug layer; Vulkan validation layers if installed) and print what wgpu reports |

While the UI takes the keyboard (the menu is open, a text field is active) or the controllers
(the menu is open), the game sees them released. A key or button the UI took stays away from the
game until it is released.

## Layout

| Path | Role |
|---|---|
| `include/ps2ui/ps2ui.hpp` | what the host calls: `init`, `shutdown`, `handle_event`, `captures_keyboard`, `captures_pads` |
| `src/ps2ui.cpp` | ImGui context, SDL2 and WebGPU backends, the overlay drawn in the present pass |
| `src/recomp_adapter.cpp` | the only file that calls recomp-ui |
| `cmake/imgui_wgpu_patch.cmake` | the two changes ImGui's WebGPU backend needs for wgpu-native v29, applied to a copy in the build folder |
| `../third_party/recomp-ui/` | pinned partial copy of recomp-ui, see its `VENDORED.md` |
| `../third_party/imgui/` | Dear ImGui as a git submodule, pinned to `v1.91.9b` |

The runtime knows nothing of the UI. It offers two neutral hooks in `ps2/system.hpp`:
`gpu_handles()` hands out the WebGPU instance, adapter, device, queue and surface format, and
`set_present_overlay()` registers a function that draws inside the render pass that presents a
frame, after the game's picture.

Nothing in `ps2ui` is specific to one game.
