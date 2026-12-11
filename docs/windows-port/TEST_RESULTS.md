# Testergebnisse: native Windows-Fassung

System:
- Windows 11 Pro 26300.
- RTX 2060 SUPER, Treiber 32.0.16.1088.
- clang 23.1.7 (x86_64-pc-windows-msvc), MSVC 14.52, SDK 10.0.26100, wgpu-native v29.0.1.1, SDL2 2.32.10.

Rohprotokolle liegen lokal in `logs/windows-port/`.

## 1. Toolchain-Prüfungen (M0/M1)

| Prüfung | Ergebnis |
|---|---|
| clang++ findet MSVC und SDK, linkt mit lld-link | bestanden |
| `std::format`, `<filesystem>`, `<regex>` | bestanden |
| `[[clang::musttail]]` über TUs, 10⁸ Aufrufe, -O0 und -O2, als `jmp` codiert | bestanden |
| Vektor-Builtins (`elementwise_min`, `reduce_or`, `convertvector`, …), bitgenau | bestanden |
| schwaches Symbol `register_generated_vu` mit lld-link | bestanden (die Linkreihenfolge der CMake-Datei passt) |

## 2. Automatisierte Tests des Repositories

| Test | Ergebnis | Anmerkung |
|---|---|---|
| `analysis_tailcall` | bestanden | |
| `elf_bss` | bestanden | |
| `codegen_fallthrough` | bestanden | braucht `clang++` im PATH der Shell; dafür wurde nur für diesen Aufruf `tools/llvm-23.1.7/bin` vorangestellt |
| `scripts/test_vu_codegen.py` | bestanden | 10 native und 10 Wasm-VU-Regressionen |
| `tests/systemcnf_boot.py` (neu) | bestanden | |
| ctest `sif_scratchpad` | bestanden | |
| ctest `kernel_exit_delete_thread` | bestanden | |
| ctest `gt3_initialization` | bestanden | |
| ctest `vu_clip_flag` | bestanden | |
| ctest `gt3_state` | **fehlgeschlagen**, nicht Windows-bedingt | siehe unten |
| ctest `gt3_core` | **fehlgeschlagen**, umgebungsbedingt | siehe unten |
| `mgs_stages` | übersprungen | CMake findet kein ZLIB; der Test wird ohne ZLIB gar nicht angelegt |

Kein Test wurde verändert, abgeschwächt oder deaktiviert.

- **`gt3_state`:** Der Test erwartet die Snapshot-Version 7, `runtime/src/system.cpp` schreibt
  `kStateVersion = 8`. Zusätzlich lädt der Test einen Snapshot, der einen übersetzten Spielnamen voraussetzt;
  ohne generierten Code ist dieser leer („state saved in , which this build did not translate“). Beides
  gehört zum Upstream-Stand `36006f7` und ist plattformunabhängig. Er schlug vor und nach den
  Windows-Änderungen gleich fehl.
- **`gt3_core`:** Der Test ruft über `subprocess` die Bash-Stufe von `port.sh` auf. Unter Windows findet
  `CreateProcess` zuerst `C:\Windows\System32\bash.exe`, also WSL. Das führt zu `/mnt/b/…`-Pfaden und
  Quoting-Fehlern (`'' != 'core.elf'`). Geprüft wird ein Shell-Skript, nicht die native Runtime. Für Windows
  übernimmt `scripts/port.py` diese Stufe.

## 2a. Gegenprobe unter Linux (WSL Ubuntu 24.04, clang 18.1.3)

Der Branch mit allen Windows-Änderungen wurde unter Linux gebaut, um Regressionen auszuschließen.
- Quelle: dieselbe Arbeitskopie.
- wgpu-native Linux v29.0.1.1 in einem eigenen Ordner.
- Mit Tests und mit `PS2_GENERATED` von Wild Wild Racing.
- Protokoll: `logs/windows-port/linux-regression.log`.

| Prüfung | Ergebnis |
|---|---|
| Build (143 Schritte, auch `ps2run` mit SDL-Fenster und WWR-Code) | bestanden |
| `sif_scratchpad`, `kernel_exit_delete_thread`, `gt3_initialization`, `vu_clip_flag` | bestanden |
| `gt3_core` | **bestanden**: Unter Linux findet der Test die richtige Bash. Das bestätigt, dass der Fehlschlag unter Windows an der Umgebung liegt |
| `gt3_state` | **fehlgeschlagen**, mit denselben drei Meldungen wie unter Windows. Damit ist der Fehler plattformunabhängig und gehört zum Upstream-Stand |

