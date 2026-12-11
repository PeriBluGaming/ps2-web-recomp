# Ergebnisbericht M0 und M1: recomp-ui über wgpu-native

- **Stand:** 2026-12-11
- **Branch:** `feature/recomp-ui-integration`, abgezweigt von `feature/native-windows-support` @ `25712de`. Der Ausgangsbranch ist unverändert.
- **Freigabe:** nur M0 und M1
- **Testsystem:**
  - Windows 11 Pro 26300
  - NVIDIA RTX 2060 SUPER, Treiber 610.88
  - clang 23.1.7 (MSVC-ABI)
  - wgpu-native v29.0.1.1
  - SDL2 2.32.10
- **Testspiel:** Wild Wild Racing (USA). Es dient nur als Testlast; nichts im Code ist spielspezifisch.

> **Nachtrag (M2, 2026-12-11):** ImGui ist inzwischen nicht mehr als Kopie eingebunden, sondern als Git-Submodule `third_party/imgui` (Tag `v1.91.9b`). Die beiden Kompatibilitätspatches liegen getrennt in `ui/cmake/imgui_wgpu_patch.cmake`. Die Ordner `third_party/imgui-wgpu/` und `third_party/recomp-ui/src/third_party/imgui/` aus diesem Bericht gibt es nicht mehr. Einzelheiten stehen in `docs/recomp-ui/M2_REPORT.md`.

## 1. Ergebnis in Kürze

**M1 ist erreicht. Empfehlung: GO für M2.**

- **ImGui über wgpu-native:** Dear ImGui 1.91.9b mit dem offiziellen WebGPU-Backend läuft mit unserer wgpu-native-Version.
  - Dafür waren zwei kleine, markierte Kompatibilitätsänderungen nötig.
  - Gezeichnet wird mit dem **vorhandenen Device und der vorhandenen Queue**, im **vorhandenen Present-Render-Pass**, auf dem Hauptthread.
  - Das funktioniert auf **Vulkan** und auf **DirectX 12**.
- **recomp-ui-Menü:** Das Menü (`recomp_runtime_ui_render_imgui`) wird ohne OpenGL gezeichnet. Es lässt sich mit der Tastatur bedienen und benutzt das `ps2`-Theme.
- **Eingabe:** Maus und Tastatur funktionieren, einschließlich Texteingabe. Eingaben, die die UI nimmt, erreichen das Spiel nachweislich nicht.
- **Fenster:** Größenänderung und Vollbildwechsel funktionieren.
- **Fehler und Ressourcen:**
  - 0 GPU-Validierungsfehler. Geprüft wurden die wgpu-Validierung auf beiden Backends und der D3D12-Debug-Layer.
  - Nach dem Herunterfahren der UI ist die Zahl der wgpu-Objekte exakt wieder auf dem Ausgangsstand.
- **Leistung:**
  - Im Rennen 60,0 fps mit und ohne UI.
  - Das Overlay kostet 65–75 µs Hauptthread-Zeit pro Frame (Vulkan) bzw. 90–100 µs (DX12). Das sind weniger als 0,6 % des 16,7-ms-Budgets.
- **Ohne UI (`PS2_UI=OFF`, Standard) und headless:**
  - Das Verhalten ist unverändert. Die Headless-Ausgabe ist bitgleich zur Baseline.
  - Die exe ohne UI ist 512 Byte größer.
- **OpenGL:** Keine neue OpenGL-Abhängigkeit. `ps2run.exe` importiert kein `opengl32.dll`.

## 2. M0: Vorbereitung

