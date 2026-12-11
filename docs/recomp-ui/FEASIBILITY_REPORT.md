# Machbarkeitsanalyse: Integration von recomp-ui in ps2-web-recomp

Stand: 2026-12-11 · Status: **Analyse, keine Implementierung** · Zielplattform mit höchster Priorität: Windows x86-64

Kennzeichnung im gesamten Bericht:

- **[F] Fakt**: im Code nachgesehen, mit Datei und Zeile belegt.
- **[A] Annahme**: plausibel, aber nicht durch Build oder Test bestätigt.
- **[O] Offene Frage**: muss vor oder während der Umsetzung geklärt werden.

Zeilenangaben mit „~“ sind ungefähr. Sie beziehen sich auf die in Abschnitt 2 genannten Commits und können sich bei späteren Änderungen verschieben.

> **Nachtrag zur Nummerierung (Entscheidung E1 aus `M3_PLAN.md`):** Die Meilensteine werden seit M3 fortlaufend nach der tatsächlichen Reihenfolge gezählt. Der Text dieses Berichts bleibt unverändert und verwendet die ursprünglichen Nummern.
>
> | Dieser Bericht | Inhalt | Umsetzung |
> |---|---|---|
> | M0–M2 | Seams, Overlay, Pause | M0–M2 (`M0_M1_REPORT.md`, `M2_REPORT.md`) |
> | M3 | Pause-Menü | teilweise in M2; die Rückkehr zum Hauptmenü in M3 |
> | M8 | Hauptmenü und Lebenszyklus | **M3** (`M3_PLAN.md`, `M3_REPORT.md`), mit dem Fundament der Konfiguration aus M4 |
> | M4–M7, M9 | Konfiguration, Einstellungen, Mods | offen; Nummern werden bei der Planung vergeben |

---

## 1. Executive Summary

**Empfehlung: GO, unter Bedingungen.** Ein natives Hauptmenü, ein Pause-Menü und ein Einstellungsdialog sind für ps2-web-recomp machbar. Die beste Lösung ist aber **nicht**, recomp-ui unverändert einzubauen. Empfohlen wird eine **teilweise Wiederverwendung** (Variante C, Abschnitt 17).

Was gut zusammenpasst:

- **Laufzeit-Menü:**
  - [F] Das Menümodell von recomp-ui (`recomp_runtime_ui.h`, `runtime_ui_imgui.cpp`) enthält keine OpenGL-Aufrufe und zeichnet in einen ImGui-Kontext, den der Host verwaltet.
  - [F] ps2-web-recomp erledigt alle wgpu-Aufrufe und das Present auf dem Host-Hauptthread (`gs.cpp`, `render_pending()`). Auf demselben Thread laufen auch die SDL-Events.
  - [A] Deshalb kann ein ImGui-Overlay mit `imgui_impl_wgpu` + `imgui_impl_sdl2` ohne neuen Thread und ohne zweite Grafik-API in den vorhandenen Blit-Render-Pass (`gpu.cpp`, `present()`) gezeichnet werden.
- **Pause:**
  - [F] Die Runtime hat schon einen sicheren Haltepunkt (`request_state_operation` / `preempt()`, `system.cpp:241-263`, ausgeführt in `run()` 495-525). Auf diesen Mechanismus kann ein Pause-Zustand aufsetzen.
  - [F] Die Spielzeit hängt am Zyklenzähler, nicht an der Uhr des Hosts. Die einzigen Uhr-Abfragen sind die PS2-Echtzeituhr in `iop/cdvd.cpp:137` und `cdvdfsv.cpp:67`.
  - [A] Ein angehaltener Emulationsthread lässt also auch die Spielzeit stehen.

Was nicht zusammenpasst:

1. [F] Der **Launcher** von recomp-ui (das Hauptmenü vor dem Spielstart) fordert OpenGL 3.3 Core / GLES2 an (`launcher_platform_sdl2.c:169-181`) und verlangt `SDL_WINDOW_OPENGL` auf einem geliehenen Fenster (`:184-185`). ps2-web-recomp rendert ausschließlich über wgpu (Vulkan, DX12, Metal). Ein zweiter Grafikstack nur für das Menü wäre technisch möglich (Variante B). Er bringt aber Treiberrisiken, macOS-Probleme (OpenGL ist dort veraltet) und einen Fensterwechsel.
2. [F] Für **„Zurück zum Hauptmenü“** gibt es keine Runtime-API zum Zurücksetzen oder Abbauen. `boot()` (`system.cpp:476-493`) setzt nur einen Teil der Subsysteme zurück. `hw::reset()` löscht den EE-RAM nicht. Für den Anfang wird deshalb ein **Neustart des Prozesses** empfohlen. recomp-ui bietet dafür schon `RELAUNCH=3` und `relaunch_exe`.
3. [F] recomp-ui hat **keine versionierte ABI**. Zwischen dem TS2-Pin und master liegen +32.705 Zeilen, und einige Felder wurden entfernt. Eine Einbindung muss an einen Commit gepinnt und vendored werden.
4. [F] recomp-ui unterstützt **kein Emscripten**. Das ist unkritisch, weil die UI nur ein optionales natives Modul sein soll. Web- und Headless-Builds bleiben unberührt.

Aufwand für die empfohlene Variante C bis zum ersten öffentlich nutzbaren Stand (M0–M9): **ca. 38–61 Personentage (PT)**. Mit Mod-Vorbereitung und Paketierung (M10–M11) sind es **ca. 46–74 PT**. Die Schätzung gilt für eine erfahrene Einzelperson; Einzelheiten in Abschnitt 19.

**Lizenz:**

- [F] recomp-ui und ps2-web-recomp stehen unter MIT. Das passt.
- [F] psxrecomp, ToyStory2Recomp und recomp-image-core stehen unter PolyForm Noncommercial. **Aus ihnen darf kein Code übernommen werden**, nur Konzepte.

---

## 2. Untersuchte Repository- und Commit-Stände

Alle Fremd-Repositories wurden nur in den separaten Analyseordner `../_analyse-recomp-ui/` geklont, also neben das Projekt. Dort wurde nichts gebaut und nichts ausgeführt. ps2-web-recomp wurde nur gelesen.

| Repository | Branch / Stand | Commit | Lizenz [F] | Rolle |
|---|---|---|---|---|
| ps2-web-recomp | `feature/native-windows-support` | `25712de` | MIT (IPU-Tabellen: BSD-2-Hinweis von Play!) | Zielprojekt |
| recomp-ui | master (2026-12-09) | `0e41fc28e671` | MIT; Schriften OFL-1.1; OpenMoji CC BY-SA 4.0 | zu integrierende UI |
| recomp-ui | TS2-Pin (Worktree) | `0546fbcb0126` | wie oben | Referenzstand, 468 Commits älter |
| ToyStory2Recomp | master | `bee5b5636595` | PolyForm Noncommercial | Referenzintegration (nur Konzepte) |
| psxrecomp | master | `e49a2b82f368` | PolyForm Noncommercial | Host der Referenzintegration (nur Konzepte) |
| psxrecomp | TS2-Pin (Worktree) | `7cddab8237e1` | PolyForm Noncommercial | Referenzstand |
| mips-recomp-core | – | `ba7c9c1` | MIT | gemeinsamer Kern |
| recomp-audio-core | – | `3d8ede8` | MIT | gemeinsamer Kern |
| recomp-diagnostics-core | – | `7ffe0fb` | MIT | gemeinsamer Kern |
| recomp-image-core | – | `43ffef5` | **PolyForm Noncommercial** | nicht verwenden |
| recomp-input-core | – | `9eb46f9` | MIT, ohne SDL-Abhängigkeit | Kandidat für Input-Mapping |
| recomp-mod-core | – | `7bf874d` | MIT, ohne SDL-Abhängigkeit | Kandidat für Mod-Manifeste |
| recomp-persistence-core | – | `6d5d4a1` | MIT (benötigt ZLIB) | Kandidat für atomare Konfig-Dateien |
| recomp-presentation-core | – | `44f71f7` | MIT, auf GL ausgelegt | nicht passend |

Toolchain-Stand von ps2-web-recomp unter Windows [F]: clang mit MSVC-ABI, wgpu-native v29.0.1.1, SDL2 2.32.10 über vcpkg, CMake mit Ninja und `port.py`.

---

## 3. Architektur von recomp-ui

### 3.1 Aufbau [F]

recomp-ui ist eine C/C++-Bibliothek, die als **Quellcode direkt in das Host-Target kompiliert** wird:

```
include(recomp_ui.cmake)
recomp_target_launcher_ui(<target> CONSOLE ps2 ...)
```

- CMake-Optionen: `RECOMP_UI_SDL3` (beim Einbinden per `include` standardmäßig OFF, also SDL2), `RECOMP_UI_ENABLE_MODS` (OFF) und `RECOMP_UI_HOST_IMGUI` (der Host bringt sein eigenes ImGui mit).
- Sprachstandards: C11 und C++17.
- Unter Windows werden u. a. `opengl32` gelinkt.
- Der dokumentierte Windows-Build nutzt **MinGW**. clang mit MSVC-ABI ist **nicht** dokumentiert [O].
- Es gibt keine CI.

Bestandteile:

| Schicht | Dateien (Auswahl) | Grafik-Abhängigkeit [F] |
|---|---|---|
| Launcher (Hauptmenü vor dem Spiel) | `launcher_*.c/.cpp`, `launcher_gl.c`, `launcher_platform_sdl2.c`, `launcher_platform_sdl3.c` | **OpenGL 3.3 Core / GLES2**, ca. 10 GL-Aufrufstellen plus `launcher_gl.c` |
| Runtime-UI (Menü im Spiel) | `recomp_runtime_ui.h/.c`, `runtime_ui_imgui.cpp` | **keine**: 0 GL-Referenzen. Kommentar im Code: „The host owns the ImGui context/frame/submission. This file only draws.“ |
| Konsolenprofile | `src/consoles/ps2/` (`ps2_profile.h`, `ps2_background.hpp`, README) | Profildaten, Hintergrundgrafik über ImGui |
| ImGui (vendored) | Dear ImGui **1.91.9b** mit Backends sdl2, sdl3, opengl3, sdlrenderer2 | **kein wgpu-Backend** enthalten |

### 3.2 Launcher-API [F]

- Einstiegspunkte: `recomp_launcher_run_window`, `recomp_launcher_run_on_window`, `recomp_launcher_run_loading`.
- Host-Steuerung: `set_preserve_sdl`, `set_host_frame_hook`, `set_host_controls`.
- Kommandozeile: `parse_cli_args`, `cli_should_skip`.
- Sonstiges: `set_game_version`, `relaunch_exe`.
- Rückgabecodes: `LAUNCH=0`, `QUIT=1`, `UNAVAILABLE=2`, `RELAUNCH=3`, `PROFILE=4`.
- Datenstrukturen:
  - `RecompLauncherCSettings`;
  - `RecompLauncherCGameInfo` mit `has_*`-Flags und Provider-Callbacks;
  - `RecompLauncherCModProvider`, das nur die UI liefert, während der Host alles Technische besitzt;
  - `launcher_profile_apply`.

