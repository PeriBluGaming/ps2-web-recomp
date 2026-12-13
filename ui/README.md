# ps2ui: optional native UI

`ps2ui` draws a user interface over the game's picture in the native SDL2 runner (`ps2run`).
It uses Dear ImGui and the renderer-independent in-game menu of
[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), and draws with the renderer's own
WebGPU device (wgpu-native). It needs no OpenGL and no thread of its own.

Status: **M3.** Started without arguments, `ps2run` opens a main menu before any emulation runs:
Play (choose and check the disc image, start), Settings and Mods (placeholders for later
milestones), About and Exit. The game then runs in the same window on the same WebGPU device. The
in-game menu (F2) pauses the game; "Return to launcher" saves the memory card and the
configuration and restarts the program into the main menu. The settings in the menu have no
effect yet.

## Building

The UI is off by default. Turn it on with `-DPS2_UI=ON`. It needs the SDL2 window host,
wgpu-native, a C compiler for recomp-ui's C files and the submodules ImGui, nlohmann/json and
Native File Dialog Extended
(`git submodule update --init third_party/imgui third_party/json third_party/nfd`):

```powershell
cmake -S . -B build/native-<name>-ui -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_CXX_COMPILER=<llvm>/bin/clang++.exe -DCMAKE_C_COMPILER=<llvm>/bin/clang.exe `
  -DCMAKE_RC_COMPILER=<llvm>/bin/llvm-rc.exe -DCMAKE_PREFIX_PATH=<vcpkg>/installed/x64-windows `
  -DPS2_GENERATED=<checkout>/generated/<name> -DPS2_UI=ON
ninja -C build/native-<name>-ui ps2run
```

`python scripts/port.py <name> <game.iso> --ui --title "<name shown in the menu>"` builds the same runner in `build/native-<name>-ui` next to `build/native-<name>`.

The web build (`ps2web`) and a runner without SDL2 never include the UI, whatever `PS2_UI` says.

| CMake option | Default | Effect |
|---|---|---|
| `PS2_UI` | `OFF` | the UI and the main menu |
| `PS2_UI_NATIVE_DIALOG` | `ON` | the system's file dialog for choosing the disc image (Windows: IFileDialog; macOS: NSOpenPanel; Linux: the XDG desktop portal over D-Bus, which needs `libdbus-1-dev`). Off: path field and drag and drop only |
| `PS2_TEST_HOOKS` | `OFF` in Release and MinSizeRel, `ON` otherwise | the test switches marked *test* below; a release build leaves them out |
| `PS2_MANIFEST` | `<PS2_GENERATED>/manifest.json` | the build manifest embedded into `ps2run` (title, game id, the programs with serial and SHA-256); `scripts/port.py` writes it with `scripts/manifest.py`. Without one, disc images are checked by program name only |

On Windows `ps2run` carries an application manifest (`host/ps2run.manifest`) that makes UTF-8 the
process code page and allows long paths, so file names with any characters work from the command
line, the file dialog and drag and drop alike.

## Running

| Key or variable | Effect |
|---|---|
| `ps2run` or `ps2run --menu` | the main menu (UI builds); any other arguments start the game from the command line as before |
| `ps2run --menu --widescreen` | the main menu; the game started from it runs in 16:9 as with `--widescreen` on the command line, also after returning to the main menu |
| F2 | in the game: open or close the in-game menu (arrows, Enter, Esc; D-pad, A, B on a controller); the open menu pauses the game |
| Esc | in the main menu: back; at the top, Esc twice within 3 seconds quits |
| F11 | fullscreen on or off, also while a menu is open |
| F1 | the M1 prototype panel, only with `PS2_UI_DEBUG=1` |
| `PS2_UI=0` | start a UI build without its UI (command line only; the main menu needs the UI) |
| `PS2_UI_DEBUG=1` | allow the prototype panel (F1); `PS2_UI_SHOW=1` shows it from the first frame |
| `PS2_GPU_VALIDATION=1` | turn on the GPU backend's validation (D3D12 debug layer; Vulkan validation layers if installed) and print what wgpu reports |
| `PS2_UI_TRACE=1` | *test:* print the input events the UI sees and what reaches the emulated pads |
| `PS2_PAUSE_TEST=<run ms>,<pause ms>,<cycles>[,<first after ms>]` | *test:* pause and resume by itself (also without the UI) |
| `PS2_AUDIO_RECORD=<file>` | *test:* write what goes to the audio device as raw 48 kHz stereo 16-bit |
| `PS2_MENU_TEST=<menu ms>,<game ms>,<cycles>` | *test:* press Play after `<menu ms>`, return to the main menu after `<game ms>` in the game, `<cycles>` times, then quit; `PS2_MENU_TEST_CHOOSE=<path>` chooses a disc image first. A refused start quits |

While the UI takes the keyboard (the menu is open, a text field is active) or the controllers
(the menu is open), the game sees them released. A key or button the UI took, or one pressed while
the game is paused, stays away from the game until it is released.

## Main menu