| Punkt | Ergebnis |
|---|---|
| Branch | `feature/recomp-ui-integration` angelegt; `feature/native-windows-support` unverändert (= `origin`, `25712de`) |
| Entscheidungen (Rückfrage beantwortet) | Teilkopie von recomp-ui, ImGui-wgpu-Backend aus dem offiziellen ImGui-Release, UI-Modul `ui/` im Framework |
| recomp-ui-Pin | `0e41fc28e67185e6f64613ae037d09b76c1f7ac4` (master, 2026-12-09), siehe `third_party/recomp-ui/VENDORED.md` |
| ImGui-wgpu-Backend | ImGui `v1.91.9b` (`f5befd2d`), dieselbe ImGui-Version wie in recomp-ui, siehe `third_party/imgui-wgpu/VENDORED.md` |
| CMake-Option | `PS2_UI`, Standard **OFF**; wirkt nur im nativen SDL2-Runner mit wgpu-native |
| Lizenzen | recomp-ui MIT, Dear ImGui MIT; Lizenzdateien liegen bei. Kein Code aus PolyForm-NC-Projekten. Keine Schriften und keine OpenMoji-Grafiken übernommen |

Die übrigen offenen Fragen aus Abschnitt 20.2 des Machbarkeitsberichts habe ich vorgelegt. Entschieden wurde davon nichts; sie betreffen erst spätere Meilensteine.

## 3. Was gebaut wurde

### 3.1 Runtime (neutral, ohne UI-Bezug)

Zwei neue Funktionen in `runtime/include/ps2/system.hpp`. Sie enthalten keine ImGui- und keine wgpu-Typen:

- `bool gpu_handles(GpuHandles&)` liefert Instance, Adapter, Device, Queue, Surface-Format und Backend des Renderers.
- `void set_present_overlay(PresentOverlay, void*)` registriert eine Zeichenfunktion. Sie wird **im Render-Pass, der das Bild präsentiert, nach dem Spielbild** aufgerufen (`runtime/src/gs/gpu/gpu.cpp`, `submit()`). Vorher setzt die Runtime den Viewport auf die volle Surface.

Dazu kommt ein reiner Diagnoseschalter, `PS2_GPU_VALIDATION=1`:

- Er schaltet `WGPUInstanceFlag_Validation | Debug` ein, also den D3D12-Debug-Layer bzw. die Vulkan-Validierungsschichten, sofern installiert.
- wgpu-Meldungen ab der Stufe „Warnung“ gehen nach stderr.
- Ohne diese Variable ändert sich nichts.

Umfang: +74 Zeilen in sechs Runtime-Dateien. Der Web-Pfad ist nicht betroffen: Der Validierungscode steht hinter `#ifndef __EMSCRIPTEN__`, und der Rest nutzt nur Standardtypen aus `webgpu.h`.

### 3.2 UI-Modul `ui/` (optional)

| Datei | Inhalt |
|---|---|
| `ui/include/ps2ui/ps2ui.hpp` | Host-Schnittstelle: `init`, `shutdown`, `handle_event`, `captures_keyboard`, `captures_pads` |
| `ui/src/ps2ui.cpp` | ImGui-Kontext, SDL2- und WebGPU-Backend, Overlay-Funktion, M1-Prüfpanel |
| `ui/src/recomp_adapter.cpp/.hpp` | **einzige** Stelle, die recomp-ui aufruft (dünne Adapterschicht) |
| `ui/CMakeLists.txt` | `ps2ui` (eigener Code, `-Wall -Wextra`) und `ps2ui_vendor` (Fremdcode unverändert) |
| `ui/README.md` | Bauen, Tasten, Umgebungsvariablen, Aufbau |

Das M1-Prüfpanel liegt auf F1 und das recomp-ui-Menü auf F2. Beides ist ein Prototyp: Die Einstellungen haben noch keine Wirkung, und das Spiel läuft weiter. Die endgültige Menütaste gehört zu Frage 3 aus Abschnitt 20.2 des Machbarkeitsberichts.

### 3.3 Host `host/window.cpp`

Alle Änderungen stehen hinter `#ifdef PS2_UI`:

- Die UI wird nach `attach_gpu` initialisiert und vor `SDL_Quit` heruntergefahren.
- Events gehen zuerst an die UI.
- Solange die UI die Tastatur bzw. die Controller beansprucht, liest das Spiel sie als losgelassen.
- **Input-Guard:** Eine Taste oder ein Knopf, den die UI beim Drücken übernommen hat, bleibt für das Spiel gesperrt, bis er losgelassen wird. Das ist ein Befund aus dem Test, siehe 4.3.
- `PS2_UI=0` startet einen UI-Build ohne UI. `PS2_UI_SHOW=1` öffnet das Panel sofort. `PS2_UI_TRACE=1` protokolliert die Eingaben.

