# Native Windows build

This builds the recompiler and the native runner (`ps2run.exe`) on Windows x64
and turns a PS2 disc you own into a native Windows build. The browser build
is not covered here; it still runs through `scripts/port.sh` under a Unix shell.

## What you need

| Tool | Tested version | Notes |
|---|---|---|
| Windows 10/11 x64 | Windows 11 Pro 26300 | |
| LLVM clang (MSVC target) | 23.1.7 (`clang+llvm-23.1.7-x86_64-pc-windows-msvc`) | clang 17+ with `[[clang::musttail]]`; MSVC `cl.exe` and `clang-cl` are not supported |
| Visual Studio Build Tools (C++ workload) | VS 2026 18.12, MSVC 14.52 | supplies the C++ standard library, CRT and Windows SDK that clang links against |
| Windows SDK | 10.0.26100 | installed with the C++ workload |
| CMake | 4.4.2 | 3.20+ |
| Ninja | 1.13.2 | |
| Python | 3.11 | for the pipeline scripts |
| SDL2 | 2.32.10 (vcpkg `sdl2:x64-windows`) | window, audio, game controllers |
| wgpu-native | v29.0.1.1 (`wgpu-windows-x86_64-msvc-release.zip`) | fetched by `port.py` into `third_party/wgpu-native` |
| curl | Windows' own | fetches wgpu-native |
| A Vulkan or Direct3D 12 GPU driver | | wgpu picks Vulkan first |

Nothing has to be added to `PATH` for good. `scripts/port.py` looks the tools up
in this order:

- **C++ compiler:** `CXX`, then `tools/llvm-*/bin/clang++.exe` inside the
  checkout, then `%ProgramFiles%\LLVM\bin\clang++.exe`, then `clang++` on
  `PATH`. The LLVM release only has to be unpacked into `tools/` (that folder
  is ignored by git).
- **CMake:** `CMAKE`, then `%ProgramFiles%\CMake\bin\cmake.exe`, then `PATH`. An
  MSYS or devkitPro `cmake` earlier in `PATH` is skipped on purpose.
- **Ninja:** `NINJA`, then `PATH`.
- **SDL2:** `SDL2_DIR` when set, otherwise
  `%VCPKG_ROOT%\installed\x64-windows` or `%USERPROFILE%\vcpkg\installed\x64-windows`.

### Setting up the tools

1. Install Visual Studio (Community or Build Tools) with *Desktop development
   with C++*.
2. Download `clang+llvm-<version>-x86_64-pc-windows-msvc.tar.xz/.zst` from the
   LLVM GitHub releases and unpack it to `tools\llvm-<version>` in the checkout.
   The `.zst` archive needs `zstd -d --long=31` before `tar -x`; Windows' own
   `tar` refuses its window size.
3. Install CMake, Ninja and Python.
4. `vcpkg install sdl2:x64-windows`.

## Porting a disc

```powershell
python scripts\port.py <name> "D:\path\to\Game (USA).cue"
```

The image can be `.iso`, `.bin`, `.cue`, `.img`, `.zip` or `.7z`. It is only read.
The steps match `port.sh`:

1. `disc.py` writes `games\<name>\disc.iso`. An `.iso` is linked rather than copied
   where the file system allows it.
2. The boot program named in `SYSTEM.CNF` is extracted.
3. `eerecomp` translates it to C++ in `generated\<name>`.
4. Exploring rounds run the game headless and add the code the static pass
   missed. They also record the VU1 programs the game uploads.
5. `vurecomp` compiles those VU1 programs.
6. `build\native-<name>\ps2run.exe` is built. `SDL2.dll` and `wgpu_native.dll`
   are copied next to it.

The options are the same as `port.sh`: `--frames`, `--press`, `--rounds`,
`--no-explore`, `--quick`, `--pnach`, `--pnach-section` and `--state`.

## Building by hand

```powershell
$llvm = "$PWD\tools\llvm-23.1.7\bin" -replace '\\','/'
& "$env:ProgramFiles\CMake\bin\cmake.exe" -S . -B build/native-<name> -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_CXX_COMPILER="$llvm/clang++.exe" -DCMAKE_RC_COMPILER="$llvm/llvm-rc.exe" `
  -DCMAKE_PREFIX_PATH="$($env:USERPROFILE -replace '\\','/')/vcpkg/installed/x64-windows" `
  -DPS2_GENERATED="$($PWD -replace '\\','/')/generated/<name>"
ninja -C build/native-<name> ps2run
```

Write paths with forward slashes. CMake reads a backslash in a `-D` value as
an escape.

The tests build with `-DPS2_BUILD_TESTS=ON` and run with `ctest`. See
`TEST_RESULTS.md` for which tests depend on a Unix shell.

## Running

```powershell
build\native-<name>\ps2run.exe games\<name>\disc\<BOOT.ELF> --disc games\<name>\disc.iso --window
```

- `--fullscreen` starts in full screen. F11 toggles full screen.
- `PS2_GPU_BACKEND=vulkan|dx12|gl` restricts the backends wgpu may use. By
  default it may use all of them and picks Vulkan on most systems.
- `PS2_SCALE=1..3` sets the internal resolution.
- The window title shows fps, CPU, GPU and RAM figures.

The folder `build\native-<name>` can be copied as a whole. `ps2run.exe` needs
only `SDL2.dll` and `wgpu_native.dll` next to it, the Visual C++
runtime (`vcruntime140.dll`, `msvcp140.dll`, which Windows usually has) and the
disc image. No developer tools are needed at run time.
