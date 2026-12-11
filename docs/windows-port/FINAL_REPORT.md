# Abschlussbericht: Native Windows-Fassung von Wild Wild Racing auf Basis von ps2-web-recomp

Stand: 11.12.2026, 01:45 MEZ · Branch `feature/native-windows-support` (lokal, nicht gepusht)

Kennzeichnung: **[nachgewiesen]** = gebaut, gemessen oder beobachtet und protokolliert ·
**[Annahme]** = begründet, aber nicht getestet · **[offen]** = noch zu prüfen.

---

## 1. Zusammenfassung

Das primäre Ziel ist erreicht: Wild Wild Racing (USA, SLUS_201.08) läuft als native, hardwarebeschleunigte
Windows-x64-Anwendung, reproduzierbar aus der eigenen Disc gebaut. **[nachgewiesen]**

- **Toolchain:** LLVM clang 23.1.7 mit MSVC-ABI, CMake und Ninja; Grafik über wgpu-native/Vulkan auf der
  RTX 2060 SUPER; Fenster, Ton und Eingabe über SDL2.
- **Code:** Der Port brauchte nur ca. 120 geänderte Zeilen in Runtime, Host und CMake sowie ein neues
  Pipeline-Skript (`scripts/port.py`). Der Recompiler selbst lief unverändert. Nebenbei wurden zwei
  plattformunabhängige Fehler gefunden und behoben.
- **Spielablauf:** Mit skriptierten Eingaben kommt das Spiel vom Boot über Intro-Videos, Titel, Hauptmenü
  und Quick Race ins **Rennen** (HUD, Countdown, Rundenzeit).
- **Leistung:** Im Fenster läuft das Rennen mit **60,0 fps im Mittel** (Sekundenminimum 57,5) bei
  ca. 595 MB RAM; der Emulations-Thread ist dabei zu ~77 % im Leerlauf.
- **Stabilität:** Ein Lauf über 15 Minuten Spielzeit lief ohne Absturz oder Einfrieren.
- **Start:** `tools\run-wildwildracing.cmd` startet das Spiel ohne Entwicklungswerkzeuge.

**Offen:** Ein Mensch hat das Spiel noch nicht mit Tastatur oder Gamepad gespielt, den Ton nicht gehört
und keinen Spielstand gespeichert. Alle Spieltests liefen mit skriptierten Eingaben.

## 2. Ursprünglicher Projektzustand

- ps2-web-recomp `36006f7` (identisch mit upstream `main`).
- Zielplattformen: Browser (Emscripten/WebGPU) und nativ unter Linux/macOS.
- Kein Windows-Pfad:
  - CMake linkt `libwgpu_native.a` sowie `dl`/`pthread`.
  - Die Surface-Typen kennen nur X11, Wayland, Canvas und Metal.
  - `window.cpp` nutzt `getrusage` und `/proc`.
  - Die Pipeline `port.sh` braucht Bash.
- Vorhanden waren Visual Studio 2026, das Windows SDK, CMake, Ninja, Python und vcpkg/SDL2, aber kein
  clang für das MSVC-Ziel.

## 3. Aktueller Projektzustand

- Der Branch hat 7 lokale Commits über der Basis (Abschnitt 16) plus diese Dokumentation.
- Native Windows-Executable: **`build\native-wildwildracing\ps2run.exe`** (relativ zur Arbeitskopie),
  daneben `SDL2.dll` und `wgpu_native.dll`.