Einziger Unterschied außerhalb von `#ifdef PS2_UI`: zwei Felder `g_ui_keys` / `g_ui_buttons`. Ohne UI sind sie immer leer, und das Verhalten bleibt gleich.

### 3.4 Fremdcode

| Ordner | Inhalt | Änderungen |
|---|---|---|
| `third_party/recomp-ui/` | Runtime-Menü (`recomp_runtime_ui.c/.h`, `recomp_runtime_settings.c`, `runtime_ui_imgui.cpp`), Theme, Dear ImGui 1.91.9b mit SDL2-Backend, Lizenzen (23 Dateien plus `VENDORED.md`, 3,1 MB, davon 2,8 MB ImGui) | keine, byte-identisch zum Pin |
| `third_party/imgui-wgpu/` | `imgui_impl_wgpu.cpp/.h`, Lizenz | zwei markierte Patches (siehe 4.1) |

Nicht übernommen wurden der OpenGL-Launcher, das OpenGL-Backend, Schriften, Bilder und die Profile anderer Konsolen.

## 4. Testergebnisse

Rohdaten und Protokolle liegen lokal in `logs/recomp-ui/`, Screenshots in `logs/recomp-ui/screens/`. Beides ist git-ignoriert und enthält Spielbilder, wird also nie veröffentlicht.

### 4.1 Kompilierung und Linken

| Prüfung | Ergebnis |
|---|---|
| ImGui-wgpu-Backend gegen wgpu-native v29 | **2 API-Abweichungen**, beide behoben und dokumentiert: (1) `WGPUProgrammableStageDescriptor` heißt `WGPUComputeState`, (2) `WGPUVertexAttribute` beginnt mit `nextInChain`. Das Backend kennt beides schon für Dawn; der Patch nutzt diesen Zweig auch für wgpu-native |
| recomp-ui mit clang/MSVC-ABI (dokumentiert ist nur MinGW) | kompiliert und linkt ohne Warnung. Eine nötige Datei fehlte zunächst in der Teilkopie (`recomp_runtime_settings.c`) und wurde ergänzt |
| Windows-Build `PS2_UI=ON` / `OFF` | beide fehlerfrei, 0 Warnungen |
| Linux-Build (WSL Ubuntu 24.04, clang 18) mit `PS2_UI=OFF` und `ON` | beide fehlerfrei, 0 Warnungen (`logs/recomp-ui/m1-linux.log`) |
| exe-Größe | Baseline 13 087 232 B · ohne UI 13 087 744 B (+512 B) · mit UI 13 892 096 B (+805 KB) |
| DLL-Importe der UI-exe | zusätzlich nur Windows-Systembibliotheken `IMM32`, `SHELL32`, `USER32` (ImGui: IME, Zwischenablage). **Kein `opengl32.dll`** |
| `opengl32.dll` im laufenden Prozess | wird von `wgpu_native.dll` selbst statisch importiert (OpenGL-Backend von wgpu). Das war schon vor dieser Arbeit so und ist unabhängig von der UI |
| Linux-UI-Binary | keine GL-Symbole. `libwayland-egl` kommt nur transitiv über SDL2 |

### 4.2 Funktion

Die Tests liefen automatisiert über ein lokales Testskript: Fenster-Nachrichten, Screenshots per `PrintWindow`, Protokollauswertung.