### 3.3 Runtime-UI-API [F]

- Erzeugung: `recomp_runtime_ui_create_standard`.
- Feature-Flags: `RESUME`, `SAVE_STATE`, `LOAD_STATE`, `RESET`, `RETURN_TO_LAUNCHER`, `QUIT`, `PAUSE_IN_MENU`.
- Callbacks: `get_value`, `set_value`, `run_action`, `save`.
- Eingabe: `handle_input` arbeitet mit semantischen Eingaben (oben, unten, bestätigen, zurück …), nicht mit Rohdaten von SDL.
- Ausgabe: `render_imgui`, alternativ `render_argb8888` (Software-Rasterung) oder eine View-API.
- **Die Runtime-UI pausiert selbst nichts.** Pausieren, Audio und Eingabeweiterleitung sind Aufgabe des Hosts.

### 3.4 Konfiguration in recomp-ui [F]

- Die Konfiguration liegt überwiegend beim Host.
- recomp-ui speichert INI-Dateien neben der exe, schreibt sie nicht atomar und ohne Schema-Version.
- Tastaturprofile liegen unter AppData bzw. XDG.
- Audio-Einstellungen werden nur gespeichert. Es wird kein Gerät geöffnet.
- Rumble gibt es nicht.

### 3.5 Bewertung

| Aspekt | Bewertung |
|---|---|
| Wiederverwendbar ohne Änderung | Runtime-UI-Modell, Theme, Profilkonzept, CLI-Parser, `relaunch_exe` |
| Nur mit Patch oder Fork wiederverwendbar | Launcher: GL-Pfad durch ein ImGui-Backend für wgpu ersetzen |
| Nicht wiederverwendbar | Web-Build: blockierende Schleifen, Threads, Starten von `curl`, GL 3.3 |
| Stabilität der Schnittstelle | niedrig, keine ABI-Version → **Commit pinnen, vendoren, eigene dünne Adapterschicht** |

---

## 4. Architektur von ps2-web-recomp

### 4.1 Überblick [F]

- **EE:** wird statisch nach C++ recompiliert (`games/<serial>/generated/`, nicht im Repo).
- **IOP:** Interpreter plus HLE. Er läuft synchron im EE-Thread: `sync_iop` → `iop::run`, `system.cpp:~466`.
- **VU0/VU1:** Interpreter plus AOT. VU1 läuft optional in einem eigenen Thread (`start_vu_thread`, `run_vu_thread`; abschaltbar mit `PS2_NO_VU_THREAD`).
- **GS:** emuliert auf WGSL-Compute-Shadern über wgpu-native nativ bzw. Dawn im Web.
- **Hosts:**
  - `host/window.cpp`: nativ mit SDL2.
  - `host/web.cpp`: Emscripten.
  - `host/main.cpp`: CLI und Programmstart.

### 4.2 Öffentliche Runtime-API (`runtime/include/ps2/system.hpp`) [F]

Die API ist flach und global, ohne Objekte:

- **Zustand und Lebenszyklus:** `g_cpu`, `g_options` (struct `Options`: `on_vblank`, `memcard_path`, `widescreen`, `pal`, `presses`, `vu_record_dir`, `interpret` …), `load_elf`, `boot`, `run`, `halt`, `save_state`, `load_state`, `frame_count`.
- **Fenster und Grafik:** `WindowTarget{Kind: X11, Wayland, Canvas, Metal, Windows}`, `attach_window`, `resize_window`, `present_frame`, `init_graphics`, `start_render_thread`, `post_present`, `render_pending`, `wait_render_work`, `wake_render_thread`, `copy_frame`.
- **Pads:** `set_pad_buttons`, `set_pad_axis`, `set_pad_pressure`, `set_pad_connected` für 2 Ports; `pad_rumble` als Rückkanal.
- **Audio:** `set_audio_sink`, eine einzige Stereo-Senke.
- **Video:** `set_video_options` / `video_options` (`system.cpp:265-266`), ein atomares Flag-Wort. Bit 1 schaltet die Kantenglättung (`blit.wgsl:83`).
- **Fehlt:** eine globale Reset- oder Teardown-API. Ebenso fehlt eine Pause-API.

### 4.3 Wichtige interne Mechanismen [F]

| Mechanismus | Ort | Bedeutung für die UI |
|---|---|---|
| `preempt()` | `system.cpp:241-245` | liefert true bei `g_halted`, `g_state_request`, `g_state_operation` oder `kernel::must_unwind()` → recompilierter Code springt zurück zur Hauptschleife |
| `request_state_operation(loading, path, complete)` | `system.cpp:256-263` | Speichern oder Laden an einem sicheren Punkt, ausgeführt oben in der `run()`-Schleife (495-525); das Web nutzt es für Quick-Save und Quick-Load |
| `vblank()` | `system.cpp:165-181` | ruft `g_options.on_vblank` auf dem Emulationsthread auf; dort setzt der native Host das Pacing um |
| `machine_state` | `system.cpp:~272`, `kStateVersion = 8` | Savestates sind schon versioniert |
| `boot()` | `system.cpp:476-493` | `hw::reset`, `kernel::reset`, `iop::reset`; `hw::reset` löscht den EE-RAM nicht (`hw.cpp`, `reset()`) |
| `render_pending()` | `gs.cpp:~1215-1270` | arbeitet die Render-Queue **auf dem Host-Hauptthread** ab, einschließlich `kPresent` → `gpu::present` |
| `post_present` | `gs.cpp` | blockiert, wenn mehr als 2 Presents ausstehen (Gegendruck) |
| GPU-Globale | `gpu.cpp:67-68` (`g_device`, `g_queue`), `g_surface`, `g_surface_format` | ein einziges Device; ein Overlay kann es mitbenutzen |
| Present-Modus | `gpu.cpp:~1790` | bevorzugt Immediate, dann Mailbox, sonst Fifo → **VSync ist praktisch aus** |
| Surface | `gpu.cpp:1730` `configure_surface()`, `:1742` `attach_surface()` (mit HWND-Zweig), `:1848` `resize_surface()` | für Fenstermodus und VSync |
| `present()` | `gpu.cpp:1857` | Display-Compute in `g_scratch`, dann `submit(target)` (`:955`), dann **ein** Render-Pass (Clear + `g_blit`-Dreieck, Seitenverhältnis-Viewport aus `widescreen`), dann `wgpuQueueSubmit` und Present |
| SPU2 | `spu2.cpp:586` `set_sink`, `:270` `PS2_SPU2_MUTE=music\|voices` | Stimmen und Core-Eingang (ADMA) sind intern getrennt; das ist nur ein Debug-Schalter |
| Memcard | `sio2.cpp`, `flush_cards` bei VBlank (`:333`), Callback `on_memcard_saved` | Ziel der Saves über `g_options.memcard_path` |

### 4.4 Nativer Host [F]

- **`host/main.cpp`:**
  - `argv[1]` ist die ELF.
  - Optionen: `--disc`, `--memcard`, `--window`, `--fullscreen`, `--widescreen`, `--patches`, `--ntsc` / `--pal`, `--press`, `--axis`, `--frames`, `--save-state`, `--load-state` u. a.
  - `open_window` läuft vor dem Boot. Die Lambda `emulate` führt `load_elf`, `boot` und `run` aus und wird im Fenstermodus an `run_window(emulate)` übergeben.
  - `learn_in_game_folder()` zeichnet neue Einsprungpunkte und VU-Programme auf.
- **`host/window.cpp`:**
  - `open_window`: SDL2-Fenster, unter Apple mit Metal-Flag.
  - `run_window`: `init_graphics` → `attach_gpu` → Emulations-`std::thread` → VU-Thread. Die Hauptschleife besteht aus `poll()` und `render_pending` (`~463-466`).
  - `poll()`: SDL_QUIT → `halt`, F11 für Vollbild, Größenänderung → `resize_window`, Hotplug von Controllern.
  - Feste Tastentabelle `kKeys` und feste SDL-GameController-Tabelle: **keine Neubelegung, keine Deadzone**. Rumble über `pad_rumble`.
  - `pace()`: drosselt über die Audio-Queue (> 80 ms) oder auf 60 Hz. `queue_audio` nutzt die SDL-Queue mit 48 kHz.
  - `show_speed` schreibt fps, CPU, GPU und RAM in den Fenstertitel.

### 4.5 Build [F]

- `CMakeLists.txt`: `ps2run` (`host/main.cpp`) bekommt `PS2_WINDOW` und SDL2 nur, wenn SDL2 gefunden wird und nicht für Emscripten gebaut wird.
- `ps2web` ist ein eigenes Target mit exportierten `ps2web_*`-Funktionen. Die Web-Steuer-API liegt in `web.cpp:340-381`.
- **Folge:** Eine UI, die nur an `ps2run` + `PS2_WINDOW` gelinkt wird, berührt den Web-Build nicht.

### 4.6 Umgebungsvariablen [F]

Relevant für die UI:

- `PS2_SCALE` (1–3, wird beim Initialisieren gelesen)
- `PS2_GPU_BACKEND`
- `PS2_GPU_LOW_POWER`
- `PS2_NO_DEINTERLACE`
- `PS2_ONE_THREAD`
- `PS2_NO_VU_THREAD`
- `PS2_TIME`
- `PS2_SPU2_MUTE`

Dazu kommen zahlreiche Trace-Variablen.

---

## 5. Analyse der Referenzintegration (ToyStory2Recomp / psxrecomp)

**Nur Konzepte.** Beide Repositories stehen unter PolyForm Noncommercial. Es wird kein Code übernommen.