- Lokale, gitignorierte Arbeitsdaten:

  | Ort | Inhalt |
  |---|---|
  | `games\wildwildracing\` | ISO, Boot-ELF, VU1-Aufzeichnungen, Screenshots |
  | `generated\wildwildracing\` | 69 C++-Einheiten und 90 VU1-AOT-Programme |
  | `tools\llvm-23.1.7\` | Toolchain |
  | `third_party\wgpu-native\` | wgpu-native |
  | `logs\windows-port\` | Protokolle |

- Die Original-Disc ist unverändert; die SHA-256 wurden vor und nach der Arbeit verglichen. **[nachgewiesen]**

## 4. Verwendete Toolchain

| Komponente | Version | Herkunft und Installationsart |
|---|---|---|
| LLVM clang/lld | 23.1.7, `x86_64-pc-windows-msvc` | offizielles GitHub-Release, entpackt nach `tools\llvm-23.1.7` (kein Installer, keine Registry, kein PATH) |
| MSVC STL, CRT | 14.52.37025 (VS 2026 18.12) | vorhanden |
| Windows SDK | 10.0.26100 | vorhanden |
| CMake / Ninja | 4.4.2 / 1.13.2 | vorhanden |
| Python | 3.11.0 | vorhanden |
| SDL2 | 2.32.10 | vcpkg (vorhanden) |
| wgpu-native | v29.0.1.1 (MSVC-Release, SHA-256 `7e67d744…8132`) | GitHub-Release, entpackt nach `third_party\wgpu-native` |

Globale Änderungen: keine. Windows Defender, Treiber, Registry und PATH sind unverändert.

## 5. Implementierte Windows-Unterstützung

| Bereich | Umsetzung |
|---|---|
| Compiler | clang++ mit MSVC-Ziel; `_CRT_SECURE_NO_WARNINGS`; 16 MiB Thread-Stack (`/STACK`), wie im Web-Build |
| Grafik | `WGPUSurfaceSourceWindowsHWND`; Backend-Wahl über `PS2_GPU_BACKEND` (vulkan, dx12, metal, gl); Log nennt Backend und Adaptertyp |
| Fenster | SDL2 mit `SDL_MAIN_HANDLED`; HWND und HINSTANCE aus `SDL_GetWindowWMInfo`; F11, Resize und Schließen wie auf den anderen Plattformen |
| Messwerte im Titel | CPU-Zeit über `GetProcessTimes`, RAM über `GetProcessMemoryInfo` |
| Audio und Eingabe | SDL2, unverändert (48 kHz-Queue, Tastatur, GameController) |
| Pipeline | `scripts/port.py`: alle Schritte von `port.sh` für den nativen Build, ohne Bash |
| Start | `tools\run-wildwildracing.ps1` und `.cmd` (lokal, siehe Abschnitt 17) |

## 6. Sämtliche Quellcodeänderungen

| Datei | Änderung |
|---|---|
| `runtime/include/ps2/system.hpp`, `runtime/src/gs/gpu/gpu.hpp` | Enum-Wert `Windows` am Ende von `Kind` (bestehende int-Casts bleiben gültig) |
| `runtime/src/gs/gpu/gpu.cpp` | HWND-Surface, `requested_backends()`, `backend_name()`, `adapter_type_name()` (+46 Zeilen) |
| `host/window.cpp` | Windows-Includes und Main-Handling, `SDL_SYSWM_WINDOWS`-Zweig, Win32-Messwerte (+38 Zeilen) |
| `recomp/vurecomp.cpp` | `filename().string().c_str()` statt `wchar_t*` mit `%s` (Fehler auf Windows) |
| `scripts/disc.py` | `boot_line()`/`boot_program()` sowie die Befehle `boot` und `program` (Fehler auf allen Plattformen: Tab in `SYSTEM.CNF`) |
| `scripts/port.sh`, `build_web.sh`, `regress.sh`, `bench.sh` | `sed` mit `[[:space:]]` um `=` bei BOOT2 |
| `scripts/port.py` | neu, 450 Zeilen |
| `tests/systemcnf_boot.py` | neu |

Keine WWR-spezifischen Anpassungen in der Runtime.

## 7. Änderungen am Build-System

- `CMakeLists.txt`, nur innerhalb von `if(WIN32)`:
  - CRT-Definition und `/STACK:16777216`.
  - wgpu über `wgpu_native.dll.lib`; die DLL wird neben die Runtime-Ziele kopiert.
  - `$<TARGET_RUNTIME_DLLS:ps2run>` kopiert `SDL2.dll`.
  - Fehlt wgpu-native, gibt CMake einen Hinweis aus (plattformunabhängig).
- `.gitattributes`: `*.sh text eol=lf`, damit Shell-Skripte auch in einem Windows-Checkout mit
  `autocrlf=true` lauffähig bleiben.
- `.gitignore`: `/logs/`.

## 8. Compiler- und Runtime-Kompatibilität

- `[[clang::musttail]]` wird unter Windows x64 zu echten Sprüngen über TUs hinweg, bei -O0 und -O2;
  10⁸ Aufrufe liefen ohne Stackwachstum. **[nachgewiesen]**
- Vektor-Builtins und schwache Symbole funktionieren mit lld-link; die Linkreihenfolge Spiel vor Runtime
  stimmt. **[nachgewiesen]**
- LLP64 (`long` = 4 Byte) hat in Recompiler, Runtime und 69 generierten Einheiten keine Warnung und keinen
  sichtbaren Fehler ausgelöst. **[nachgewiesen]** für WWR; für andere Spiele **[Annahme]**.
- Stack: 16 MiB pro Thread (im PE-Header geprüft). Mit 1 MiB lief WWR nie, ob es dort scheitern würde, wurde
  also nicht gemessen. Die Änderung ist eine Vorsorge nach dem Vorbild des Web-Builds.

## 9. Grafik-Backend

- Vulkan ist der Standard (`PS2_GPU_BACKEND=vulkan` im Startskript). Log:
  `[gpu] NVIDIA GeForce RTX 2060 SUPER (610.88)`, `[gpu] backend Vulkan, discrete GPU`,
  `[window] presenting through WebGPU`. **[nachgewiesen]**
- Die WGSL-Compute-Shader der GS-Emulation laufen unverändert.
- Direct3D 12 läuft ebenfalls (`backend D3D12, discrete GPU`, Intro korrekt). Getestet wurde nur ein kurzer
  Rauchtest, keine Leistungsmessung.
- Ohne die Umgebungsvariable wählt wgpu zwischen seinen primären Backends.

## 10. Testergebnisse

Details stehen in `TEST_RESULTS.md`.

- **Toolchain-Prüfungen:** 5 von 5 bestanden.
- **Recompiler- und VU-Tests:** alle bestanden.
- **ctest (Windows):** 4 von 6 bestanden.
  - `gt3_state` scheitert unter Windows **und** Linux gleich, ein Upstream-Fehler (der Test erwartet
    Snapshot-Version 7, der Code schreibt 8).
  - `gt3_core` scheitert nur unter Windows, weil der Test über `subprocess` die WSL-Bash findet; unter Linux
    besteht er.
  - Kein Test wurde verändert.
- **Linux-Gegenprobe (WSL, clang 18):** Der Branch baut vollständig, auch `ps2run` mit WWR-Code; 5 von 6 Tests
  bestehen. Keine Regression durch die Windows-Änderungen. **[nachgewiesen]**
- macOS und Web wurden nicht gebaut. **[offen]**

## 11. Wild-Wild-Racing-Spielstart

| Stufe | Ergebnis |
|---|---|
| Disc → ISO → SLUS_201.08 → 69 C++-Einheiten | [nachgewiesen] |
| Erkundungsläufe: fehlende Einsprungpunkte | 0 (statische Analyse vollständig) |
| VU1-Programme | 90 aufgezeichnet und AOT-übersetzt; 0 interpretierte Aufrufe im Spiel |
| Intro-FMVs (IPU/MPEG-Decoder), Logos | [nachgewiesen], Screenshots |
| Titel → Hauptmenü → Spieler → Quick Race → USA: Beginner → Laden | [nachgewiesen], skriptiert |
| Rennen mit HUD (Position 4, Rundenzeit, Minimap, Drehzahlmesser), Countdown, Start/Ziel | [nachgewiesen], skriptiert |
| Demo-Modus (KI-Rennen) | [nachgewiesen] |
| 54.000 Frames, Timer läuft im Takt weiter | [nachgewiesen] |
| Lenken, ganze Runde fahren, Rennen beenden | [offen]: Die Skripteingabe gab nur Gas |
| Ton hörbar und korrekt | [offen]: SDL-Gerät offen und Queue gefüllt, aber nicht abgehört |
| Speichern und Laden | [offen] |

Das Spiel ist also nachweislich bis in ein laufendes Rennen startbar. „Vollständig spielbar“ wird damit
ausdrücklich **nicht** behauptet.

## 12. Performance-Ergebnisse

Details stehen in `PERFORMANCE.md`.

| Messung | Wert |
|---|---|
| Fenster, Rennen | **60,0 fps** im Mittel (57,5 bis 62,9), CPU ~105 % eines Kerns, GPU ~45 %, Emu-Thread 77 % Leerlauf, 595 MB RAM |
| Fenster, Menüs | 57,4 fps im Mittel; eine Ladepause mit 22 fps in einer Sekunde |
| headless, ein Thread, Rennen | 11,6–16,8 ms/Frame |
| `port.py` komplett | 53 s |
| inkrementeller Neubau | 7 s |

Keine Optimierungen, keine Abstriche bei Genauigkeit oder Synchronisation.

## 13. Bekannte Fehler und Einschränkungen

1. Die menschliche Spielprobe (Tastatur, Gamepad, Ton, Speicherstand) steht aus. **[offen]**
2. `gt3_state` scheitert plattformunabhängig (Upstream).
3. `gt3_core` setzt unter Windows eine POSIX-Bash vor System32 voraus.
4. `mgs_stages` wird ohne ZLIB nicht gebaut; das betrifft nicht WWR.
5. Der Web-Build läuft weiter nur über `port.sh` bzw. `build_web.sh`, also mit Bash und Emscripten.
6. Neu entdeckte Code- oder VU-Stellen im Fensterbetrieb werden protokolliert. Übersetzt werden sie erst beim
   nächsten `port.py`-Lauf; die Laufzeitmeldung nennt dafür noch `port.sh`.
7. Die Zeitachse skriptierter Eingaben hängt vom Spielzustand ab: START überspringt das FMV und verschiebt
   damit alle späteren Zeitpunkte.
8. Nur auf einer NVIDIA-GPU getestet. AMD, Intel, Windows 10 und ARM64 sind ungetestet.
9. Benötigt wird die VC++ Redistributable 2022 oder neuer (`MSVCP140_ATOMIC_WAIT.dll`). Auf diesem System ist
   sie vorhanden.

## 14. Steam-Deck-Perspektive

- Das Steam Deck läuft unter Linux mit Vulkan (RADV).
- Der native Linux-Pfad von ps2-web-recomp ist der natürliche Weg. Dass der Branch dort weiterhin baut, ist in
  WSL **[nachgewiesen]**.
- Die Windows-Fassung über Proton (Vulkan direkt bzw. vkd3d für DX12) wäre eine Alternative.
  **[Annahme]**, ungetestet.
- Leistung: Der Deck-Prozessor (Zen 2, 4 Kerne) ist deutlich schwächer als dieses System. Die gemessene
  Reserve (Emu-Thread zu 77 % im Leerlauf) spricht für Chancen, eine Messung fehlt. **[offen]**
- Es wurden keine Arbeiten für das Deck begonnen (nicht Teil des Auftrags).

## 15. Linux-, macOS- und Web-Kompatibilität

| Plattform | Status |
|---|---|
| Linux | Build und Tests in WSL: keine Regression; `gt3_core` besteht dort. [nachgewiesen] |
| macOS | nicht gebaut. Änderungen dort: nur der neue Enum-Wert am Enum-Ende; alles Weitere steht hinter `WIN32` bzw. `_WIN32`. [Annahme: unverändert lauffähig] |
| Web | nicht gebaut. `requested_backends()` ist von Emscripten ausgenommen; `backend_name()` und `adapter_type_name()` nutzen Standard-Enums von `webgpu.h`. [Annahme], ein Emscripten-Build ist vor einem Upstream-PR nötig |
| `port.sh` | unverändert bis auf die robustere BOOT2-Erkennung; `.gitattributes` hält es LF |

## 16. Git-Commit-Übersicht

Basis `36006f7`, alle Commits lokal und nicht gepusht:

| Commit | Titel |
|---|---|
| `6ef3bd1` | SYSTEM.CNF is read whatever whitespace surrounds BOOT2's '=' |
| `7abec39` | vurecomp names a skipped program as text on every platform |
| `c72b775` | Shell scripts keep LF line endings in a Windows checkout and local logs stay out of git |
| `0aad812` | CMake builds the runtime and the native runner with clang for the MSVC target |
| `35b1244` | The GPU renderer presents to a Windows HWND and can be held to one backend |
| `323e21a` | The SDL window runs on Windows: HWND surface, CPU time and working set from Win32 |
| `2ef27e1` | port.py turns a disc into a native build without a Unix shell |
| *(folgt)* | Dokumentation `docs/windows-port/` |

Die Commits enthalten keine Spieldaten, keinen generierten Code und keine Build-Artefakte (per
`git diff --stat` geprüft).

## 17. Anleitung zum Starten des Spiels

**Einfachster Start (Doppelklick oder Eingabeaufforderung):**

```
tools\run-wildwildracing.cmd
```

**Optionen (PowerShell):**

```powershell
tools\run-wildwildracing.cmd -Fullscreen
tools\run-wildwildracing.cmd -Backend dx12
```

**Direkt, ohne Skript (im Wurzelordner der Arbeitskopie):**

```
build\native-wildwildracing\ps2run.exe games\wildwildracing\disc\SLUS_201.08 --disc games\wildwildracing\disc.iso --memcard games\wildwildracing\memcard.ps2 --window
```

**Tastatur:**

| Taste | PS2-Taste |
|---|---|
| Pfeiltasten | Steuerkreuz |
| Z | Kreuz (bestätigen, im Rennen vermutlich Gas) |
| X | Kreis |
| A | Quadrat |
| S | Dreieck |
| Q / W | L1 / R1 |
| 1 / 2 | L2 / R2 |
| Enter | Start |
| Rücktaste | Select |
| J / L / I / K | linker Stick |
| F11 | Vollbild |

Ein Gamepad (XInput/SDL) wird automatisch erkannt.

Der Spielstand landet in `games\wildwildracing\memcard.ps2`, das Protokoll in
`logs\windows-port\run-latest.log`. Das Startskript liegt im gitignorierten `tools\`, weil es auf dieses Spiel
und diese Arbeitskopie zugeschnitten ist.

**Neu bauen:** `python scripts\port.py wildwildracing "<Pfad zur Disc>\Wild Wild Racing (USA).cue"`
(siehe `BUILD_GUIDE.md`).

## 18. Empfehlungen für die nächsten Entwicklungsschritte

1. Manuelle Spielprobe: ein Rennen mit Tastatur oder Gamepad fahren, den Ton prüfen, speichern und
   laden.
2. Ein Emscripten- und ein macOS-Build des Branches als Regressionsschutz vor jedem Upstream-PR.
3. In `main.cpp` die `[learn]`-Meldung plattformneutral formulieren („port.sh/port.py“).
4. `gt3_core` unter Windows über `port.py` statt Bash prüfen. Das wäre eine Testergänzung, kein Abschwächen.
5. Den `gt3_state`-Versionskonflikt upstream melden.
6. Optional die Windows-Builds in die CI aufnehmen (z. B. GitHub Actions `windows-latest` mit LLVM).
7. DX12 als zweites Backend länger testen; AMD- und Intel-GPUs prüfen.

## 19. Vorschlag zur späteren Aufteilung in Upstream-Pull-Requests

| PR | Inhalt | Abhängigkeit |
|---|---|---|
| 1 | BOOT2-Whitespace-Fix + Test (`6ef3bd1`) | keine, sofort einreichbar |
| 2 | `vurecomp`-`path`-Ausgabe (`7abec39`) | keine |
| 3 | `.gitattributes` für `*.sh` | keine |
| 4 | Windows-Build: CMake + GPU-HWND + SDL-Fenster (`0aad812`, `35b1244`, `323e21a`) | 3 empfohlen |
| 5 | `scripts/port.py` + Windows-Abschnitt in der README bzw. im Build-Leitfaden | 4 |
| 6 | (optional) Windows-CI-Job | 4 |

`/logs/` in `.gitignore` ist eine lokale Konvention und gehört nicht in einen PR.

## 20. Vollständige Definition-of-Done-Checkliste

| Kriterium | Status | Beleg |
|---|---|---|
| Native LLVM-Clang-Toolchain eingerichtet | **erfüllt** | clang 23.1.7 MSVC-Ziel, projektlokal |
| Compiler-Kompatibilität nachgewiesen | **erfüllt** | M1-Tests, warnungsfreie Builds |
| Tail-Call-Semantik unter Windows überprüft | **erfüllt** | 10⁸ musttail-Aufrufe, `jmp` im Objektcode |
| Recompiler-Werkzeuge nativ gebaut | **erfüllt** | eerecomp, vurecomp, eetemplates, vujit_dump |
| Native Windows-Runtime gebaut | **erfüllt** | `ps2runtime`, Tests |
| Windows-Fensterunterstützung implementiert | **erfüllt** | HWND-Surface, Resize und F11 getestet |
| Hardwarebeschleunigtes Grafik-Backend funktioniert | **erfüllt** | Vulkan (und DX12) |
| RTX 2060 SUPER wird tatsächlich verwendet | **erfüllt** | Log: „RTX 2060 SUPER … backend Vulkan, discrete GPU“, GPU-Last 45 % |
| Relevante synthetische Tests durchgeführt | **erfüllt** | M1 und ctest |
| Wild Wild Racing vollständig unter Windows rekompiliert | **erfüllt** | 69 Einheiten, 0 Misses, 90 VU1-AOT |
| Native Windows-Executable erzeugt | **erfüllt** | `build\native-wildwildracing\ps2run.exe` |
| Spiel startet ohne WSL oder Browser | **erfüllt** | Start mit PATH = System32 |
| Hauptmenü erreichbar | **erfüllt** | Screenshots, skriptierte Eingabe |
| Ein Rennen wurde erfolgreich gestartet | **erfüllt** | Rennen mit HUD und Countdown, skriptiert |
| Stabilität während des Rennens untersucht | **teilweise erfüllt** | 15 min Rennzeit ohne Absturz, aber mit stehendem Wagen; aktiv gefahrenes Langzeitrennen fehlt |
| Audio und Eingabe soweit möglich überprüft | **teilweise erfüllt** | Skript-Eingabe wirkt, SDL-Audio aktiv; nicht abgehört, kein Mensch am Gamepad |
| Erste Performance-Messungen durchgeführt | **erfüllt** | `PERFORMANCE.md` |
| Reproduzierbare Build-Anleitung vorhanden | **erfüllt** | `BUILD_GUIDE.md`, `port.py` |
| Einfacher Startmechanismus für den manuellen Test vorhanden | **erfüllt** | `tools\run-wildwildracing.cmd` |
| Entwicklungsprotokoll vollständig | **erfüllt** | `DEVELOPMENT_LOG.md` |
| Lokale Git-Commits sauber strukturiert | **erfüllt** | 7 + 1 thematische Commits |
| Keine Original-Spieldaten veröffentlicht oder verändert | **erfüllt** | Checksummen unverändert, nichts gepusht |
| Bestehende Projekte unverändert | **erfüllt** | andere lokale Projekte nur gelesen (`DEVELOPMENT_LOG.md`) |
| Offene plattformübergreifende Regressionstests dokumentiert | **erfüllt** | `TEST_RESULTS.md` (macOS und Web offen) |
