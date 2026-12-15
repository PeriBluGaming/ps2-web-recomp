# ps2ui: optional native UI

`ps2ui` draws a user interface over the game's picture in the native SDL2 runner (`ps2run`).
It uses Dear ImGui and the renderer-independent in-game menu of
[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), and draws with the renderer's own
WebGPU device (wgpu-native). It needs no OpenGL and no thread of its own.

Status: **M3 and the first settings.** Started without arguments, `ps2run` opens a main menu
before any emulation runs: Play (choose and check the disc image, start), Graphics, Audio and
Controls (see [Settings](#settings) and [Controls](#controls)), Mods (see [Mods](#mods)), About and Exit. The game then
runs in the same window on the same WebGPU device. The in-game menu (F2) pauses the game and has
the same Graphics, Audio and Controls rows; "Return to launcher" saves the memory card and the configuration
and restarts the program into the main menu.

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
| `PS2_UI_NATIVE_DIALOG` | `ON` | the system's file dialog for choosing the disc image (Windows: IFileDialog; macOS: NSOpenPanel; Linux: the XDG desktop portal over D-Bus, which needs `libdbus-1-dev`). Off: the UI's own file browser, path field and drag and drop |
| `PS2_TEST_HOOKS` | `OFF` in Release and MinSizeRel, `ON` otherwise | the test switches marked *test* below; a release build leaves them out |
| `PS2_MANIFEST` | `<PS2_GENERATED>/manifest.json` | the build manifest embedded into `ps2run` (title, game id, the programs with serial and SHA-256); `scripts/port.py` writes it with `scripts/manifest.py`. Without one, disc images are checked by program name only |

On Windows `ps2run` carries an application manifest (`host/ps2run.manifest`) that makes UTF-8 the
process code page and allows long paths, so file names with any characters work from the command
line, the file dialog and drag and drop alike.

## Running

| Key or variable | Effect |
|---|---|
| `ps2run` or `ps2run --menu` | the main menu (UI builds); any other arguments start the game from the command line as before |
| `ps2run --menu --widescreen` | the main menu with 16:9 on for this run, whatever the Widescreen setting says (the row is locked and says why); it stays on after returning to the main menu |
| `ps2run --menu` with other arguments | the main menu all the same; arguments it does not know are ignored with a notice in the log (launchers add their own, Steam a lone `\` to some shortcuts) |
| `ps2run --menu --play` | the main menu's own restart when a new internal resolution needs fresh graphics: it goes straight into the game with the chosen disc image |
| `PS2_SCALE=1\|2\|3` | the internal resolution for this run, over the Graphics setting (the row is locked and says why) |
| F2 | in the game: open or close the in-game menu (arrows, Enter, Esc; D-pad, A, B on a controller); the open menu pauses the game |
| Select + Start | the same on a controller without a keyboard (Steam Deck): hold Select, press Start; whichever of the two comes second opens or closes the menu |
| F5 / F8 | in the game (main menu builds): save to / load from the quick slot; a notice says how it went (see "Save states") |
| Esc | in the main menu: back; at the top, Esc twice within 3 seconds quits |
| F11 | fullscreen on or off, also while a menu is open |
| F1 | the M1 prototype panel, only with `PS2_UI_DEBUG=1` |
| `PS2_NO_FILE_DIALOG=1` | the UI's own file browser instead of the system's file dialog |
| `PS2_UI=0` | start a UI build without its UI (command line only; the main menu needs the UI) |
| `PS2_UI_DEBUG=1` | allow the prototype panel (F1); `PS2_UI_SHOW=1` shows it from the first frame |
| `PS2_GPU_VALIDATION=1` | turn on the GPU backend's validation (D3D12 debug layer; Vulkan validation layers if installed) and print what wgpu reports |
| `PS2_KEY_TEST="<ms>:<key> ..."` | *test:* presses each key (SDL's name: `F5`, `Return`, `Down`) that many milliseconds after the window began taking input (the main menu included), through the same path as a real key; builds with `PS2_TEST_HOOKS` |
| `PS2_UI_TRACE=1` | *test:* print the input events the UI sees and what reaches the emulated pads |
| `PS2_PAUSE_TEST=<run ms>,<pause ms>,<cycles>[,<first after ms>]` | *test:* pause and resume by itself (also without the UI) |
| `PS2_AUDIO_RECORD=<file>` | *test:* write what goes to the audio device as raw 48 kHz stereo 16-bit |
| `PS2_MENU_TEST=<menu ms>,<game ms>,<cycles>` | *test:* press Play after `<menu ms>`, return to the main menu after `<game ms>` in the game, `<cycles>` times, then quit; `PS2_MENU_TEST_CHOOSE=<path>` chooses a disc image first; `PS2_MENU_TEST_SET="render_scale=2 widescreen=1 volume=50 mute=0 fullscreen=0 vsync=1 effects=2"` changes settings at the start as the menu rows do. A refused start quits |

While the UI takes the keyboard (the menu is open, a text field is active) or the controllers
(the menu is open), the game sees them released. A key or button the UI took, or one pressed while
the game is paused, stays away from the game until it is released.

## Main menu

The disc image can be chosen with the system's file dialog (filtered to `.iso`), by dropping the
file onto the window, or by typing or pasting its path (any length; quotes are removed). Cancelling
any of them changes nothing.

Where the system's dialog is missing (a build without it, `PS2_NO_FILE_DIALOG=1`) or fails (a
Linux system without the desktop portal's file chooser, such as the Steam Deck's game mode: from
then on for the rest of the run), "Choose disc image..." opens the UI's own file browser instead:
folders and `.iso` files, hidden entries left out. Arrows or D-pad move, Enter, Right or A opens a
folder or chooses the image, Backspace, Left or B goes up one folder, Esc, Y or Select cancels,
PageUp/PageDown or L1/R1 move a page. The mouse works too: one click opens a folder, a double click
chooses an image. "Places" lists the home folder, the drives (Windows) or removable media under
`/run/media` and `/media` and the whole system (Linux). Every chosen image is checked before it is accepted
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

## Settings

Both menus show the same rows; every change is saved at once in `config.json`.

| Row | Values | Takes effect |
|---|---|---|
| Graphics: Internal resolution | 1x (native), 2x, 3x | when graphics start. In the main menu, Start game restarts the program once if the choice differs from the running one (`--menu --play`); in the game, after returning to the main menu |
| Graphics: Widescreen (16:9) | on, off | when the game starts (it reads the console's aspect setting at boot); in the game, after returning to the main menu |
| Graphics: Fullscreen | on, off | at once; F11 does the same, and the row follows it |
| Graphics: VSync | on, off (default) | from the next frame: the window waits for the display's refresh (FIFO) instead of showing frames at once. No tearing, a little more latency; the game keeps its own 50 or 60 frames per second, so on a display of another rate frames are shown unevenly (a variable refresh display avoids that) |
| Graphics: the game's effects (named by its effects file, e.g. "Light effects") | Original (default), Reduced, Off | from the next draw. Only with an effects file for the game (below); without one the row is locked and says so |
| Audio: Volume | 0 to 100 % in steps of 5 | at once, on a squared curve (50 % is a quarter of the level), so the steps sound even |
| Audio: Mute | on, off | at once |
| Audio: Output device | System default, or one of the devices connected when the menu was made | at once; what is still queued plays on the new device. A saved device that is missing at start is listed as "(not connected)" and the default plays instead |
| Display: Game dimming, Menu opacity | 0 to 100 % | at once (in-game menu only) |

A row whose value came from the command line or the environment (`--widescreen`, `PS2_SCALE`) is
shown but locked, and says where the value came from. A game started from the command line has the
same rows in its in-game menu: volume, mute and fullscreen work for that run, nothing is saved, and
resolution and widescreen are locked to what the command line chose. At 100 % and not muted, the
sound reaches the device unchanged.

### Picture effects

Some games lay effects over the finished picture: a glow, rays of light, a haze. A port can let the
player turn such an effect down with an effects file in an `effects` folder next to the program,
named like a patch file (`<serial>_<CRC>.ini`). The file names the effect for the menu row and
lists the GS draws that make it; "Reduced" draws them with half their FIX blend factor, "Off"
leaves them out, "Original" draws everything as the game asks (and is the default). The game's
code and memory stay untouched. The format is described in `host/app/effects.hpp`:

```ini
name=Light effects
description=The glow and rays of light the game lays over the picture.
draw=sprite frame=50 texture=1400 format=CT16S blend=68
```

A draw line matches by the fields it names (primitive, `frame` FBP, `width` FBW, `texture` TBP0,
`format` PSM, `blend` ALPHA's low byte; numbers in hexadecimal). The draws of an effect can be
found by recording a frame with `PS2_CAPTURE` and looking at `draws.tsv` (`scripts/capture_view.py`).
Lines that are not understood are left out and listed in the log (`[effects]`). For tests,
`PS2_EFFECTS=<file>,<level>` applies a file without the main menu (build option `PS2_TEST_HOOKS`).

## Controls

The Controls section holds two folders and three values, in both menus; every change takes effect
at once and is saved at once.

- **Keyboard**: one row per pad button and per direction of the two analog sticks, each showing its
  key. Enter on a row waits up to eight seconds for the new key; Esc keeps the old one, Delete
  clears it (Delete also clears the selected row without Enter). A key that another control had
  leaves it, and a notice says so ("Y no longer does Cross."). F1, F2, F5, F8, F9, F11 and Esc stay
  with the program and are refused. "Reset keyboard" (press twice) restores the defaults.
- **Controller**: one row per pad button. Enter waits for a controller button or a trigger (pressed
  past half way); a trigger keeps its pressure on L2 and R2. Esc on the keyboard keeps the old
  input, Delete clears it, "Reset controller" restores the defaults. The sticks always drive the
  pad's sticks.
- **Left stick deadzone, Right stick deadzone**: 0 to 50 % of the stick's travel that the game does
  not see; beyond it the rest of the travel is stretched over the full range, the same in every
  direction. 0 (the default) passes the stick through unchanged.
- **Vibration**: 0 to 100 % of the motors' strength.

Keys are stored by their place on the keyboard (SDL scancode names such as `Z`), so a binding means
the same key on every layout; the rows show what that key says on the keyboard in use, so the
default Cross key reads "Y" on a German keyboard. The defaults are the keys the window always had
(see the main README). A game started from the command line has the same rows in its in-game menu;
there the changes last for that run only.

## Look

The menus keep recomp-ui's menu model (sections, pages, rows, keyboard and controller navigation,
confirmations, status line, notices) but are drawn by `src/recomp_view.cpp` instead of
recomp-ui's own ImGui renderer, in a plainer style:

- one panel with the game's name and a quiet subtitle (game id, "Paused") at the top;
- the sections as a plain list on the left, the open one marked with a soft fill and an accent bar;
- the page's rows as flat lines with fine dividers: switches for on/off, `‹ value ›` for choices,
  a level bar with the percent for numbers, `›` for actions and folders, the binding for a key row;
- the selected row's description in a help line under the list, the keys (`Enter`, `Esc`, `↑↓`)
  as small caps in the footer, and in the in-game menu a **Resume** button there;
- notices as a card at the top of the window.

The typeface is [Inter](https://github.com/rsms/inter) (SIL Open Font License 1.1), regular and
semibold, built into the program (`cmake/embed_fonts.cmake`, from `../third_party/inter/`). Panel,
fonts and spacing grow with the window in quarter steps from 720 pixels of height (`view_scale`);
the fonts are built again when the step changes. A window narrower than the two columns need shows
the sections and the open page one after the other. Mouse: a click on a section opens it, a click on
a row does what Enter does, the arrows of a choice or number step it.

## Themes

Both menus are drawn in one of recomp-ui's console themes (`ps2`, `psx`, `psp`, `xbox`,
`gamecube`, `dreamcast`, `saturn`, `n64`, ...), named by the build's manifest (`"theme"`). On top of
it a game can bring its own look in `theme.ini` files, read in this order, later keys winning:

1. `theme/theme.ini` next to the program: the look the build ships with;
2. `theme/theme.ini` in the game's configuration folder (see below): the player's changes.

```ini
[theme]
base = ps2                  ; the console theme underneath
background = background.png ; PNG behind the main menu, filling the window (cut to fit)
background_dim = 35         ; percent the background is darkened behind the menu (default 45)
logo = logo.png             ; PNG left of the main menu, where the window leaves room for it
menu_opacity = 92           ; percent, the main menu's panels (default 100)

[colors]                    ; recomp-ui's colour tokens, #RRGGBB or #RRGGBBAA
accent = #F05A28
```

Picture paths are relative to the file that names them. The colour tokens are `background`,
`background2`, `panel`, `panel_hovered`, `control`, `control_hovered`, `border`, `accent`,
`accent_dim`, `accent_text`, `accent2`, `text`, `text_muted`, `good`, `warn` and `focus_ring`; a
token no file sets keeps the console theme's colour. Pictures are PNG only, at most 32 MB and 8192
pixels a side; a missing or unusable picture, key or colour is skipped and named in the log
(`[ui] theme ...`), the menu goes on without it. Background and logo belong to the main menu; the
in-game menu takes the colours.

Graphics: **Menu theme** (saved as `menu.theme`) chooses between the game's look ("Game", the
default) and the plain console themes; a console theme leaves out the game's colours but keeps its
pictures. It takes effect at once. A game started from the command line has no theme files and
uses the manifest's console theme.

## Mods

Mods are PCSX2 patch files (`.pnach`), read from two folders when the program starts:

1. `mods/` next to the program: mods a port ships with;
2. `mods/` in the game's configuration folder (see below): the player's. A file there with the name
   of one of the port's replaces it.

Each `[section]` of a file is one mod with its own switch on the Mods page; patch lines before the
first section are one more, named after the file's `gametitle=`. `author=` and `description=`
(or `comment=`) lines are shown with it. The lines are read as `scripts/pnach.py` reads them: EE
patches of the types `byte`, `short`, `word`, `double`, their big-endian forms and `extended` types
0 to 2, the conditions D and E (equal and not equal) and the pointer writes 6 one pointer deep
(`6aaaaaaa vvvvvvvv` and `000nbbbb oooooooo`: the word at `aaaaaaa` plus `oooooooo` gets the value; while
that word does not point into main memory, nothing is written); other lines are left out and
counted in the mod's description. A file named for another game
or another version of the boot program (`<serial>_<CRC>.pnach`, the CRC as PCSX2 computes it) is
left out and listed on the page.

The switches are saved as `mods.enabled` in `config.json` and take effect when the game is started
from the main menu: patches with place 0 once at boot, 1 every frame, 2 both, as with `--patches`.

A patch that writes into code the build translated changes memory but not the translated code. A
mod with such a patch is shown with "Needs rebuild" and cannot be switched on: it takes effect only
in a port translated again with it (`scripts/port.py --pnach FILE --pnach-section NAME`). Whether an
address is translated code is the runtime's answer (`ps2::translated_address`), which counts the
whole range of the translated units; a data patch inside that range is treated as code.

"Open mods folder" creates the player's folder if needed and opens it in the system's file
manager.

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

`config.json` is versioned (`format_version`), names its game (`game_id`), holds the disc image,
the memory card, the window and the settings (`graphics.render_scale`, `graphics.widescreen`,
`graphics.vsync`, `audio.volume`, `audio.mute`, `audio.device`, `menu.dim`, `menu.opacity`, `menu.theme`) and the controls (`input.keyboard`,
`input.controller`, `input.deadzone_left`, `input.deadzone_right`, `input.rumble`; a control
that is not listed keeps its default), and keeps keys it does not know, so later versions can add settings to the same file. It is written through a temporary
file. A file that is not valid JSON is kept as `config.json.bad-<time>` and the defaults are used;
a file of another game or of a newer format is read where possible but never overwritten; a value
of the wrong type or out of range falls back to its default alone.

The command line and the main menu use separate memory cards; nothing touches a card on its own.
To continue with a card from command-line runs (`--memcard`), copy it into the memory card folder
as `slot1.ps2` while the program is closed.

**Log files.** Started with the main menu, the program also writes everything it prints on
stderr (the libraries' messages included) into `logs/ps2run-<date>-<time>.log` in the
configuration folder, one file per start (returning to the main menu starts a new one); the newest
ten are kept. Output on the terminal stays as it was. A launcher such as Steam shows no terminal,
so the log file is where to look after a problem. A diagnostics build (`PS2_DIAGNOSTICS=ON`)
records its measurements into `logs/diag/` there by itself, unless `PS2_DIAG` names another folder.

## Cheats

The in-game menu's **Cheats** page has one switch per cheat, and a switch works at once while the
game runs. Cheats are PCSX2 patch files (`.pnach`, the same format and file names as on the Mods
page) in a `cheats` folder next to the program (the port's own) and in the player's configuration
folder (`<config>/cheats/`, "Open cheats folder" makes and opens it). Each `[section]` of a file
is a cheat; patch lines before the first section make one named after the file. A player's file
with the name of one of the port's replaces it.

A cheat's patches are written every frame while it is on, whatever place the file gives them; a
cheat switched off leaves memory as the game keeps it from then on. A section with `restore=on` is
the exception: switched off, its writes put back what they found when it was switched on, so a
game's own switch a cheat turns on goes off again with it. All cheats are off when a game
starts, and the files are read then. A cheat that writes into translated code shows "Needs
rebuild" and cannot be switched, like such a mod. Up to 64 cheats can be switched; the runtime
keeps them as switchable patch groups (`ps2::Patch::group`, `ps2::set_patch_groups`).
`PS2_CHEATS=<file>[,<frames>]` switches every section of a file on without the main menu and, with
`<frames>`, off again after that many frames (build option `PS2_TEST_HOOKS`).

## Save states

A game started from the main menu has a quick slot and five numbered slots. F5 saves to the quick
slot and F8 loads it while the game runs; the in-game menu's **Save states** page has a Save and a
Load list with every slot and when it was saved ("Slot 1 · 13.12.2026 18:40", or "empty").
Saving over a used slot and every load take a second press (a load loses the progress since that
moment); the menu then closes and a notice says how it went.

The files are the runtime's machine states (the same as `--save-state`, about 60 MB at 2x), one per
slot, in a `states` folder beside the memory cards: `quick.state`, `slot1.state` to `slot5.state`.
A state keeps the whole machine including the picture's memory at its resolution, so it loads at
another internal resolution too. It does not include the memory card, which stays as it is on
disk: loading a state from before a memory card save does not undo that save.

The host asks with `ps2::request_state_operation`; the emulation thread serves it between slices of
translated code or, with the in-game menu open, at once while paused. A state is written through a
temporary file, so a crash mid-write leaves the old one. Before loading, the runtime keeps the
running machine in memory: a state that turns out unusable halfway (cut short, from another build)
is undone and the game goes on unchanged, with a notice.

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
| `../host/app/mods.cpp` | the mods: reading patch files, telling code from data, the patches to apply (no UI) |
| `src/recomp_view.cpp` | draws recomp-ui's menu model (see [Look](#look)); reads the model through recomp-ui's internal header |
| `cmake/embed_fonts.cmake` | turns the Inter font files into byte arrays at configure time |
| `../third_party/inter/` | Inter v4.1, regular and semibold (SIL OFL 1.1), see its `VENDORED.md` |
| `src/file_dialog.cpp` | the native file dialog (Native File Dialog Extended) |
| `src/file_browser.cpp` | the UI's own file browser, where the native dialog is missing or fails |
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