| Thema | Lösung in psxrecomp/TS2 [F] | Übertragbar auf ps2-web-recomp? |
|---|---|---|
| Threading | Gast läuft auf dem **Hauptthread** | **Nein, direkt nicht übertragbar.** Bei uns läuft die Emulation in einem eigenen Thread, Render und Events auf dem Hauptthread. |
| Pause | `host_pause_loop()` (`main.cpp:8282`) im VBlank-Hook: Audio pausiert, Events werden abgefragt, das letzte Bild wird präsentiert, `SDL_Delay`. Beim Fortsetzen: Pacing-Reset, Audio-Resync, Input-Guard | **Konzept ja.** Bei uns blockiert der Emulationsthread, der Hauptthread zeichnet weiter (Abschnitt 11). |
| Launcher | eigenes GL-Fenster, wird **vor** dem Spielfenster zerstört; `preserve_sdl(1)` | nur bei Variante B relevant |
| Menü im Spiel | ABI `PsxMenuHost` / `PsxMenuProvider` (`psx_menu_host.h`), Hooks in `host_overlay.h`: verschachteltes Pause-Push/Pop, Input-Senke zuerst, `ui_capture` (das Spiel sieht das Pad als losgelassen), Zeichen-Callback vor dem Swap (nur GL), Live-Apply mit Restart-Bits | **Konzept sehr gut übertragbar.** Eigene Implementierung nötig. |
| Vulkan-Pfad | **kein Overlay** im Vulkan-Renderer | Warnsignal: das Overlay im nicht-GL-Pfad ist Neuland, bei uns aber dank ImGui-wgpu machbar |
| TS2 konkret | Der Standard-Provider von recomp-ui lehnt Single-Disc-Titel ab (`psx_menu_provider.cpp:163-171`) → **TS2 hat kein recomp-ui-Menü im Spiel** | Die Referenz zeigt nur den Launcher, nicht das Pause-Menü. |
| Einstellungen | `game.toml` < `settings.toml` (neben der exe; bei Parse-Fehler umbenannt in `.bad`) < CLI/Env | **Konzept übernehmen**, ergänzt um Versionierung und atomares Schreiben |
| Mods | Paket- und Feature-Manifeste, `mods/bundled` + `mods/installed`, `state.toml`, kompilierte Plugins werden per Manifest-ID zugeordnet, Hook-Sites stehen in `game.toml` | Konzept als Vorlage für Abschnitt 15 |
| Zurück zum Launcher | an Netplay- und Lobby-Code gebunden (`soft_return_lobby`); für Builds ohne Netplay **offen** | Bei uns Neustart des Prozesses empfohlen |
| Restart-Einstellungen | `RELAUNCH` startet die exe neu | übernehmen |
| SDL | psxrecomp master: standardmäßig SDL3 ≥ 3.4, SDL2 als Fallback | Bei uns bleibt SDL2 (keine Migration, Vorgabe) |

**Erkenntnis:** Die Referenz beweist, dass das Launcher-Konzept funktioniert. Sie beweist **nicht**, dass ein Pause-Menü mit recomp-ui auf einem Nicht-GL-Renderer funktioniert. Diesen Teil müssen wir selbst lösen.

---

## 6. SDL-Kompatibilität

| Punkt | Befund |
|---|---|
| SDL-Version | [F] ps2-web-recomp nutzt SDL2 2.32.10. recomp-ui unterstützt SDL2 oder SDL3, und beim Einbinden ist SDL2 voreingestellt (`RECOMP_UI_SDL3=OFF`). Das PS2-Profil nennt SDL3, „preserves the SDL2 fallback“ (README in `src/consoles/ps2/`). → **kompatibel ohne Migration** |
| ImGui-Plattform-Backend | [F] `imgui_impl_sdl2` ist in recomp-ui vendored |
| Fenster-Erzeugung | [F] Unser Fenster wird ohne `SDL_WINDOW_OPENGL` erstellt, unter Apple mit Metal-Flag. Der Launcher von recomp-ui verlangt auf einem geliehenen Fenster `SDL_WINDOW_OPENGL` (`launcher_platform_sdl2.c:184-185`). → **Konflikt bei Variante A** |
| SDL-Subsysteme | [A] Beide initialisieren VIDEO, GAMECONTROLLER und AUDIO. Mit `set_preserve_sdl(1)` lässt der Launcher SDL beim Beenden aktiv. |
| SDL3-Migration | **nicht Teil dieses Vorhabens** (Vorgabe). Die Architektur soll so gekapselt werden, dass sie später möglich bleibt: SDL-Aufrufe nur in `host/` und im UI-Modul. |
| [O] | Läuft die SDL2-Variante von recomp-ui master noch fehlerfrei? Die Hauptentwicklung läuft auf SDL3, und es gibt keine CI. → Kompilierprobe in M1 |

---

## 7. Rendering-Kompatibilität

### 7.1 Ausgangslage [F]

- ps2-web-recomp verwendet ausschließlich wgpu: ein `WGPUDevice` und eine Surface, Present auf dem Hauptthread.
- Der recomp-ui-Launcher verwendet OpenGL 3.3.
- Die recomp-ui-Runtime-UI ist neutral; sie erzeugt nur ImGui-Zeichenlisten.

### 7.2 Optionen

| Option | Beschreibung | Bewertung |
|---|---|---|
| R1: ImGui über wgpu | `imgui_impl_wgpu` (offizielles ImGui-Backend) auf `g_device` / `g_queue` / `g_surface_format`; gezeichnet im vorhandenen Render-Pass in `present()` nach dem Blit (LoadOp bleibt) oder in einem zweiten Pass mit `LoadOp_Load` | **empfohlen**: ein Grafikstack, gleiche Backends (Vulkan, DX12, Metal) |
| R2: Zweiter GL-Kontext | Launcher in eigenem GL-Fenster vor dem Spiel (wie bei psxrecomp) | schnell, aber zusätzliche GL-Abhängigkeit, Fensterwechsel, unter macOS veraltet |
| R3: Software-Rasterung | `render_argb8888` → Textur-Upload → Blit | ohne neue Grafik-Abhängigkeit, aber langsam und unscharf; nur als Notlösung |

### 7.3 Risiken bei R1

- [O] **API-Version:** `imgui_impl_wgpu` aus ImGui 1.91.9b muss zur API von wgpu-native v29 passen. Die webgpu.h-API hat sich 2024–2025 mehrfach geändert (`WGPUStringView`, Callback-Infos, `WGPUSurfaceTexture`-Status). ImGui-Backends unterstützen „Dawn“ und „wgpu-native“ per Define, aber die Versionen müssen zueinander passen. → **Prototyp in M1 ist die Schlüssel-Entscheidung des Projekts.**
- [A] **Formate:** Das Surface-Format (`g_surface_format`, meist BGRA8Unorm oder BGRA8UnormSrgb) muss an `ImGui_ImplWGPU_InitInfo.RenderTargetFormat` übergeben werden. Ob es sRGB ist, beeinflusst die Farben der UI.
- [A] **Neue Seams:** Für die Overlay-Einbindung braucht die Runtime drei kleine Schnittstellen:
  1. Zugriff auf Device, Queue und Surface-Format;
  2. einen Overlay-Callback `void(*)(WGPURenderPassEncoder, uint32_t w, uint32_t h)`, aufgerufen in `present()`;
  3. `present_last_frame()`, also nur den Blit des letzten Display-Puffers plus Overlay, für die Pause.

  Das sind Änderungen am Runtime-Code und gehören zur Implementierung (nicht in dieser Phase).
- [F] **Vor dem Boot:** Ein Hauptmenü vor dem Boot braucht ein initialisiertes Device ohne laufendes Spiel. `init_graphics` / `attach_window` laufen heute in `run_window` vor dem Emulationsthread.
- [A] Damit lässt sich das Menü vor dem Start auf derselben Surface zeichnen. Dafür ist eine eigene Präsentationsfunktion „nur UI“ nötig (Clear + ImGui), denn `present()` setzt Display-Daten voraus.

---

## 8. Fenster- und Event-Verwaltung

- [F] Ein Fenster, erstellt in `open_window`. Die Events laufen in `poll()` auf dem Hauptthread.
- [A] **Empfehlung: ein Fenster für den gesamten Lebenszyklus.** Launcher, Spiel und Pause teilen sich dasselbe SDL-Fenster und dieselbe wgpu-Surface. Es gibt keinen Fensterwechsel wie bei psxrecomp, kein Flackern und keine neue Surface.

Neue **Event-Weiterleitung** im Host, als Zielbild:

```
SDL_PollEvent
  ├─ Fenster-Events (Quit, Resize, Fokus, F11)    → immer an den Host
  ├─ Hotplug von Controllern                      → immer an den Host (Liste aktualisieren)
  ├─ Menü-Taste (Esc / Start+Select / Guide)      → Host: Pause umschalten
  └─ sonstige Eingaben
        ├─ UI aktiv?  → ImGui_ImplSDL2_ProcessEvent + semantische Eingabe für die Runtime-UI
        │               Spiel-Pads: neutral (losgelassen, Achsen mittig)
        └─ UI inaktiv → bestehende Zuordnung (kKeys / Controller) → set_pad_*
```

- [F] F11 für Vollbild und die Größenänderung (`resize_window`) gibt es bereits. Beide wirken sofort.
- **Fokusverlust:**
  - [A] Optional automatisch pausieren (Einstellung).
  - [O] Soll das standardmäßig an sein?
- Die Menütaste muss konfigurierbar sein:
  - [F] **Esc** ist im aktuellen `kKeys` nicht belegt;
  - [A] trotzdem prüfen, ob ein Spiel sie über die Tastaturzuordnung erwartet.

---

## 9. Threading und Synchronisation

### 9.1 Ist-Zustand [F]

| Thread | Aufgaben |
|---|---|
| Hauptthread (Host) | SDL-Events (`poll`), `render_pending` mit allen wgpu-Aufrufen und Present, Audio-Queue |
| Emulationsthread | EE (recompiliert) + IOP (synchron) + `vblank()` → `on_vblank` (Pacing) |
| VU-Thread (optional) | VU1-Ausführung |

### 9.2 Bewertung für die UI

- [F] ImGui (Kontext, Eingabe, Zeichnen) und wgpu gehören auf **denselben** Thread, und das ist hier schon der Hauptthread. **Ideal: kein zusätzlicher Thread, keine Locks um ImGui.**
- [A] Die Runtime-UI liest Werte über `get_value` und schreibt über `set_value` aus dem Hauptthread. Werte, die die Emulation liest (`g_options.widescreen`, `video_options`, Lautstärke), müssen deshalb atomar sein oder am sicheren Punkt übernommen werden:
  - [F] `video_options` ist bereits atomar.
  - [O] `g_options.widescreen` ist ein einfaches Feld, das pro Present gelesen wird. Eine Datenkonkurrenz ist praktisch harmlos (bool), formal aber eine Data Race → als atomar markieren.
- [A] **Pause:** Der Emulationsthread muss an einem sicheren Punkt blockieren. Der Hauptthread läuft weiter (Events, UI, Present). Der VU-Thread muss leer laufen bzw. auf Arbeit warten.
  - [O] Prüfen, ob `run_vu_thread` ohne neue Arbeit wirklich blockiert und nicht aktiv wartet.
- **Gegendruck beim Present:**
  - [F] `post_present` blockiert, wenn mehr als 2 Presents ausstehen.
  - [A] In der Pause entstehen keine neuen Spiel-Presents, also kein Deadlock. Der Hauptthread muss aber **selbst** Presents auslösen (`present_last_frame`). Sonst bleibt bei Fifo oder auf manchen Treibern das Fenster stehen.

---

## 10. Hauptmenü und Spielstart

### 10.1 Anforderungen

