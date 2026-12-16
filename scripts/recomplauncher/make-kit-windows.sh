#!/bin/bash
# Prototype: assembles the game-free Windows release folder of a port, whose first start builds the
# game code from the player's own disc (see docs/recomplauncher/MACHBARKEIT.md).
#
#   make-kit-windows.sh <host build> <port repository> <out folder>
#
# <host build>       configured with -DPS2_GAME_DLL_HOST=ON -DPS2_MANIFEST=<port>/port/manifest.json
#                    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DPS2_UI=ON and built (ps2run, ps2prepare,
#                    eerecomp, vurecomp); it also holds ps2run.lib, the import library of the program
# <port repository>  port/manifest.json, port/vu1.recipe, optionally port/entries.txt and
#                    port/dynamic.txt; cheats/, effects/ and theme/ go into the folder as they are
# environment        LLVM_BIN  folder with clang.exe, lld-link.exe, llvm-dlltool.exe
#                              (default: tools/llvm-23.1.7/bin of this repository)
#                    SDL2_DLL, WGPU_DLL  the DLLs to ship (default: the ones in the host build);
#                              the official release DLLs need only system libraries
#                    LICENSES  folder with the license texts of LLVM, SDL2 and wgpu-native, copied as
#                              they are
# Run it in Git Bash. Nothing of the game goes into the folder: no game files, no translated code.
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
H=${1:?host build}; D=${2:?port repository}; K=${3:?out folder}
L=${LLVM_BIN:-$R/tools/llvm-23.1.7/bin}
rm -rf "${K:?}"
mkdir -p "$K"/{tools/bin,include/std,include/ps2,lib,game,licenses}

# the program and what it loads
cp "$H/ps2run.exe" "$H/ps2prepare.exe" "$K/"
cp "${SDL2_DLL:-$H/SDL2.dll}" "${WGPU_DLL:-$H/wgpu_native.dll}" "$K/"
for d in cheats effects theme; do [ -d "$D/$d" ] && cp -r "$D/$d" "$K/"; done

# recompilers, compiler, linker
cp "$H/eerecomp.exe" "$H/vurecomp.exe" "$K/tools/"
cp "$L/clang.exe" "$L/lld-link.exe" "$K/tools/bin/"

# headers of the translated code: the runtime's and the small standard library stand-ins
cp "$R"/runtime/include/ps2/*.hpp "$K/include/ps2/"
cp "$R"/gamedll/include/* "$K/include/std/"

# what the game library links against: the program's interface, the C runtime of Windows
# (ucrtbase.dll), __chkstk (ntdll.dll) and the two names the program looks the code up by
cp "$H/ps2run.lib" "$K/lib/"
"$L/llvm-dlltool.exe" -m i386:x86-64 -d "$R/gamedll/crt.def" -l "$K/lib/crt.lib"
"$L/llvm-dlltool.exe" -m i386:x86-64 -d "$R/gamedll/chkstk.def" -l "$K/lib/chkstk.lib"
"$L/clang++.exe" --target=x86_64-pc-windows-msvc -O2 -nostdinc -fno-exceptions -c "$R/gamedll/support.cpp" -o "$K/lib/support.obj"

# the port's description: names, checksums, addresses; no game data
cp "$D/port/manifest.json" "$D/port/vu1.recipe" "$K/game/"
for f in entries.txt dynamic.txt; do [ -f "$D/port/$f" ] && cp "$D/port/$f" "$K/game/"; done

printf '%s\n' '--target=x86_64-pc-windows-msvc -O3 -std=gnu++20 -nostdinc -isystem {kit}/include/std -I{kit}/include -DPS2_GAME_DLL -DPS2_GPU -fno-exceptions -fno-rtti -w' > "$K/compile-flags.txt"
printf '%s' '/DLL /NOENTRY /NODEFAULTLIB /MACHINE:X64 {kit}/lib/ps2run.lib {kit}/lib/crt.lib {kit}/lib/chkstk.lib {kit}/lib/support.obj' > "$K/link-flags.txt"
# part of the stamp: a new kit builds the game library again
echo "kit $(git -C "$R" rev-parse --short HEAD) windows" > "$K/kit-version.txt"

# licenses
cp "$R/LICENSE" "$K/licenses/ps2-recomp-framework-MIT.txt"
cp "$R/third_party/imgui/LICENSE.txt" "$K/licenses/imgui-MIT.txt"
cp "$R/third_party/inter/LICENSE.txt" "$K/licenses/inter-OFL.txt"
cp "$R/third_party/json/LICENSE.MIT" "$K/licenses/nlohmann-json-MIT.txt"
cp "$R/third_party/nfd/LICENSE" "$K/licenses/nfd-zlib.txt"
cp "$R/third_party/recomp-ui/LICENSE" "$K/licenses/recomp-ui-MIT.txt"
cp "$R/third_party/stb/LICENSE" "$K/licenses/stb.txt"
[ -n "${LICENSES:-}" ] && cp "$LICENSES"/* "$K/licenses/"
du -sh "$K"