macOS und der Web-Build (Emscripten) wurden nicht gebaut.
- macOS: Die Änderungen betreffen dort nur den neuen Enum-Wert am Ende und Code hinter `_WIN32`.
- Web: `requested_backends()` steht hinter `#ifndef __EMSCRIPTEN__`. `backend_name()` und
  `adapter_type_name()` nutzen nur Enum-Werte des Standard-Headers `webgpu.h`. Das ist eine Annahme, ein
  Emscripten-Build wurde nicht durchgeführt.

## 3. Spieltests Wild Wild Racing (USA), SLUS_201.08

Original-Disc: Die SHA-256 von `.cue` und `.bin` sind vor und nach allen Arbeiten gleich
(`5489ba7c…d1bc` bzw. `c99eebcc…538e`).

| Test | Art | Ergebnis |
|---|---|---|
| `port.py` komplett (Disc → ISO → ELF → C++ → Erkundung → VU-AOT → Build) | automatisch | bestanden, 53 s |
| Boot, Intro-FMVs (IPU/MPEG), Herstellerlogos | headless, Screenshots | bestanden |
| Titelbildschirm „PRESS START BUTTON“ | headless | bestanden |
| Demo-Modus (Rennen der KI) | headless | bestanden |
| Hauptmenü → Spieler → Quick Race → „USA: Beginner“ | headless, skriptierte Eingabe | bestanden |
| Rennen: Ladebildschirm, HUD (Position, Rundenzeit, Minimap, Drehzahlmesser), Start/Ziel | headless, skriptierte Eingabe | bestanden |
| fehlende Code-Einsprungpunkte (`--misses`) | alle Läufe | 0 |
| Fenster mit Vulkan, 9000 Frames bis ins Rennen | Fenster | bestanden, ca. 60 fps |
| Größenänderung auf 1600×1000 und 640×480 | Fenster, `SetWindowPos` | bestanden, Client-Fläche folgt, kein Absturz |
| F11 Vollbild ein und aus | Fenster, `WM_KEYDOWN` an das HWND | bestanden (1920×1080, danach 624×441) |
| Ende am Frame-Limit | Fenster | bestanden („frame limit reached“) |
| Schließen über das Fenster (`WM_CLOSE`) | Startskript | bestanden, Exit-Code 0, kein Restprozess |
| Startskript mit PATH = nur System32 | Startskript | bestanden; DLLs aus dem Build-Ordner, VC++-Runtime aus System32 |
| Direct3D 12 (`PS2_GPU_BACKEND=dx12`), 1800 Frames | headless | bestanden, Intro korrekt |
| Audio | Fenster | das SDL-Audiogerät ist offen, die Queue füllt sich (Titel: „audio 50–95 ms“); gehört wurde es nicht |
| Speicherkarte | headless/Fenster | Karte wird angelegt („new, unformatted“); Speichern und Laden ungetestet |
| Langzeitlauf | headless | siehe Abschnitt 4 |

**Nicht getestet**
- Echte Tastatur- und Gamepad-Bedienung durch einen Menschen: Alle Eingaben waren skriptiert.
- Gelenkte Fahrt über eine komplette Runde: Die Skripteingabe gibt nur Gas, der Wagen fährt
  irgendwann „WRONG WAY“.
- Hörprüfung des Tons.
- Speichern und Laden auf der Speicherkarte.
- Andere GPUs (AMD, Intel) und andere Windows-Versionen.

## 4. Langzeitlauf

Headless, 54.000 Frames, also 15 Minuten Spielzeit bei 60 Hz. Ab Frame ~4000 läuft das Rennen „USA: Beginner“.
Protokoll: `logs/windows-port/m7-stability-54000.log`.

| Prüfung | Ergebnis |
|---|---|
| Ende | „frame limit reached“ nach 54.000 Frames, Exit-Code 0, 685 s Wanduhrzeit |
| fehlende Code-Einsprungpunkte | 0 |
| Spiel läuft weiter (kein Einfrieren) | Ja. Der Rundentimer zeigt bei Frame 30.000 07:07,691 und bei Frame 54.000 13:46,144: 6:38,5 für 24.000 Frames (= 400 s), Abweichung unter 0,4 % |
| Bild | Das HUD wird durchgehend korrekt gezeichnet. Die Bilder unterscheiden sich in jedem Stichprobenpaar (MD5) |

Einschränkung: Nach Frame 5000 gibt das Skript keine Eingaben mehr. Der Wagen steht also („WRONG WAY“,
0 MPH), während das Rennen und die KI-Fahrer weiterlaufen. Ein 15-minütiges aktiv gefahrenes Rennen
wurde nicht getestet.