- Einträge: Spielen, Einstellungen, Mods, Über, Beenden.
- Das Spiel startet ohne Kommandozeile.
- Die UI funktioniert, bevor das Spiel initialisiert ist.

### 10.2 Ist-Zustand [F]

- Der Start benötigt `argv[1]` (ELF) und `--disc`.
- `tools/run-wildwildracing.cmd/.ps1` übergibt beides.
- `port.py` erzeugt den nativen Build.

### 10.3 Zielablauf [A]

```
Programmstart
  → Konfiguration laden (Abschnitt 13)
  → SDL init, Fenster öffnen, init_graphics + attach_window   (wie heute, nur früher)
  → falls CLI "Direktstart" (ELF/--disc übergeben, --no-launcher) → wie heute
  → sonst: Hauptmenü-Schleife (Hauptthread): poll → ImGui-Frame → present_ui_only
        Spielen      → Spieldaten prüfen (Disc-Image / ELF vorhanden?) → Emulationsthread starten
        Einstellungen → Dialog (Abschnitt 12), Speichern
        Mods          → Liste (nur Anzeige, Abschnitt 15)
        Über          → Metadaten, Lizenzen, Versionen
        Beenden       → sauber herunterfahren
```

- **Wo liegt das Disc-Image?**
  - [O] Das Spielpaket darf keine Spieldaten enthalten.
  - Beim ersten Start muss der Nutzer das Image wählen: Dateidialog oder Drag-and-drop. Der Pfad wird in der Konfiguration pro Spiel gespeichert.
  - [A] Prüfung des Images: Seriennummer aus `SYSTEM.CNF` mit dem Build vergleichen (die Logik dazu steckt schon in `port.py`).
- **Kein Neustart nötig:**
  - [A] Das Hauptmenü läuft vor dem Boot im selben Prozess, weil `boot()` erst nach der Menüauswahl aufgerufen wird.
  - Dafür muss `run_window` aufgeteilt werden: „Grafik initialisieren“ und „Emulation starten“ getrennt.
- **Dateidialog:**
  - [O] SDL2 hat keinen eingebauten Dateidialog; SDL3 hat einen.
  - Optionen: eine eigene ImGui-Dateiauswahl (plattformneutral) oder native Dialoge per Plattform-Code (Windows `IFileOpenDialog`).
  - Empfehlung: ImGui-Dateiauswahl, denn sie bringt keine neue Abhängigkeit mit.

---

## 11. Pause-Menü

### 11.1 Anforderungen und Lösungen

| Anforderung | Lösung [A], gestützt auf [F] |
|---|---|
| EE, IOP und VU sicher pausieren | Neuer Runtime-Zustand `g_pause_request` (atomar). `preempt()` liefert dann true, der recompilierte Code kehrt zur `run()`-Schleife zurück, und die Schleife wartet auf einer Condition-Variable, bis `resume()` gerufen wird. Der IOP läuft synchron im EE-Thread und steht damit automatisch. Der VU-Thread bekommt keine Arbeit mehr. |
| Spielzeit läuft nicht weiter | [F] Die Spielzeit hängt an den Zyklen. Nur die PS2-RTC (`cdvd.cpp:137`, `cdvdfsv.cpp:67`) liest die Uhr des Hosts. Das ist das Datum für das Spiel, also unkritisch. |
| Audio pausieren | `SDL_PauseAudioDevice(dev, 1)` + `SDL_ClearQueuedAudio`; beim Fortsetzen Pacing-Reset, sonst holt `pace()` „verlorene“ Zeit nach |
| Eingaben nicht doppelt | Event-Weiterleitung (Abschnitt 8): bei aktiver UI werden die Spiel-Pads neutral gesetzt; nach dem Fortsetzen hält ein **Input-Guard** gedrückte Tasten zurück, bis sie losgelassen werden (Konzept aus psxrecomp) |
| Letztes Bild bleibt sichtbar | `present_last_frame()` blittet den letzten Display-Puffer erneut und legt die UI darüber, optional abgedunkelt |
| Fortsetzen ohne Neustart | `resume()` signalisiert die Condition-Variable |
| Einstellungen öffnen | Untermenü der Runtime-UI; Live-Einstellungen wirken sofort, Restart-Einstellungen werden markiert (Abschnitt 12) |
| Zurück zum Hauptmenü | **Phase 1: Prozess-Neustart** (`relaunch_exe` mit Flag `--launcher`), weil keine vollständige Reset-API existiert [F]. Phase 2 (optional, später): echte Runtime-Reset-API (RAM, Scratchpad, alle Subsysteme, GPU-Caches, HLE-Zustand) |
| Sauber beenden | `halt()`, Emulationsthread joinen, Memcard flushen (`flush_cards`), Konfiguration speichern, SDL beenden |

### 11.2 Schneller Prototyp ohne Runtime-Änderung

- [A] In der ersten Stufe kann der Host im eigenen `on_vblank`-Callback blockieren, denn er läuft auf dem Emulationsthread (`system.cpp:165-181`).
- Das ist das Muster von psxrecomp (`host_pause_loop` im VBlank-Hook), übertragen auf zwei Threads.
- Nachteile:
  - Der Haltepunkt liegt mitten in `vblank()`. Für Savestates aus dem Pause-Menü ist er nicht sicher; diese laufen weiterhin über `request_state_operation`.
  - Der VU-Thread kann noch ausstehende Arbeit fertigstellen.
- **Geeignet für M3. Die saubere Lösung folgt in M4.**

### 11.3 Savestates aus dem Pause-Menü

- [F] Es gibt sie schon über `request_state_operation`; das Web nutzt sie.
- [A] Die Runtime-UI-Features `SAVE_STATE` und `LOAD_STATE` lassen sich direkt verbinden.
- Bedingung: Die Operation muss **vor** dem Pausieren angestoßen werden oder während der Pause ausführbar sein. Die Reihenfolge wird im Pause-Zustandsautomaten festgelegt.

---

## 12. Grafik-, Audio- und Eingabeeinstellungen

Klassifizierung (Vorgabe: **nur funktionierende Optionen anbieten**):

- **V** = vorhanden (Code existiert, nur über CLI oder Env)
- **UI** = braucht nur UI
- **RT** = braucht eine Änderung an Runtime oder Host
- **NS** = braucht Neustart
- **LIVE** = sofort änderbar

### 12.1 Grafik

| Option | Stand [F] | Klasse | Bemerkung |
|---|---|---|---|
| Vollbild / Fenster | V: `--fullscreen`, F11 in `poll()` | UI, LIVE | – |
| Fenstergröße | V: `--window`, Resize-Event → `resize_window` | UI, LIVE | – |
| Randloser Vollbildmodus vs. exklusiv | nur `SDL_WINDOW_FULLSCREEN_DESKTOP`? [O] | RT, LIVE | Modus prüfen |
| Monitorwahl | nicht vorhanden | RT, LIVE | `SDL_SetWindowPosition` auf die Display-Bounds |
| Interne Auflösung / Skalierung | V: `PS2_SCALE` 1–3, wird beim Init gelesen | UI, **NS** | live wäre RT mit großem Aufwand (alle Zielpuffer neu anlegen) → zunächst nur mit Neustart |
| Grafik-Backend (Vulkan / DX12 / Metal) | V: `PS2_GPU_BACKEND` | UI, **NS** | nur Backends anbieten, die das System beim Start meldet |
| GPU-Wahl (Low-Power) | V: `PS2_GPU_LOW_POWER` | UI, **NS** | – |
| VSync | Present-Modus fest Immediate > Mailbox > Fifo (`gpu.cpp:~1790`) | RT, LIVE | `configure_surface()` mit neuem Modus aufrufen; nur Modi aus den Surface-Capabilities anbieten |
| FPS-Anzeige | V: `show_speed` → Fenstertitel | UI (+ Overlay-Text), LIVE | als ImGui-Overlay-Ecke |
| Seitenverhältnis 4:3 / 16:9 | V: `--widescreen`, `g_options.widescreen` pro Present | UI, LIVE | Hinweis: echtes Widescreen braucht einen Spielpatch (`--patches`); ohne Patch wird gestreckt → beschriften |
| Kantenglättung (Blit) | V: `video_options` Bit 1 (`blit.wgsl:83`) | UI, LIVE | im Web schon umschaltbar (`shell.html:500`) |
| Deinterlacing | V: `PS2_NO_DEINTERLACE` | UI, **NS** (live: RT, klein) [A] | – |
| Ganzzahlige Skalierung / Pixel-Perfekt | nicht vorhanden | RT, LIVE | Viewport-Berechnung in `submit()` |
| Bildschirmfilter / Shader | nicht vorhanden | **nicht anbieten** (Phase 1) | – |

### 12.2 Audio

| Option | Stand | Klasse | Bemerkung |
|---|---|---|---|
| Gesamtlautstärke | nicht vorhanden; Samples laufen über `queue_audio` | RT (Host), LIVE | Skalierung im Host vor `SDL_QueueAudio` |
| Stumm | nicht vorhanden | RT (Host), LIVE | – |
| Ausgabegerät | Standardgerät | RT (Host), LIVE mit Gerät-Neustart | `SDL_GetNumAudioDevices` / `SDL_OpenAudioDevice(name)` |
| Pause | – | RT (Host), LIVE | Abschnitt 11 |
| Latenz / Puffer | fest: Queue-Grenze 80 ms in `pace()` | RT (Host), LIVE | Grenze konfigurierbar machen (Bereich z. B. 40–200 ms) |
| Musik / Effekte getrennt | [F] SPU2 trennt intern Stimmen und Core-Eingang (ADMA, z. B. Streams); nur Debug (`PS2_SPU2_MUTE`, `spu2.cpp:270`) | **nicht anbieten** | Spiele mischen Musik auch über Stimmen; die Trennung ist nicht verlässlich → Vorgabe „nur wenn technisch trennbar“ ist **nicht erfüllt** |

### 12.3 Eingabe

| Option | Stand [F] | Klasse | Bemerkung |
|---|---|---|---|
| Automatische Erkennung | SDL-GameController + Hotplug in `poll()` | V | – |
| Controller-Auswahl pro Port | fest | RT (Host), LIVE | Zuordnung Gerät → Port 1/2 |
| Neubelegung | feste Tabellen `kKeys` / Controller | RT (Host), LIVE | Mapping-Tabelle aus der Konfiguration; recomp-input-core (MIT, ohne SDL) als Kandidat |
| Analogsticks | über SDL-Achsen → `set_pad_axis` | V | – |
| Deadzones | keine | RT (Host), LIVE | radial, pro Stick |
| Mehrere Pads | 2 Ports in der Runtime | V + UI | Multitap: **nicht anbieten** |
| Hotplug | vorhanden | V | – |
| Vibration | `pad_rumble` → SDL-Rumble | V + UI (Ein/Aus, Stärke) | – |
| Drucksensitive Tasten | `set_pad_pressure` | V | Stufe als Option eher nicht (Phase 2) |
| UI-Navigation | – | neu (UI) | Pad und Tastatur getrennt vom Spiel-Mapping |