| Prüfpunkt | Vulkan | DX12 | Nachweis |
|---|---|---|---|
| Initialisierung | ✔ `[ui] ready … over Vulkan, BGRA8Unorm` | ✔ `… over Direct3D 12` | stderr |
| UI-Fenster über dem Spielbild | ✔ | ✔ | `*-01-panel-over-game.png` |
| Gemeinsames Device und gemeinsame Queue | ✔ ein Device; die UI legt kein eigenes an | ✔ | Objektbericht (4.4) |
| recomp-ui-Menü über wgpu | ✔ | ✔ | `*-03-recomp-ui-menu.png`, `*-04-…-navigated.png` |
| Menü per Tastatur (Pfeile, Enter, Esc) | ✔ Abschnittswechsel, Lautstärke 100 → 95 → 90 | ✔ gleich | `menu value audio.volume = 90` |
| Mausklick (3× Button) | ✔ `button clicked 3` | siehe 4.5 | stderr |
| Checkbox, Slider ziehen | ✔ `checkbox on`, Slider 0 → 0,96 | siehe 4.5 | stderr |
| Texteingabe | ✔ „PS2 test“ | ✔ | stderr, Screenshot |
| Lasttest (1000 Zeilen plus Balken) | ✔ | ✔ | `*-05-load-test.png` |
| Fenster 1600×1000 und 640×480 | ✔ UI passt sich an, Framebuffer-Skala 1,00 | ✔ | `*-06-*`, `*-08-*` |
| Vollbild per F11, hin und zurück | ✔ 1920×1080 | ✔ | `*-07-fullscreen.png` |
| Ein- und Ausblenden per F1 | ✔ | ✔ | `*-09-*`, `*-10-*` |
| `PS2_UI=0` im UI-Build | ✔ keine `[ui]`-Ausgabe, Spiel läuft | – | `m1-ui-disabled-stderr.log` |
| Build ohne UI (`PS2_UI=OFF`) | ✔ Spiel läuft, Leistung wie Baseline | – | 4.6 |

### 4.3 Trennung der Eingaben

Mit `PS2_UI_TRACE=1` protokolliert der Host jede Änderung der Pad-Bits, die beim emulierten Pad ankommen:

- Bei offenem recomp-ui-Menü erreichen Pfeiltasten und Enter das Spiel **nicht**.
- Enter nach dem Schließen des Menüs kommt als Start (`0008`) beim Spiel an. Das ist die Kontrollprobe.
- **Befund und Korrektur:** Im ersten Durchlauf kam das Enter, mit dem man das Textfeld verlässt, *zusätzlich* als Start beim Spiel an. ImGui gibt die Tastatur im selben Frame frei, in dem die Taste noch gedrückt ist. Der Input-Guard (3.3) behebt das; im Wiederholungslauf ist kein Durchrutschen mehr zu sehen.
- Die Controller-Navigation im Menü (D-Pad, A, B) ist implementiert, aber **nicht getestet**, weil kein Controller angeschlossen war.

### 4.4 GPU-Validierung und Ressourcenfreigabe

| Lauf | Validierung | Ergebnis |
|---|---|---|
| Vulkan, normal | wgpu-Core-Validierung (WebGPU-Regeln, immer aktiv) | 0 Fehler |
| Vulkan, `PS2_GPU_VALIDATION=1` | wgpu-Core plus Vulkan-Debug-Messenger. Die Khronos-Validierungsschichten sind **nicht installiert** (nur im Vulkan SDK); auf eine Systeminstallation habe ich verzichtet | 0 Fehler. Einzige Meldung: der Vulkan-Loader meldet eine doppelt registrierte Overlay-Schicht des Epic Games Launchers, ohne Bezug zum Projekt |
| DX12, `PS2_GPU_VALIDATION=1` | wgpu-Core plus **D3D12-Debug-Layer** (`D3D12SDKLayers.dll`, `DXGIDebug.dll` nachweislich geladen) | 0 Fehler, 0 Warnungen |

Objektzählung mit `wgpuGenerateReport`:

| Zeitpunkt | Buffer | Texturen | Views | Sampler | Bind Groups | Layouts | Render-Pipelines |
|---|---|---|---|---|---|---|---|
| vor UI-Init | 12 | 0 | 0 | 0 | 2 | 1 | 1 |
| UI aktiv | 19 | 2 | 2 | 1 | 3 | 2 | 2 |
| nach `ps2ui::shutdown()` | **12** | **0** | **0** | **0** | **2** | **1** | **1** |

