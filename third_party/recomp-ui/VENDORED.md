# recomp-ui (partial copy)

| | |
|---|---|
| Source | https://github.com/RetroPortingToolKit/recomp-ui (master) |
| Commit | `0e41fc28e67185e6f64613ae037d09b76c1f7ac4` (2026-12-09) |
| License | MIT, see `LICENSE` |
| Copied | 2026-12-11 |
| Changes | none: every file is byte for byte the upstream file at that commit |

recomp-ui's C API carries no version of its own and changes between commits. ps2-web-recomp
therefore pins one commit and calls recomp-ui only from `ui/src/recomp_adapter.cpp`.

## What is copied and why

Only the parts that draw without OpenGL: the renderer-independent runtime menu and its theme.
The launcher (OpenGL 3.3 / GLES2), recomp-ui's bundled copy of Dear ImGui and its OpenGL backend,
fonts, images, sounds and the other consoles' profiles are left out.

| File | Role |
|---|---|
| `LICENSE` | recomp-ui license |
| `src/recomp_runtime_ui.h` | runtime menu C API |
| `src/common/recomp_runtime_ui.c`, `recomp_runtime_ui_internal.h` | runtime menu model |
| `src/common/recomp_runtime_settings.c` | standard settings catalogue (`recomp_runtime_ui_create_standard`) |
| `src/common/backends/imgui/runtime_ui_imgui.cpp` | draws the menu into a host-owned ImGui frame |
| `src/common/launcher_theme.h`, `launcher_theme_overrides.c/.h` | theme colours, including the `ps2` theme |
| `src/consoles/gamecube/gamecube_theme.h` | included by `launcher_theme.h` |
Dear ImGui comes from the submodule `../imgui`, pinned to the official tag `v1.91.9b`
(`f5befd2d29e66809cd1110a152e375a7f1981f06`), the version recomp-ui bundles at this commit.
recomp-ui's bundle differs from the tag only in `imconfig.h` (`IMGUI_USE_WCHAR32`, for emoji in
its lobby screens); the runtime menu does not need it, so the upstream `imconfig.h` is used.
ImGui's WebGPU backend needs two small changes for wgpu-native v29. They live in
`ui/cmake/imgui_wgpu_patch.cmake`, which writes a patched copy into the build folder; the
submodule stays untouched.

## Updating

1. Pick a new commit and compare `src/recomp_runtime_ui.h` with the copy here.
2. Copy the files in the table again, unchanged.
3. Adapt `ui/src/recomp_adapter.cpp` and nothing else; update the commit above and in
   `ui/src/recomp_adapter.cpp` (`pinned_commit`).
4. If recomp-ui moves to a newer Dear ImGui, move the `../imgui` submodule to the same tag and
   check `ui/cmake/imgui_wgpu_patch.cmake` (it stops the configure step if a change no longer fits).