**Trennung der drei Eingabeebenen (Pflicht):**

1. **Host-Eingabe**: rohe SDL-Events und Geräteliste.
2. **UI-Eingabe**: semantische Aktionen (oben, unten, OK, zurück, Tab) für `handle_input` bzw. ImGui-Navigation.
3. **Emulierte Pads**: `set_pad_*` je Port.

Der Eingabe-Router (Abschnitt 8) entscheidet pro Frame, welche Ebene Events bekommt.

---

## 13. Konfigurationsverwaltung

### 13.1 Ist-Zustand

- [F] Keine Konfigurationsdatei. Alles läuft über CLI-Argumente und Umgebungsvariablen.
- [F] recomp-ui schreibt INI-Dateien neben die exe, nicht atomar und ohne Version.

### 13.2 Zielkonzept [A]

**Schichten**, später überschreibt früher:

```
eingebaute Defaults  <  global.toml  <  games/<serial>.toml  <  Umgebungsvariablen  <  CLI-Argumente
```

- CLI und Env bleiben **voll kompatibel**. Sie gelten nur für die Sitzung und werden **nicht** zurückgeschrieben.
- Das UI zeigt Werte, die durch CLI oder Env fest vorgegeben sind, als gesperrt an („durch Kommandozeile festgelegt“).

**Format:** TOML oder INI mit Schlüssel `config_version = 1`.

- TOML ist strukturierter. INI ist einfacher und nah an recomp-ui.
- [O] Welche Bibliothek? toml++ ist header-only und MIT, wäre aber eine neue Abhängigkeit. Alternative: ein eigener kleiner INI-Parser ohne Abhängigkeit.
- Empfehlung: **INI ohne neue Abhängigkeit**, versioniert.

**Migration:** Bei `config_version < aktuell` werden Migrationsfunktionen nacheinander ausgeführt. Davor wird eine Sicherung `*.v<N>.bak` angelegt.

**Defekte Datei:** Bei Parse-Fehler wird die Datei in `*.bad` umbenannt (Konzept aus psxrecomp), die Defaults werden geladen, und im Hauptmenü erscheint ein Hinweis. Unbekannte Schlüssel werden beibehalten, nicht gelöscht.

**Atomares Schreiben:** temporäre Datei, dann `fsync`, dann umbenennen.