Die UI gibt alle ihre GPU-Objekte vollständig frei. Das gilt identisch für Vulkan und DX12.

### 4.5 Einschränkungen der Testmethode

- **Mausklicks:** Das ImGui-SDL2-Backend liest bei fokussiertem Fenster in jedem Frame die *globale* Cursorposition. Per `PostMessage` simulierte Klicks landen deshalb nur dann richtig, wenn der echte Cursor auf dem Ziel steht. Das Testskript setzt den Cursor für jeden Klick kurz auf das Ziel und danach zurück.
- **DX12-Klicktest:** Der Lauf auf DX12 wurde dabei offenbar durch eine gleichzeitige echte Mausbewegung gestört. Die Klicks lagen daneben, und das Panel wurde verschoben. Ich habe ihn bewusst nicht wiederholt, um deinen Mauszeiger nicht erneut zu versetzen. Die Eingabeverarbeitung ist unabhängig vom Grafik-Backend und auf Vulkan vollständig belegt.
- **Bitte bei der lokalen Prüfung von Hand testen:** Klick, Checkbox, Slider und Textfeld unter DX12.
- **Monitor-Skalierung:** Getestet wurde nur mit 100 % Windows-Skalierung.

### 4.6 Leistung

Die Messmethode ist dieselbe wie bei der Windows-Portierung:

- 9000 Frames vom Boot bis ins Rennen.
- Größenänderung und F11 zwischen Sekunde 70 und 100.
- Der Fenstertitel wird jede Sekunde ausgelesen.
- Je ein Lauf pro Variante, mit dem gleichen Ablauf.

**Vulkan**

| Variante | Menüs/Intro fps | Rennen inkl. Fensterereignisse fps (min) | Rennen ohne Ereignisse fps (min) | CPU % | GPU % | Gesamt fps (9000 Frames) |
|---|---|---|---|---|---|---|
| Baseline (`feature/native-windows-support`, unveränderte exe) | 58,7 | 60,0 (54,9) | 60,0 (57,9) | 74,8 | 31,6 | 58,46 |
| Neuer Code, `PS2_UI=OFF` | 58,6 | 60,0 (57,1) | 60,1 (57,7) | 72,7 | 33,8 | 58,40 |
| `PS2_UI=ON`, UI ausgeblendet | 57,9 | 59,9 (56,7) | 60,1 (57,6) | 74,4 | 35,9 | 57,71 |
| `PS2_UI=ON`, Panel ständig sichtbar | 58,7 | 60,0 (55,8) | 60,1 (57,3) | 72,4 | 34,0 | 58,11 |

**DirectX 12**

| Variante | Menüs/Intro fps | Rennen inkl. Ereignisse fps (min) | Rennen ohne Ereignisse fps (min) | CPU % | GPU % | Gesamt fps |
|---|---|---|---|---|---|---|
| Baseline | 58,4 | 60,0 (56,0) | 60,0 (56,0) | 72,2 | 37,9 | 57,37 |
| `PS2_UI=ON`, Panel ständig sichtbar | 57,1 | 59,8 (51,9) | 60,0 (57,3) | 74,7 | 37,7 | 57,35 |

**Kosten des Overlays auf dem Hauptthread**

Gemessen in der UI selbst, Mittelwert über jeweils 10 s:

| Situation | Vulkan | DX12 |
|---|---|---|
| Panel sichtbar | 64–74 µs/Frame | 90–103 µs/Frame |
| recomp-ui-Menü offen | 106–185 µs/Frame | 168–267 µs/Frame |
| Lasttest-Fenster bei 1920×1080 | ~410–430 µs/Frame | ~500 µs/Frame |
| UI ausgeblendet | eine Zeitmessung und ein Rücksprung; ImGui läuft dann nicht | gleich |

**Headless, ohne Fenster**

`PS2_TIME=6000,1500`, ein Thread, Rennen:

