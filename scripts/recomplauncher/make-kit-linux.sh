#!/bin/bash
# Prototype: assembles the game-free Linux release folder of a port, whose first start builds the
# game code from the player's own disc into game.so (see docs/recomplauncher/MACHBARKEIT.md).
#
#   make-kit-linux.sh <host build> <port repository> <out folder>
#
# <host build>       configured with -DPS2_GAME_DLL_HOST=ON -DPS2_MANIFEST=<port>/port/manifest.json
#                    -DPS2_UI=ON and built (ps2run, ps2prepare, eerecomp, vurecomp)
# <port repository>  port/manifest.json, port/vu1.recipe, optionally port/entries.txt and
#                    port/dynamic.txt; cheats/, effects/ and theme/ go into the folder as they are
# environment        LLVM_BIN  bin folder of the official LLVM release for Linux (clang-<n>, lld)
#                    LICENSES  folder with the license texts of LLVM and wgpu-native
#                    START     name of the start script for a start without a launcher
#                              (default: start.sh)
# Nothing of the game goes into the folder: no game files, no translated code.
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
H=${1:?host build}; D=${2:?port repository}; K=${3:?out folder}
L=${LLVM_BIN:?bin folder of the LLVM release}
rm -rf "${K:?}"
mkdir -p "$K"/{tools/bin,include/std,include/ps2,lib,game,licenses}

# the program
cp "$H/ps2run" "$H/ps2prepare" "$K/"
strip "$K/ps2run" "$K/ps2prepare"
for d in cheats effects theme; do [ -d "$D/$d" ] && cp -r "$D/$d" "$K/"; done

# recompilers, compiler, linker (lld picks its flavour from its name)
cp "$H/eerecomp" "$H/vurecomp" "$K/tools/"
cp "$(ls "$L"/clang-[0-9]* | head -1)" "$K/tools/bin/clang"
cp "$L/lld" "$K/tools/bin/ld.lld"
strip "$K/tools/eerecomp" "$K/tools/vurecomp" "$K/tools/bin/clang" "$K/tools/bin/ld.lld"

# headers of the translated code
cp "$R"/runtime/include/ps2/*.hpp "$K/include/ps2/"
cp "$R"/gamedll/include/* "$K/include/std/"

# the one object the library links besides the game code: the two names the program looks it up by
"$K/tools/bin/clang" --target=x86_64-unknown-linux-gnu -O2 -nostdinc -fno-exceptions -fPIC -c "$R/gamedll/support.cpp" -o "$K/lib/support.o"

# the port's description: names, checksums, addresses; no game data
cp "$D/port/manifest.json" "$D/port/vu1.recipe" "$K/game/"
for f in entries.txt dynamic.txt; do [ -f "$D/port/$f" ] && cp "$D/port/$f" "$K/game/"; done

printf '%s\n' '--target=x86_64-unknown-linux-gnu -O3 -std=gnu++20 -nostdinc -isystem {kit}/include/std -I{kit}/include -DPS2_GAME_DLL -DPS2_GPU -fno-exceptions -fno-rtti -w -fPIC -fvisibility=hidden' > "$K/compile-flags.txt"
# undefined symbols stay open: the program provides them when it loads the library
printf '%s' '-shared -soname game.so -z now -z noexecstack --hash-style=gnu -O1 {kit}/lib/support.o' > "$K/link-flags.txt"
# part of the stamp: a new kit builds the game library again
echo "kit $(git -C "$R" rev-parse --short HEAD) linux" > "$K/kit-version.txt"

# licenses
cp "$R/LICENSE" "$K/licenses/ps2-recomp-framework-MIT.txt"
cp "$R/third_party/imgui/LICENSE.txt" "$K/licenses/imgui-MIT.txt"
cp "$R/third_party/inter/LICENSE.txt" "$K/licenses/inter-OFL.txt"
cp "$R/third_party/json/LICENSE.MIT" "$K/licenses/nlohmann-json-MIT.txt"
cp "$R/third_party/nfd/LICENSE" "$K/licenses/nfd-zlib.txt"
cp "$R/third_party/recomp-ui/LICENSE" "$K/licenses/recomp-ui-MIT.txt"
cp "$R/third_party/stb/LICENSE" "$K/licenses/stb.txt"
[ -n "${LICENSES:-}" ] && cp "$LICENSES"/* "$K/licenses/"

# a start without a launcher: the first start with a disc image builds the game, later starts
# find it built (everything the program writes stays in this folder)
cat > "$K/${START:-start.sh}" <<'S'
#!/bin/bash
# First start: ./start.sh /path/to/disc.iso builds the game from your own disc and starts it.
cd "$(dirname "$(readlink -f "$0")")"
export RECOMPLAUNCHER_DATA="$PWD/recompdata"
if [ -n "${1:-}" ]; then
    ./ps2run --prepare --disc "$1" --data "$RECOMPLAUNCHER_DATA" || exit $?
    exec ./ps2run --menu --disc "$1"
fi
exec ./ps2run --menu
S
chmod +x "$K/${START:-start.sh}"
du -sh "$K"