- Windows: `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.
- POSIX: `rename`.
- recomp-persistence-core (MIT) kann das, benötigt aber ZLIB → [O] eigene Implementierung mit ca. 50 Zeilen ist wahrscheinlich einfacher.

**Speicherorte:**

| Plattform | Standard | Portabel |
|---|---|---|
| Windows | `%APPDATA%\<Hersteller>\<Spiel>\` (Konfiguration), `%LOCALAPPDATA%` für Caches | Datei `portable.txt` neben der exe → alles in `.\user\` |
| Linux | `$XDG_CONFIG_HOME/<spiel>/`, `$XDG_DATA_HOME/<spiel>/` (Saves) | wie Windows |
| macOS | `~/Library/Application Support/<Spiel>/` | wie Windows (nur außerhalb des .app-Bundles sinnvoll) |
| Web | unverändert (IndexedDB über die Shell) | – |

[A] `SDL_GetPrefPath(org, app)` liefert die richtigen Pfade unter Windows, Linux und macOS. Damit braucht es keinen eigenen Plattform-Code.

**Global vs. pro Spiel:**

- Global: Geräte, Audioausgang, Fenster und Backend.
- Pro Spiel: Disc-Pfad, Widescreen, Patches, Tastenbelegung (optional als globales Profil mit Überschreibung pro Spiel), Mods.

**Saves:**

- Memcard-Pfad (`g_options.memcard_path`) und Savestates werden in den Datenordner des Spiels verlegt.
- [O] **Migration bestehender Saves** aus dem Spielordner (`games/<serial>/`) beim ersten Start: kopieren, nicht verschieben.

---

## 14. Spielmetadaten und Branding

**Ziel:** eigenständige Pakete, z. B. `WildWildRacing.exe` mit eigenem Titel, Icon, Logos, eigener Konfiguration, eigenen Saves, Mods und Version, auf Basis einer gemeinsamen Framework-Runtime.

### 14.1 Metadaten [A]

`port.py` kennt schon Seriennummer, Titel und SYSTEM.CNF und erzeugt zusätzlich ein Manifest `game.toml` / `game.ini`:

```
[game]
serial      = SLUS_201.08
title       = Wild Wild Racing
region      = NTSC-U
id          = wildwildracing          ; Ordnername für Konfiguration und Saves
version     = 0.1.0                   ; Version des Ports, nicht des Spiels
[framework]
min_version = 0.x
[branding]
icon        = branding/icon.png
logo        = branding/logo.png
background  = branding/background.png
accent      = #d04020
[disc]
expected_serial = SLUS_201.08
sha1            = <optional, zur Verifikation des Images>
```

### 14.2 Einbindung [A]

- Titel und Icon: `SDL_SetWindowTitle`, `SDL_SetWindowIcon`.
- Unter Windows zusätzlich eine `.rc`-Ressource (Icon, VERSIONINFO) zur Build-Zeit. Das CMake-Target bekommt dafür einen Namen pro Spiel.
- recomp-ui `RecompLauncherCGameInfo` passt gut zu diesen Metadaten: `has_*`-Flags, Titel, Version und Provider.

### 14.3 Rechtliches [O]

- **Branding-Grafiken dürfen keine Originalgrafiken des Spiels sein**, wenn sie im öffentlichen Repo liegen (Vorgabe: keine Original-Spieldaten veröffentlichen).
- Möglichkeiten: neutrale Platzhalter, eigene Grafiken, oder Grafiken, die zur Laufzeit lokal aus der Disc extrahiert und nicht verteilt werden.
- Der Spielname als Bezeichnung des Ports ist vermutlich unkritisch, wenn der Port nicht als offizielles Produkt auftritt. Das ist aber keine Rechtsberatung.

### 14.4 Repository-Trennung [A]

- **Framework-Repo** (ps2-web-recomp): Runtime, Host, optionales UI-Modul, Tools.
- **Spiel-Repo**: nur Manifest, Patches (PNACH), Branding (eigene Grafiken), Konfigurations-Defaults und Build-Skript, das das Framework als Submodule oder per Versions-Pin einbindet.
  - **Kein generierter Code und keine Spieldaten.** Der Nutzer erzeugt beides lokal mit `port.py` aus seiner eigenen Disc.
- [O] Damit kann eine Spiel-exe nur lokal gebaut werden; vorgebaute Pakete mit generiertem Code sind ausgeschlossen. Das ist eine bewusste Einschränkung, die mit der Publikationsregel übereinstimmt. Soll das Paket einen „Ersteinrichtungs-Assistenten“ enthalten (Disc wählen → `port.py` → Build)? Dafür wäre ein Compiler beim Nutzer nötig. **Klärungsbedarf.**

---

## 15. Vorbereitung eines Mod-Systems

Vorgabe: nur vorbereiten. Die Mod-UI wird vom technischen Mod-System getrennt.

| Mod-Art | Technischer Stand [F]/[A] | Vorbereitung |
|---|---|---|
| PNACH-Patches | [F] `--patches` existiert (Widescreen-Patch u. a.) | im Manifest als Mod-Typ `pnach`; aktivieren und deaktivieren pro Spiel |
| Metadaten | – | `mod.toml`: id, name, version, author, game_serial, game_version, requires, conflicts, type |
| Aktivieren / Deaktivieren | – | `mods/state.toml` (Konzept aus psxrecomp), Laden beim Boot → Neustart nötig |
| Abhängigkeiten | – | topologische Sortierung, Fehler bei Zyklen oder fehlenden Mods (recomp-mod-core, MIT, als Kandidat) |
| Versionsabhängigkeit | – | `game_serial` + Port-`version`; bei Unterschied ein Warnhinweis |
| Hooks | [A] Durch die statische Recompilierung sind Hooks Funktionsersetzungen zur Build-Zeit. Laufzeit-Hooks bräuchten eine Indirektion im generierten Code. | Hook-Sites im Spiel-Manifest deklarieren (Konzept aus psxrecomp); **Phase 2+** |
| Widescreen | [F] Patch plus `g_options.widescreen` | als vorinstallierte PNACH-Mod mit gekoppelter Einstellung |
| Intro überspringen | [A] PNACH-Patch des Spiels | PNACH-Mod |
| HD-Texturen | [A] Dafür müsste der GS-Textur-Upload anhand eines Hashes ersetzt werden; im GS-Compute-Pfad nicht vorgesehen | **nicht anbieten**; Architekturhinweis in Phase 3+ |
| RetroAchievements | [A] braucht rcheevos (MIT), Speicherzugriff (`g_ram`) und Hash-Identifikation der Disc; Netzwerk; Richtlinien für Hardcore-Modus (keine Savestates) | **nicht anbieten**; Schnittstelle „Speicher pro Frame lesen“ nur vormerken |

Trennung:

- `ps2mods` (Bibliothek, ohne UI): Manifeste lesen, Zustand, Auflösung, Liste der aktiven Patches → an `g_options` bzw. das Patch-Laden.
- `ps2ui`: zeigt die Liste über `RecompLauncherCModProvider`. Die UI liefert recomp-ui, die Daten liefert `ps2mods`.
- `RECOMP_UI_ENABLE_MODS` bleibt OFF, bis `ps2mods` existiert.

---

## 16. Plattformkompatibilität

| Plattform | Priorität | Stand Runtime [F] | UI-Variante C [A] | Risiken |
|---|---|---|---|---|
| Windows x86-64 | **1** | läuft (Vulkan, DX12), 60 fps | ImGui-sdl2 + ImGui-wgpu, Vulkan/DX12 | Version von `imgui_impl_wgpu` vs. wgpu-native v29 [O]; clang/MSVC-ABI statt MinGW bei recomp-ui [O] |
| Linux x86-64 | 2 | SDL2 + wgpu, X11/Wayland-Zweig in `WindowTarget` | gleich | Wayland: Fenstericon und Dekoration; nicht getestet in dieser Analyse |
| macOS Intel / Apple Silicon | 3 | Metal-Zweig in `open_window` / `WindowTarget::Metal` | gleich (Metal über wgpu) | Bei Variante B wäre GL veraltet → ein Argument gegen B. Signierung und Notarisierung von Paketen [O] |
| Web (Emscripten) | unverändert | `ps2web`, eigene HTML-Shell | **nicht betroffen**: Das UI-Modul wird nicht gelinkt | Regressionsprüfung, dass der Web-Build weiter baut (CI/Probebuild) |
| Headless | unverändert | `ps2run` ohne `PS2_WINDOW` | **nicht betroffen** | – |
| Steam Deck | **zurückgestellt** | – | – | **nicht getestet, keine Arbeiten** (Vorgabe) |

**Optionalität [A]:**

- CMake-Option `PS2_UI` (Standard: ON, wenn `PS2_WINDOW` aktiv ist; OFF für Web und Headless).
- Das UI-Modul ist eine statische Bibliothek `ps2ui`, die nur an `ps2run` gelinkt wird.
- In der Runtime selbst gibt es **keine** UI-Abhängigkeit. Die neuen Seams (Overlay-Callback, Pause, `present_last_frame`) sind neutrale C++-Funktionen ohne ImGui-Bezug.

---

## 17. Architekturvarianten und Vergleichsmatrix

### Variante A: recomp-ui vollständig übernehmen (Launcher + Runtime-UI), GL-Pfad unverändert

- Der Launcher läuft im GL-Kontext, das Spiel auf wgpu.
- Gleiches Fenster? Unmöglich: `SDL_WINDOW_OPENGL` wird verlangt, und GL + Vulkan/DX12-Surface auf demselben Fenster ist nicht portabel.
- → praktisch identisch mit B oder nicht umsetzbar. **Verworfen**, nur der Vollständigkeit halber.

### Variante B: GL-Launcher in eigenem Fenster vor dem Spiel + eigenes Pause-Menü (Muster von psxrecomp)

- Der recomp-ui-Launcher (GL) läuft unverändert in einem eigenen Fenster, mit `preserve_sdl(1)`.
- Bei LAUNCH wird das Fenster zerstört, dann das wgpu-Fenster erstellt und das Spiel gestartet.
- Das Pause-Menü verwendet die recomp-ui-Runtime-UI über ImGui-wgpu (wie C), weil das GL-Overlay mit wgpu nicht geht.
- Folge: **zwei** ImGui-Renderer-Backends (opengl3 + wgpu) und zwei Grafik-APIs im Prozess.

### Variante C: Teil-Wiederverwendung auf wgpu (empfohlen)

- Ein Fenster, ein wgpu-Device.
- ImGui (vendored aus recomp-ui oder separat, gleiche Version) mit `imgui_impl_sdl2` + `imgui_impl_wgpu`.
- Pause-Menü: recomp-ui-Runtime-UI-Modell + `render_imgui`.
- Hauptmenü: **eigener schlanker Launcher** auf derselben ImGui-Instanz, mit Theme, Profil (`ps2_profile.h`), Layout-Ideen und `RecompLauncherCGameInfo`-Datenmodell aus recomp-ui. Alternativ C': Launcher von recomp-ui durch einen Patch von GL auf ein austauschbares Renderer-Backend umstellen (ca. 10 GL-Aufrufstellen + `launcher_gl.c` + Plattformdateien) und den Patch upstream anbieten.

### Variante D: Komplett eigene UI ohne recomp-ui

- ImGui + wgpu wie C, aber Menümodell, Theme und Launcher vollständig selbst geschrieben.
- Unabhängig von der instabilen recomp-ui-API, aber ohne Synergien mit dem Ökosystem (Profile, gemeinsames Aussehen, spätere Mod-UI).

### Variante E: UI als HTML/Web-Technik (WebView) – kurz bewertet

- WebView2 / WKWebView / WebKitGTK als Overlay.
- Für das Web wäre die vorhandene Shell wiederverwendbar.
- Nativ schwer (Überlagerung mit der wgpu-Surface, drei Plattform-Backends, große Abhängigkeit). **Verworfen.**

### Vergleichsmatrix

Bewertung 1 (schlecht) bis 5 (gut); Gewichtung in Klammern:

| Kriterium | A | B | **C** | C' | D |
|---|---|---|---|---|---|
| Ein Grafikstack / keine GL-Abhängigkeit (×3) | 1 | 2 | **5** | 5 | 5 |
| Wiederverwendung recomp-ui (×2) | 5 | 4 | **3** | 4 | 1 |
| Implementierungsaufwand, hoch = wenig (×2) | 1 | 4 | **3** | 2 | 2 |
| Wartbarkeit bei Änderungen von recomp-ui (×2) | 1 | 2 | **4** | 2 | 5 |
| macOS-Tauglichkeit (×2) | 1 | 2 | **5** | 5 | 5 |
| Ein Fenster, kein Flackern beim Start (×1) | 1 | 2 | **5** | 5 | 5 |
| Pause-Menü möglich (×3) | 1 | 4 | **4** | 4 | 4 |
| Web und Headless unberührt (×3) | 4 | 5 | **5** | 5 | 5 |
| Upstream-Synergie (×1) | 3 | 3 | **3** | 5 | 1 |
| **Summe (gewichtet)** | **38** | **62** | **80** | **78** | **74** |

Kurzbegründung:

- **C gewinnt**, weil es den einzigen harten technischen Konflikt (GL vs. wgpu) vermeidet und trotzdem das Wertvollste von recomp-ui nutzt: Runtime-UI-Modell, Profil, Theme, Datenstrukturen.
- **C'** ist eine sinnvolle **spätere Ausbaustufe**, wenn der Upstream-Patch angenommen wird.
- **B** ist der schnellste Weg zu einem sichtbaren Hauptmenü. Es eignet sich als **Rückfallstrategie**, falls `imgui_impl_wgpu` mit wgpu-native v29 nicht zum Laufen kommt (M1).

---

## 18. Empfohlene Zielarchitektur

```mermaid
flowchart TB
    subgraph PKG["Spielpaket (z. B. WildWildRacing)"]
        MAN["game.ini / Manifest<br/>Titel, Serial, Version, Branding"]
        BR["Branding (eigene Grafiken)<br/>Icon, Logo, Hintergrund"]
        MODS["mods/ (PNACH, mod.toml)"]
        GEN["generierter EE/VU-Code<br/>(lokal erzeugt, nie veröffentlicht)"]
    end

    subgraph HOST["ps2run · nativer Host (SDL2) · Hauptthread"]
        EV["SDL-Eventschleife<br/>window.cpp poll()"]
        IR["Eingabe-Router<br/>Host / UI / emulierte Pads"]
        AUD["Audio-Ausgabe<br/>SDL-Queue, Lautstärke, Pause"]
        LC["Lebenszyklus-Zustandsautomat<br/>Launcher → Spiel → Pause → Relaunch/Exit"]
        subgraph UI["ps2ui (optional, PS2_UI=ON)"]
            LAU["Launcher<br/>Spielen · Einstellungen · Mods · Über · Beenden"]
            RUI["recomp-ui Runtime-UI-Modell<br/>render_imgui (vendored, gepinnt)"]
            IMG["Dear ImGui 1.91.9b<br/>imgui_impl_sdl2 + imgui_impl_wgpu"]
        end
        RP["render_pending()<br/>wgpu-Aufrufe + Present"]
    end

    subgraph RT["Runtime (libps2, unverändert UI-frei)"]
        EMU["Emulationsthread<br/>EE (recompiliert) + IOP (synchron)<br/>preempt()/Pause-Safe-Point"]
        VU["VU1-Thread (optional)"]
        GS["GS Render-Queue"]
        GPU["gpu.cpp: g_device/g_queue/g_surface<br/>present() + Overlay-Hook<br/>present_last_frame()"]
        SPU["SPU2 → Audio-Sink"]
        PAD["Pad-API set_pad_* / pad_rumble"]
    end

    subgraph CFG["Konfiguration / Persistenz"]
        LAY["Defaults < global.ini < games/serial.ini < Env < CLI"]
        ATO["atomares Schreiben, config_version, .bad-Fallback"]
        SAV["Saves/Memcards/States<br/>SDL_GetPrefPath oder portable"]
        PM["ps2mods (ohne UI)<br/>Manifeste, Abhängigkeiten, state"]
    end

    MAN --> LC
    BR --> LAU
    MODS --> PM
    GEN --> EMU
    EV --> IR
    IR -->|UI aktiv| IMG
    IR -->|Spiel aktiv| PAD
    IMG --> LAU
    IMG --> RUI
    LC --> LAU
    LC -->|start / pause / resume / halt| EMU
    EMU --> GS
    EMU --> VU
    GS --> RP
    RP --> GPU
    IMG -->|Zeichenlisten via Overlay-Hook| GPU
    SPU --> AUD
    PAD -.->|Rumble| EV
    LAU --> LAY
    RUI --> LAY
    LAY --> ATO
    EMU --> SAV
    PM --> LAU
    PM -->|aktive Patches| EMU