| Build | ms/Frame | Emulierte Zyklen nach 7500 Frames |
|---|---|---|
| Baseline (zwei Läufe) | 11,55 / 11,32 | 36 883 600 033 |
| Neuer Code, `PS2_UI=OFF` | 11,32 | 36 883 600 033 |
| `PS2_UI=ON` | 11,36 | 36 883 600 033 |

Die gesamte Headless-Ausgabe ist bis auf die Zeitzeile in allen drei Builds **bitgleich**.

**Bewertung**

- Im Rennen gibt es keinen messbaren fps-Unterschied. Die Abweichungen liegen in der Streuung zwischen zwei Baseline-Läufen.
- Die Overlay-Kosten liegen selbst im Lasttest unter 3 % des Frame-Budgets.
- Die Ziel-Abnahme aus dem Machbarkeitsbericht („fps-Verlust < 3 %“) ist erfüllt.
- Die Menüphase schwankt durch Ladepausen von der Disc stark, mit Einzelwerten zwischen 27 und 52 fps. Deshalb sind dort kleine Unterschiede nicht aussagekräftig.
- **Arbeitsspeicher:** Das Working Set schwankte zwischen gleichwertigen Läufen um über 200 MB. Der Build ohne UI, der sich nur durch eine Nullprüfung unterscheidet, kam auf 826 MB statt 597 MB. Daraus lässt sich kein Effekt der UI ableiten. Der eigene Speicherbedarf von ImGui (Font-Atlas, Puffer) liegt im einstelligen MB-Bereich.

### 4.7 Regressionstests

| Test | Ergebnis |
|---|---|
| Windows `ctest` (`build/win-tests`) | 4 von 6 bestanden. `gt3_state` (Upstream-Fehler) und `gt3_core` (Bash-Umgebung unter Windows) schlagen fehl, **genau wie vor M1** (`docs/windows-port/TEST_RESULTS.md`) |
| Linux `ctest` | 5 von 6 bestanden. `gt3_state` schlägt fehl, wie vor M1 |
| Web-Build (Emscripten) | **nicht gebaut**: Auf diesem PC gibt es kein emsdk, und eine Installation wäre eine neue Abhängigkeit. Statische Prüfung: Das UI-Modul liegt im Nicht-Emscripten-Zweig von `CMakeLists.txt` (nach dem `return()` für `ps2web`). Die Runtime-Änderungen nutzen nur Standard-`webgpu.h`, und der Validierungscode steht hinter `#ifndef __EMSCRIPTEN__`. Das ist eine **Annahme**, kein Build-Nachweis |
| macOS | nicht getestet (keine Hardware) |

## 5. Screenshots für die lokale Prüfung

Ablageort: `logs/recomp-ui/screens/`. Er ist git-ignoriert, und die Bilder enthalten Spielgrafik.

| Datei | Inhalt |
|---|---|
| `vulkan-01-panel-over-game.png` | Prüfpanel über dem Intro (Vulkan) |
| `vulkan-02-panel-interaction.png` | nach Klicks, Checkbox, Text und Slider |
| `vulkan-03-recomp-ui-menu.png` | recomp-ui-Menü mit `ps2`-Theme und abgedunkeltem Spiel |
| `vulkan-04-recomp-ui-menu-navigated.png` | Abschnitt Audio, Lautstärke ausgewählt |
| `vulkan-05-load-test.png` | Lasttest-Fenster |
| `vulkan-06-resized-1600x1000.png`, `vulkan-08-small-640x480.png` | nach Größenänderung |
| `vulkan-07-fullscreen.png` | Vollbild 1920×1080 |
| `vulkan-09-panel-hidden.png`, `vulkan-10-panel-shown-again.png` | ausgeblendet / wieder eingeblendet |
| `dx12-*.png` | dieselbe Reihe auf DirectX 12 mit Debug-Layer |
| `vulkan-validation-*.png` | Vulkan-Lauf mit `PS2_GPU_VALIDATION=1`, ohne Maus |

Selbst ausprobieren:

```powershell
$env:PS2_GPU_BACKEND='vulkan'   # oder dx12
build\native-wildwildracing-ui\ps2run.exe games\wildwildracing\disc\SLUS_201.08 --disc games\wildwildracing\disc.iso --window
```