The disc image can be chosen with the system's file dialog (filtered to `.iso`), by dropping the
file onto the window, or by typing or pasting its path (any length; quotes are removed). Cancelling
any of them changes nothing. Every chosen image is checked before it is accepted
(`ps2/disc_check.hpp`): an ISO image with 2048-byte sectors, complete, with a SYSTEM.CNF whose
BOOT2 program is one this build translated; with a manifest also the program's SHA-256, which
tells regions and revisions apart. Each failure has its own message, and a bad image never
replaces a good one already chosen. Play is only offered for a verified image; the game then boots
from the program on the disc itself, no separate ELF is needed. A build whose boot program is not
the disc's own (for example a port with patches or a replacement core) is marked `"boot":
"external"` in its manifest and starts only from the command line.

Code the translation lacks runs in the interpreter when started from the menu, as in the browser;
nothing is written next to the disc image.

**Returning to the main menu** restarts the program: once the emulation stands still at its safe
point, the memory card is written (atomically: a temporary file replaces the card), the
configuration is saved, the emulation threads end, the window and the device are released, and the
program starts itself again with `--menu` and exits. If the card cannot be written, the game stays
paused, the menu says why, and "Return without saving" becomes available. If the restart fails, a
message says so; card and settings are already saved. Quitting from either menu saves the same way.

## Configuration and memory cards

Each game has its own folder, named by its game id from the manifest:

| | Configuration (`config.json`) | Memory cards |
|---|---|---|
| Windows | `%APPDATA%\ps2-recomp\<id>\` | `%APPDATA%\ps2-recomp\<id>\memcards\` |
| Linux | `$XDG_CONFIG_HOME/ps2-recomp/<id>/` (`~/.config`) | `$XDG_DATA_HOME/ps2-recomp/<id>/memcards/` (`~/.local/share`) |
| macOS | `~/Library/Application Support/ps2-recomp/<id>/` | same folder, `memcards/` |
| portable | `userdata/<id>/` next to the program | `userdata/<id>/memcards/` |

Portable mode is on when a file named `portable.txt` lies next to the executable; the executable's
real location counts, never the working directory. Without write access there, the menu says so
and Play stays unavailable.

`config.json` is versioned (`format_version`), names its game (`game_id`) and keeps keys it does
not know, so later versions can add settings to the same file. It is written through a temporary
file. A file that is not valid JSON is kept as `config.json.bad-<time>` and the defaults are used;
a file of another game or of a newer format is read where possible but never overwritten; a value
of the wrong type or out of range falls back to its default alone.

The command line and the main menu use separate memory cards; nothing touches a card on its own.
To continue with a card from command-line runs (`--memcard`), copy it into the memory card folder
as `slot1.ps2` while the program is closed.

## Pausing

Pausing belongs to the runtime, not to the UI: `ps2::request_pause(holder)` and
`ps2::resume(holder)` in `ps2/system.hpp`. The emulation thread stops at the safe point savestates
use, so EE, IOP and their timers, DMA and interrupts stand still, and the VU thread is drained.
Each caller holds the pause with its own bit (`pause_menu`, `pause_host`, `pause_test`); the game
goes on once no bit is held. While paused, the host shows the last whole frame again at 60 Hz with
the same device, queue and window, so the UI, resizing, fullscreen and closing keep working. Sound
fades out over 5 ms and back in after the pause, once enough is queued again.

## Layout

| Path | Role |
|---|---|
| `include/ps2ui/ps2ui.hpp` | what the host calls: `init`, `shutdown`, `handle_event`, `captures_keyboard`, `captures_pads`, the main menu's state and actions |
| `src/ps2ui.cpp` | ImGui context, SDL2 and WebGPU backends, main menu, in-game menu, path field, notices, the overlay drawn in the present pass |
| `src/recomp_adapter.cpp` | the only file that calls recomp-ui; one menu instance each for the main menu and the in-game menu |
| `src/file_dialog.cpp` | the native file dialog (Native File Dialog Extended) |
| `../host/app/` | the main menu's program side: manifest, storage folders, configuration, disc image choice, restart |
| `../third_party/nfd/` | Native File Dialog Extended as a git submodule, pinned to `v1.4.1` (zlib licence) |
| `../third_party/json/` | nlohmann/json as a git submodule, pinned to `v3.12.0` (MIT licence) |
| `cmake/imgui_wgpu_patch.cmake` | the two changes ImGui's WebGPU backend needs for wgpu-native v29, applied to a copy in the build folder |
| `../third_party/recomp-ui/` | pinned partial copy of recomp-ui, see its `VENDORED.md` |
| `../third_party/imgui/` | Dear ImGui as a git submodule, pinned to `v1.91.9b` |

The runtime knows nothing of the UI. It offers neutral hooks in `ps2/system.hpp`:
`gpu_handles()` hands out the WebGPU instance, adapter, device, queue and surface format,
`set_present_overlay()` registers a function that draws inside the render pass that presents a
frame, after the game's picture, and `present_paused_frame()` puts the last frame on the window
again while paused.

Nothing in `ps2ui` or `host/app` is specific to one game: title, id, programs and branding come
from the build's manifest.