```

### Kernaussagen

1. **Ein Prozess, ein Fenster, ein wgpu-Device.** Die UI wird im vorhandenen Render-Pass auf dem Hauptthread gezeichnet.
2. **Die Runtime bleibt UI-frei.** Neu sind nur neutrale Seams:
   - `gpu::set_overlay_callback(fn, user)`;
   - `gpu::device()` / `queue()` / `surface_format()`;
   - `gpu::present_last_frame()` und `gpu::present_clear()` (vor dem Boot);
   - `ps2::request_pause()` / `resume()` / `is_paused()` am sicheren Punkt in `run()`;
   - Teilung von `run_window` in Init und Start.
3. **ps2ui ist eine optionale statische Bibliothek** (CMake `PS2_UI`). Sie wird nur an `ps2run` mit `PS2_WINDOW` gelinkt. Web und Headless bleiben unverändert.
4. **recomp-ui wird gepinnt und vendored**, entweder als Unterordner `third_party/recomp-ui` mit fester Commit-ID oder als Git-Submodule. Eine dünne Adapterschicht (`ps2ui/recomp_adapter.cpp`) kapselt alle recomp-ui-Aufrufe, damit API-Änderungen nur eine Datei treffen.
5. **„Zurück zum Hauptmenü“ = Prozess-Neustart** mit `--launcher`. Eine echte Reset-API ist ein späteres, eigenes Vorhaben.
6. **Die Konfiguration ist geschichtet und versioniert.** CLI und Env bleiben kompatibel und haben Vorrang.
7. **Lizenz:** Nur MIT-Komponenten. Notices für recomp-ui (MIT), Schriften (OFL-1.1) und OpenMoji (CC BY-SA 4.0, nur wenn genutzt) kommen in `THIRD_PARTY_NOTICES`. Kein Code aus psxrecomp, TS2 oder recomp-image-core.

---

## 19. Implementierungsroadmap und Aufwandsschätzung

Die Reihenfolge folgt den Abhängigkeiten:

- Zuerst wird das größte technische Risiko (ImGui über wgpu) ausgeräumt.
- Dann folgen die Seams in der Runtime, das Pause-Menü (der höchste Nutzerwert im Spiel), Konfiguration, Einstellungen und das Hauptmenü.
- Packaging und Mods kommen zum Schluss.

Aufwand in Personentagen (PT), Spanne optimistisch–pessimistisch.

### M0: Vorbereitung und Entscheidungen

| Feld | Inhalt |
|---|---|
| Ziel | offene Fragen klären, recomp-ui-Pin festlegen, Branch anlegen |
| Komponenten | Repo-Struktur, `third_party/`, CMake-Option `PS2_UI` (noch leer) |
| Aufgaben | Commit von recomp-ui wählen (master `0e41fc2` oder neuer); Vendoring-Methode festlegen; Lizenz-Notices vorbereiten; offene Fragen aus Abschnitt 20 mit dem Auftraggeber klären |
| Voraussetzungen | Freigabe dieses Berichts |
| Risiken | gering |
| Aufwand | 1–2 PT |
| Teststrategie | Der bestehende Windows-Build baut unverändert, mit `PS2_UI=OFF` und ON (leer) |
| Abnahmekriterien | Build grün; Entscheidungsprotokoll im Repo |
| Rückfallstrategie | – |

### M1: Prototyp ImGui über wgpu (Schlüssel-Meilenstein)

| Feld | Inhalt |
|---|---|
| Ziel | Nachweis, dass `imgui_impl_wgpu` mit wgpu-native v29 auf Vulkan und DX12 im vorhandenen Render-Pass zeichnet |
| Komponenten | ImGui 1.91.9b (aus recomp-ui), `imgui_impl_wgpu`, `imgui_impl_sdl2`; Overlay-Hook in `gpu.cpp` |
| Aufgaben | Seam `set_overlay_callback` + Zugriff auf Device/Queue/Format; ImGui-Demo-Fenster über dem laufenden Spiel; Abweichungen der webgpu.h-API per kleinem Kompatibilitätspatch auflösen; Kompilierprobe von recomp-ui mit clang/MSVC-ABI |
| Voraussetzungen | M0 |
| Risiken | **hoch**: API-Versionen passen nicht (StringView, Callbacks, Surface-Status); sRGB-Farben |
| Aufwand | 3–6 PT |
| Teststrategie | manuell: Demo-Fenster sichtbar, bedienbar mit Maus und Tastatur, 60 fps unverändert (Messung mit `show_speed`); beide Backends über `PS2_GPU_BACKEND` |
| Abnahmekriterien | ImGui-Overlay auf Vulkan **und** DX12; fps-Verlust < 3 %; ohne `PS2_UI` keine Änderung |
| Rückfallstrategie | (1) passende ältere oder neuere `imgui_impl_wgpu`-Revision bzw. eigenes Mini-Backend (ca. 400 Zeilen); (2) **Variante B** für den Launcher und R3 (Software-Rasterung) für das Pause-Menü |

### M2: Runtime-Seams Pause und Re-Present

| Feld | Inhalt |
|---|---|
| Ziel | Emulation sicher anhalten und fortsetzen; letztes Bild mit Overlay präsentieren |
| Komponenten | `system.cpp` (`preempt`, `run`-Schleife), `gpu.cpp` (`present_last_frame`), VU-Thread, `window.cpp` (Audio) |
| Aufgaben | `request_pause` / `resume` / `is_paused` (atomar + Condition-Variable); Zusammenspiel mit `g_state_operation`; `present_last_frame`; Audio pausieren und leeren; Pacing-Reset; Prüfung des VU-Threads auf aktives Warten |
| Voraussetzungen | M1 |
| Risiken | mittel: Deadlock mit dem Gegendruck in `post_present`; VU-Thread mit ausstehender Arbeit; Savestate während der Pause |
| Aufwand | 3–5 PT |
| Teststrategie | Stresstest: 1000× pausieren und fortsetzen per Automatik (Testmodus über `--press`-Skript); Frame-Zähler steht in der Pause still; Savestate vor und nach der Pause, Vergleich der Hashes |
| Abnahmekriterien | kein Hänger, kein Audio-Knacken > 1 Puffer, Spielzeit steht, fps nach dem Fortsetzen sofort 60 |
| Rückfallstrategie | Pause per Blockieren in `on_vblank` (Abschnitt 11.2) ohne Änderung an der Runtime |

### M3: Pause-Menü mit recomp-ui-Runtime-UI

| Feld | Inhalt |
|---|---|
| Ziel | Esc oder Start+Select öffnet das Pause-Menü: Fortsetzen, Einstellungen (Platzhalter), Savestate, Hauptmenü, Beenden |
| Komponenten | `ps2ui` (neue Bibliothek), `recomp_adapter.cpp`, Eingabe-Router (erste Stufe) |
| Aufgaben | `recomp_runtime_ui_create_standard`; Callbacks an die Seams aus M2 anbinden; semantische Eingabe aus Tastatur und Pad; Spiel-Pads neutral; Input-Guard; Abdunkeln des Hintergrunds |
| Voraussetzungen | M2 |
| Risiken | mittel: API-Abweichungen der recomp-ui-Version |
| Aufwand | 4–6 PT |
| Teststrategie | manuelles Durchspielen aller Menüpunkte; Eingaben erreichen das Spiel nachweislich nicht (Debug-Anzeige `set_pad_*`) |
| Abnahmekriterien | alle Anforderungen aus 11.1 außer „Zurück zum Hauptmenü“ (folgt in M8) |
| Rückfallstrategie | eigenes ImGui-Pause-Menü (Variante D für diesen Teil) |

### M4: Konfigurationssystem

| Feld | Inhalt |
|---|---|
| Ziel | geschichtete, versionierte, atomar gespeicherte Konfiguration |
| Komponenten | `ps2cfg` (neue Bibliothek, ohne UI, wiederverwendbar), Host-Anbindung |
| Aufgaben | INI-Parser, Schichten, `config_version`, Migration, `.bad`-Fallback, atomares Schreiben, `SDL_GetPrefPath` + portabler Modus; CLI/Env-Vorrang; Werte als „gesperrt“ markieren |
| Voraussetzungen | M0 (parallel zu M1–M3 möglich) |
| Risiken | gering bis mittel: Sonderfälle bei Windows-Pfaden (Unicode, `MoveFileExW`) |
| Aufwand | 3–5 PT |
| Teststrategie | Unit-Tests: Parsing, Defekt-Datei, Migration v0→v1, Schichtung, Unicode-Pfade; Fehlerinjektion beim Schreiben (Abbruch vor dem Rename) |
| Abnahmekriterien | Testabdeckung der Kernpfade; bestehende CLI-Aufrufe verhalten sich identisch |
| Rückfallstrategie | Konfigurations-Schreiben ganz deaktivieren, nur lesen |

### M5: Grafikeinstellungen

| Feld | Inhalt |
|---|---|
| Ziel | alle Optionen aus 12.1 mit Klasse UI oder RT umsetzen, NS-Optionen mit Neustart-Hinweis |
| Komponenten | `ps2ui`-Einstellungsseite, `gpu.cpp` (VSync über `configure_surface`, ganzzahlige Skalierung), Host (Monitor, Vollbildmodus) |
| Aufgaben | Abfrage der Surface-Capabilities für die Present-Modi; Liste der Backends beim Start; atomares Widescreen-Flag; FPS-Overlay; Neustart-Markierung + Relaunch-Knopf |
| Voraussetzungen | M3, M4 |
| Risiken | mittel: VSync-Wechsel zur Laufzeit treiberabhängig |
| Aufwand | 3–5 PT |
| Teststrategie | jede Option auf Vulkan und DX12; Option speichern → Neustart → Wert erhalten |
| Abnahmekriterien | keine angebotene Option ohne Wirkung; NS-Optionen klar markiert |
| Rückfallstrategie | Optionen mit Problemen ausblenden (Feature-Flag) |

### M6: Audioeinstellungen

| Feld | Inhalt |
|---|---|
| Ziel | Gesamtlautstärke, Stumm, Ausgabegerät, Latenz/Puffer |
| Komponenten | `window.cpp` (`queue_audio`, `pace`), `ps2ui` |
| Aufgaben | Skalierung im Host; Liste und Wechsel der Geräte; konfigurierbare Queue-Grenze; Verhalten beim Abziehen des Geräts |
| Voraussetzungen | M4 (M2 für die Pause) |
| Risiken | gering bis mittel: Pacing hängt an der Audio-Queue → Latenzänderung beeinflusst das Timing |
| Aufwand | 2–3 PT |
| Teststrategie | Gerätewechsel während des Spiels; 40/80/200 ms mit fps- und Knacktest |
| Abnahmekriterien | stabile 60 fps bei allen erlaubten Latenzwerten |
| Rückfallstrategie | Latenz fest lassen, nur Lautstärke und Stumm |

### M7: Eingabe und Neubelegung

| Feld | Inhalt |
|---|---|
| Ziel | konfigurierbare Belegung, Deadzones, Portzuordnung, Vibration Ein/Aus, UI-Navigation |
| Komponenten | Eingabe-Router (vollständig), Mapping-Tabellen (statt `kKeys`), ggf. recomp-input-core (MIT) |
| Aufgaben | Mapping-Datenmodell (global + pro Spiel); Dialog „Taste drücken“ zur Neubelegung; Deadzone pro Stick; Port 1/2-Zuordnung bei Hotplug; Rumble-Stärke |
| Voraussetzungen | M3, M4 |
| Risiken | mittel: Vielfalt der Controller (SDL-Mapping-DB) |
| Aufwand | 4–6 PT |
| Teststrategie | Tastatur + XInput-Pad + (falls vorhanden) DualShock/DualSense; Hotplug während Pause und Spiel; die Standardbelegung entspricht der heutigen `kKeys` |
| Abnahmekriterien | ohne Konfiguration identisches Verhalten zu heute; Neubelegung wird gespeichert |
| Rückfallstrategie | Standardtabellen + nur Deadzone/Rumble einstellbar |

### M8: Hauptmenü (Launcher) und Lebenszyklus

| Feld | Inhalt |
|---|---|
| Ziel | Start ohne Kommandozeile; Spielen, Einstellungen, Mods (leer), Über, Beenden; Zurück zum Hauptmenü per Relaunch |
| Komponenten | Lebenszyklus-Zustandsautomat im Host, Teilung von `run_window`, `present_clear`, eigener Launcher (C) mit recomp-ui-Profil und Theme, `relaunch_exe` |
| Aufgaben | Grafik vor dem Boot initialisieren; Disc-Auswahl (ImGui-Dateiauswahl) + Prüfung der Seriennummer; Pfad pro Spiel speichern; Über-Seite mit Lizenzen; `--launcher` / `--no-launcher` / Direktstart kompatibel |
| Voraussetzungen | M3, M4 (M5–M7 für eine vollständige Einstellungsseite) |
| Risiken | mittel: Initialisierungsreihenfolge (Surface vor `boot`); Disc-Prüfung bei Images mit mehreren Tracks |
| Aufwand | 5–8 PT |
| Teststrategie | Erststart ohne Konfiguration → Disc wählen → Spiel; falsche Disc → klare Meldung; Zurück zum Hauptmenü 20× ohne Speicherleck (Prozess neu, Saves erhalten); bestehende `tools\run-wildwildracing.cmd` funktioniert unverändert |
| Abnahmekriterien | Doppelklick auf die exe → Spiel ohne Konsole und Argumente |
| Rückfallstrategie | Variante B (GL-Launcher von recomp-ui im eigenen Fenster) |

### M9: Plattform-Verifikation Linux / macOS, Web- und Headless-Regression

| Feld | Inhalt |
|---|---|
| Ziel | Nachweis, dass die UI auf Linux und macOS baut und läuft und dass Web und Headless unberührt sind |
| Komponenten | CMake, Wayland/X11, Metal |
| Aufgaben | Probebuilds; Fehlerbehebung bei plattformabhängigem Verhalten (HiDPI-Skalierung in ImGui, Wayland-Icons); Web-Build mit `PS2_UI` ausgeschlossen |
| Voraussetzungen | M8 |
| Risiken | mittel: keine eigene Testhardware für macOS [O] |
| Aufwand | 4–7 PT |
| Teststrategie | Build-Matrix (lokal oder CI); Kurztest Pause + Einstellungen je Plattform; Web-Build baut, Bundle-Größe unverändert |
| Abnahmekriterien | Windows, Linux und macOS bauen mit UI; Web und Headless bitgleich bzw. funktionsgleich |
| Rückfallstrategie | Plattform als „experimentell“ markieren, UI dort per Standard aus |

### M10: Spielpakete und Branding

| Feld | Inhalt |
|---|---|
| Ziel | `WildWildRacing.exe` mit eigenem Titel, Icon, Version, Datenordner; Trennung von Framework- und Spiel-Repo |
| Komponenten | `port.py` (Manifest-Ausgabe), CMake (Target-Name, `.rc`), Spiel-Repo-Vorlage |
| Aufgaben | Manifest-Schema; Windows-Ressourcen; macOS-`.app`-Struktur (Info.plist, icns); Linux `.desktop`; Vorlage für das Spiel-Repo **ohne Spieldaten**; Pre-Push-Guard auch für Spiel-Repos |
| Voraussetzungen | M8 |
| Risiken | mittel: rechtliche Fragen zum Branding [O]; Verteilung ohne generierten Code |
| Aufwand | 4–6 PT |
| Teststrategie | zwei Spielpakete parallel installiert → getrennte Konfigurationen und Saves; Audit des Spiel-Repos auf verbotene Inhalte |
| Abnahmekriterien | Paket baut aus Spiel-Repo + Framework + lokaler Disc; Audit sauber |
| Rückfallstrategie | Branding nur über Fenstertitel und Icon zur Laufzeit |

### M11: Vorbereitung des Mod-Systems

| Feld | Inhalt |
|---|---|
| Ziel | `ps2mods` (ohne UI) + Mod-Liste im Launcher; PNACH als erster Mod-Typ |
| Komponenten | `ps2mods`, `RecompLauncherCModProvider`, `RECOMP_UI_ENABLE_MODS` |
| Aufgaben | Schema `mod.toml`; Zustand; Abhängigkeitsauflösung; Widescreen und Intro-Überspringen als Beispiel-Mods; Schnittstellen für Hooks, HD-Texturen und RetroAchievements **nur dokumentieren** |
| Voraussetzungen | M8, M10 |
| Risiken | gering bis mittel |
| Aufwand | 4–6 PT |
| Teststrategie | Unit-Tests der Auflösung (Zyklen, fehlende Abhängigkeiten, Versionskonflikte); Aktivieren/Deaktivieren → Neustart → Patch wirkt bzw. wirkt nicht |
| Abnahmekriterien | PNACH-Mods über die UI schaltbar; Spielverhalten ohne Mods unverändert |
| Rückfallstrategie | Mod-Seite ausblenden; `--patches` bleibt |

### Zusammenfassung des Aufwands

| Meilenstein | PT (min–max) | kumuliert |
|---|---|---|
| M0 Vorbereitung | 1–2 | 1–2 |
| M1 ImGui über wgpu | 3–6 | 4–8 |
| M2 Pause-Seams | 3–5 | 7–13 |
| M3 Pause-Menü | 4–6 | 11–19 |
| M4 Konfiguration | 3–5 | 14–24 |
| M5 Grafik | 3–5 | 17–29 |
| M6 Audio | 2–3 | 19–32 |
| M7 Eingabe | 4–6 | 23–38 |
| M8 Hauptmenü | 5–8 | 28–46 |
| M9 Plattformen | 4–7 | 32–53 |
| M10 Pakete | 4–6 | 36–59 |
| M11 Mods | 4–6 | 40–65 |
| Puffer Integration und Dokumentation (+15 %) | 6–9 | **46–74** |

Erster öffentlich nutzbarer Stand (M0–M9 inkl. anteiligem Puffer): **ca. 38–61 PT**.

**Abhängigkeiten:**

```
M0 ─┬─ M1 ── M2 ── M3 ─┬─ M5 ─┐
    │                  ├─ M6 ─┤
    └─ M4 ─────────────┴─ M7 ─┴─ M8 ── M9
                                   └── M10 ── M11