Dann F1 für das Panel und F2 für das recomp-ui-Menü drücken. Der bisherige Build `build\native-wildwildracing` und `tools\run-wildwildracing.cmd` sind unverändert.

## 6. Bekannte Einschränkungen

1. **UI nur bei neuem Spielbild.** Das Overlay wird in jedem Present gezeichnet, das das Spiel auslöst. Liefert das Spiel kein Bild, etwa in einer Ladepause, steht die UI kurz still. In M2 wird das durch `present_last_frame()` gelöst, das für das Pause-Menü ohnehin gebraucht wird.
2. **Keine Pause.** Das Spiel läuft weiter, während Panel oder Menü offen sind. Pausieren ist Inhalt von M2.
3. **Einstellungen im Menü ohne Wirkung.** Die Werte stehen nur im Speicher; das Menü ist so beschriftet.
4. **Tastenbelegung F1/F2 ist provisorisch.** Die Entscheidung gehört zu Frage 3 aus 20.2.
5. **Schrift:** Verwendet wird die eingebaute ImGui-Schrift (ProggyClean). Die recomp-ui-Schriften (OFL) wurden noch nicht übernommen. Auch HiDPI-Skalierung ist ungetestet.
6. **Vulkan-Validierungsschichten** waren nicht installiert (siehe 4.4).
7. **Controller-Navigation im Menü** ist ungetestet (siehe 4.3).
8. **`port.py`** kennt die Option `PS2_UI` noch nicht und übergibt keinen C-Compiler. Der UI-Build entsteht vorerst von Hand (`ui/README.md`).
9. **Pre-Push-Guard:** Der lokale Guard blockiert Textdateien über 512 KB. Zwei unveränderte ImGui-Dateien sind größer: `imgui.cpp` (899 KB) und `imgui_widgets.cpp` (528 KB). Vor einer Veröffentlichung braucht es deine Entscheidung, ob diese beiden Fremdcode-Dateien in die Ausnahmeliste des Guards kommen. Die Sicherheitsregeln habe ich nicht geändert.
10. **recomp-ui-Speicherpfade:** Der Menüteil von recomp-ui schreibt keine Dateien. Nur `launcher_theme_overrides.c` kann eine Theme-Datei lesen; ps2ui ruft das nicht auf. ImGui ist so konfiguriert, dass es keine `imgui.ini` und kein Log anlegt.

## 7. Git-Stand

- Alle Änderungen liegen **uncommittet** im Branch `feature/recomp-ui-integration`. Ich habe nichts committet und nichts gepusht.
- Spieldaten, generierter Code, Builds, Logs und Screenshots liegen in git-ignorierten Ordnern (`games/`, `generated/`, `build/`, `logs/`).
- Neu und nicht ignoriert: `ui/`, `third_party/recomp-ui/`, `third_party/imgui-wgpu/`, `docs/recomp-ui/`.
- Geändert: 8 Dateien (`CMakeLists.txt`, `host/window.cpp`, 6 Runtime-Dateien).

## 8. GO/NO-GO für M2

**GO.** Die Voraussetzungen für M2 (Pause-Seams und Re-Present) sind belegt:

- Das UI-Rendering hängt am selben Thread, an dem auch `render_pending` und das Present hängen. Ein späteres `present_last_frame()` kann denselben Overlay-Hook nutzen.
- Device, Queue und Surface lassen sich ohne Konflikte gemeinsam nutzen. Es gibt keine Validierungsfehler, und die Ressourcen werden sauber freigegeben.
- Die Eingabetrennung inklusive Input-Guard funktioniert. Darauf baut das Pause-Menü direkt auf.
- Die Leistungsreserve ist groß: 60 fps unverändert, Overlay < 0,2 ms.

Vor oder während M2 zu klären:

- Pre-Push-Ausnahme für die zwei großen ImGui-Dateien (Punkt 6.9), falls veröffentlicht werden soll.
- Frage 3 aus 20.2: die endgültige Menütaste.