```

M4 kann parallel zu M1–M3 laufen.

---

## 20. Risiken, offene Fragen und abschließende GO-/NO-GO-Empfehlung

### 20.1 Risiken

| # | Risiko | Wahrscheinlichkeit | Auswirkung | Gegenmaßnahme |
|---|---|---|---|---|
| R1 | `imgui_impl_wgpu` passt nicht zu wgpu-native v29 | mittel | hoch | M1 zuerst; eigenes Mini-Backend; Variante B als Rückfall |
| R2 | recomp-ui-API ändert sich (keine ABI-Version, +32k Zeilen seit dem TS2-Pin) | hoch | mittel | pinnen, vendoren, Adapterschicht |
| R3 | recomp-ui baut nicht mit clang/MSVC-ABI (nur MinGW dokumentiert, keine CI) | mittel | mittel | Kompilierprobe in M1; kleine Patches lokal pflegen |
| R4 | Deadlock oder Race beim Pausieren (Gegendruck in `post_present`, VU-Thread, State-Operation) | mittel | hoch | Zustandsautomat, Stresstest M2, Rückfall `on_vblank`-Blockade |
| R5 | „Zurück zum Hauptmenü“ ohne Reset-API | sicher | gering | Relaunch; Reset-API als späteres Vorhaben |
| R6 | Leistungsverlust durch das Overlay | gering | mittel | ImGui nur zeichnen, wenn sichtbar; Messung in M1 |
| R7 | Veröffentlichung geschützter Inhalte über Branding oder Spiel-Repos | mittel | **sehr hoch** | eigene Grafiken; Pre-Push-Guard auch in Spiel-Repos; Audit in M10 |
| R8 | Lizenzverstoß durch Übernahme von psxrecomp- oder TS2-Code | gering | **sehr hoch** | nur Konzepte; Code-Review auf Herkunft; Notices |
| R9 | OpenMoji CC BY-SA (Share-Alike) bei Verwendung | gering | mittel | OpenMoji nicht verwenden oder Notice + Share-Alike für die betroffenen Grafiken |
| R10 | Keine macOS-Testhardware | mittel | mittel | CI-Runner oder Community-Tests; macOS als „experimentell“ |
| R11 | Musik- und Effekt-Regler werden erwartet, sind technisch aber nicht trennbar | – | gering | bewusst nicht anbieten, im Bericht dokumentiert |
| R12 | Verbindung von Disc-Pfad und Seriennummer schlägt bei ungewöhnlichen Images fehl | gering | mittel | Prüfung abschaltbar (Warnung statt Fehler) |

### 20.2 Offene Fragen (Entscheidung durch den Auftraggeber)

1. **Launcher:** eigener schlanker Launcher (C) oder Patch des recomp-ui-Launchers mit Upstream-Angebot (C')? Empfehlung: C, später C'.
2. **Konfigurationsformat:** INI ohne Abhängigkeit oder TOML (toml++, neue Abhängigkeit)? Empfehlung: INI.
3. **Menütaste:** Esc + Start+Select (Standard) – oder anders? Automatische Pause bei Fokusverlust als Standard?
4. **Spielpakete:** Ist ein Ersteinrichtungs-Assistent gewünscht, der aus der Nutzer-Disc lokal baut (Compiler beim Nutzer nötig)? Oder bleibt das Bauen ein Entwicklerschritt?
5. **Branding:** Welche Grafiken? Eigene, neutrale oder lokal aus der Disc extrahierte, die nicht verteilt werden?
6. **Vendoring:** Unterordner mit festem Stand oder Git-Submodule?
7. **Saves-Migration:** Sollen vorhandene Memcards aus dem bisherigen Spielordner beim ersten Start übernommen werden?
8. **macOS/Linux-Tests:** Welche Hardware oder CI steht zur Verfügung?
9. **Upstream:** Sollen die Runtime-Seams (Overlay-Hook, Pause, `present_last_frame`) später als PR an das Original-Repo angeboten werden? (Kein PR ohne ausdrückliche Freigabe.)

### 20.3 Abschließende Empfehlung

**GO für Variante C, schrittweise mit festem Entscheidungspunkt nach M1.**

- **Technisch:**
  - [F] Ein Thread besitzt schon wgpu und SDL.
  - [F] Ein sicherer Haltepunkt existiert schon.
  - [F] Die Spielzeit hängt an den Zyklen.
  - [F] Das Runtime-UI-Modell von recomp-ui ist grafikneutral.
  - Die notwendigen Runtime-Änderungen sind klein und neutral, mit 5–6 neuen Funktionen.
  - Web und Headless bleiben durch die CMake-Optionalität unberührt.
- **Bedingung 1, Gate nach M1:** Läuft ImGui über wgpu auf Vulkan und DX12 ohne messbaren fps-Verlust → weiter mit M2. Sonst neu bewerten: eigenes Backend (+3–5 PT) oder Variante B.
- **Bedingung 2:** recomp-ui wird gepinnt und über eine Adapterschicht genutzt. Es gibt keine direkte Abhängigkeit des Host-Codes von der recomp-ui-API.
- **Bedingung 3:** Keine Übernahme von Code aus PolyForm-NC-Projekten. Keine Spieldaten oder Originalgrafiken im Repo. Die bestehenden Git-Sicherheitsregeln gelten weiter.
- **NO-GO** wäre angebracht für eine **unveränderte Übernahme des recomp-ui-Launchers mit GL im selben Fenster** (Variante A). Sie ist technisch nicht tragfähig.

---

*Ende des Berichts. Es wurden keine Änderungen an Runtime, Build, Git-Historie oder anderen Projekten vorgenommen. Die Umsetzung beginnt erst nach ausdrücklicher Freigabe.*
