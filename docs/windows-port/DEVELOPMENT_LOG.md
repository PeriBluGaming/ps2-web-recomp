# Entwicklungsprotokoll: native Windows-Unterstützung

Branch `feature/native-windows-support`, Basis `36006f7` (= upstream `main`).
Alle Zeiten sind Ortszeit (MEZ) vom 11.12.2026. Rohprotokolle liegen lokal in `logs/windows-port/`
(gitignored).

## M0 – Toolchain (bis ca. 00:50)

- Vorgefunden: Visual Studio 2026 Community 18.12 (MSVC 14.52.37025), Windows SDK 10.0.26100,
  CMake 4.4.2, Ninja 1.13.2, Python 3.11.0, vcpkg mit SDL2 2.32.10. Visual Studio enthält kein `clang-cl`.
- Hinzugefügt: das offizielle LLVM-Release 23.1.7 (`clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst`,
  SHA-256 `525654af…5322`), entpackt nach `tools/llvm-23.1.7`, also projektlokal ohne Installer, ohne
  Registry-Eintrag und ohne PATH-Änderung.
  - Windows-`tar` scheitert an der zstd-Fenstergröße; deshalb wurde mit `zstd -d --long=31 | tar -x` entpackt.
- Ergebnis: `clang++` erkennt MSVC und SDK selbst und linkt mit `lld-link`.
  - Hello-World mit `std::format`, `<filesystem>` und `<regex>` läuft.
  - `_MSC_VER=1952`, LLP64 (`long` = 4 Byte).
- Die devkitPro/MSYS-Tools (cmake, gcc, bash) stehen im PATH vor den Windows-Tools. Deshalb werden
  alle Werkzeuge mit absoluten Pfaden aufgerufen.

## M1 – Compiler-Eigenschaften (bis ca. 00:55)

- `[[clang::musttail]]` über zwei Übersetzungseinheiten: 10⁸ gegenseitige Aufrufe auf 1 MB Stack, bei -O0 und
  bei -O2. `llvm-objdump` zeigt `jmp` mit `IMAGE_REL_AMD64_REL32` statt `call`.
- Getestete Clang-Erweiterungen: `vector_size`, `__builtin_elementwise_min`, `__builtin_reduce_or`,
  `__builtin_convertvector`, `__builtin_ctz`, `__builtin_memcpy`, `always_inline` und `weak`.
  Die Werte sind bitgenau gleich.
- Schwaches Symbol `register_generated_vu`: `lld-link` nimmt die starke Definition, wenn die Spielbibliothek vor
  der Runtime gelinkt wird. Genau diese Reihenfolge verwendet die CMake-Datei bereits.

## M2 – Recompiler-Werkzeuge (00:56–00:58)

- `eerecomp`, `vurecomp`, `eetemplates` und `vujit_dump` bauen ohne Quelländerung in etwa 9 s.
- Gefundener Fehler, behoben in Commit `7abec39`: `vurecomp` gab `path::c_str()` mit `%s` aus. Unter Windows ist
  das `wchar_t*`.
- Tests bestanden: `analysis_tailcall`, `elf_bss`, `codegen_fallthrough` und `scripts/test_vu_codegen.py`
  (10 native und 10 Wasm-VU-Regressionen).
- ZLIB fehlt, deshalb wird `mgs_stages` übersprungen. Für WWR ist es nicht relevant.

## M3 – Runtime und Tests (00:59–01:00)

- `ps2runtime` und alle Tests bauen warnungsfrei. Für wgpu-native war eine CMake-Anpassung nötig: die
  MSVC-Importbibliothek `wgpu_native.dll.lib` statt `libwgpu_native.a`, und die DLL wird neben die
  Executables kopiert.
- ctest: 4 von 6 Tests bestehen. Die beiden fehlschlagenden sind in `TEST_RESULTS.md` erklärt; keiner liegt
  an Windows-Code.

## M4/M5 – Fenster, Grafik, Eingabe, Audio (vor 01:06)

- `WindowTarget`/`SurfaceTarget` haben die neue Art `Windows` (HINSTANCE + HWND), am Ende des Enums
  angehängt, damit die bestehenden int-Casts gültig bleiben.
- `gpu.cpp`: Surface aus `WGPUSurfaceSourceWindowsHWND`, Backend-Auswahl über `PS2_GPU_BACKEND`, und im
  Log stehen Backend und Adaptertyp.
- `window.cpp`: `SDL_MAIN_HANDLED`/`SDL_SetMainReady`, der Windows-Zweig für `SDL_SYSWM_WINDOWS`, und CPU-Zeit
  und RAM über `GetProcessTimes`/`GetProcessMemoryInfo`.
- Eingabe (SDL-Tastatur und GameController) und Audio (SDL-Queue, 48 kHz) laufen ohne Änderung.

## M6 – Wild Wild Racing (01:02–01:07)

- Die Prüfsummen der Original-Disc wurden vor der Arbeit festgehalten (`m6-original-checksums.txt`) und
  nach jedem Schritt erneut verglichen: unverändert.
- `disc.py iso` erzeugt aus der `.cue` in 3,9 s `games/wildwildracing/disc.iso` (512 MB).
- Gefundener Fehler, behoben in Commit `6ef3bd1`: `SYSTEM.CNF` von WWR trennt mit Tabulator (`BOOT2\t= …`).
  Der `sed`-Ausdruck in `port.sh` fand das Boot-Programm deshalb nicht. Jetzt gibt es einen Python-Parser in
  `disc.py` und `[[:space:]]` in den Shell-Skripten, dazu einen neuen Test.
- `scripts/port.py`: das plattformübergreifende Gegenstück zu `port.sh` für den nativen Build.
  - Erster Lauf: CMake las Backslashes in `-D`-Pfaden als Escape-Zeichen. Behoben, `port.py` übergibt
    jetzt Schrägstriche.
  - Zweiter Lauf: vollständig in 53 s. 69 Einheiten, ein Erkundungslauf ohne neue Einsprungpunkte,
    79 VU1-Programme.

## M7 – Spieltest (01:08–01:28)

- Headless mit Eingabeskript:
  - Intro-FMVs (IPU), Titel, Hauptmenü, Spielerwahl, Quick Race, „USA: Beginner“, Ladebildschirm
    und Rennen mit HUD, Countdown und Start/Ziel.
  - Keine fehlenden Code-Einsprungpunkte.
  - Neu aufgezeichnete VU1-Programme übersetzt: 90 gesamt.
- Zeitachse der Eingaben: START überspringt das Intro-FMV, das Titelmenü braucht ein START von etwa
  20 Frames Länge.
- Risiko R3 (Stack) wurde vorsorglich behoben: Der Web-Build gibt seinen Threads 16 MiB, Windows-Threads
  bekämen 1 MiB. Daher `/STACK:16777216`, im PE-Header geprüft.
- Fenstertest mit Vulkan:
  - Etwa 60 fps im Rennen.
  - Größenänderung und F11 hin und zurück funktionieren.
  - Am Frame-Limit endet das Programm sauber.
- DX12-Rauchtest: läuft ohne weiteren Code.
- Startskript `tools/run-wildwildracing.ps1` und `.cmd`:
  - Läuft mit PATH = nur System32.
  - Schließen per Fenster ergibt Exit-Code 0 ohne Restprozess.
- 54.000-Frame-Stabilitätslauf (01:28–01:40):
  - Exit-Code 0, keine Misses.
  - Der Rundentimer läuft im Takt weiter, es gibt kein Einfrieren.

## Gegenprobe Linux (01:32–01:34)

- Der Branch wurde in WSL (Ubuntu 24.04, clang 18) mit den dort vorhandenen Paketen gebaut. Es wurde
  nichts installiert.
- Die Linux-Fassung von wgpu-native liegt getrennt in `build/linux-check/wgpu`.
- Build einschließlich `ps2run` mit WWR-Code: bestanden.
- `gt3_core` besteht unter Linux; `gt3_state` scheitert dort genauso. Damit sind beide Windows-Fehlschläge
  eingeordnet.

## Kontrolle: andere Projekte und Original-Disc (01:41)

- Andere lokale Projekte wurden in dieser Arbeit nur gelesen, nicht verändert (geprüft über die Tool-Aufrufe
  und die Änderungszeitpunkte).
- Die Original-Disc ist unverändert; die Prüfsummen sind vor und nach der Arbeit gleich.

## M8 – Leistung

Siehe `PERFORMANCE.md`. Es war keine Optimierung nötig, weil die Zielrate erreicht wird. Deshalb wurde an
Genauigkeit und Synchronisation nichts geändert.

## Commits

| Commit | Inhalt |
|---|---|
| `6ef3bd1` | SYSTEM.CNF-Parser plus Test (plattformunabhängiger Fehler) |
| `7abec39` | `vurecomp`-Ausgabe von `path` |
| `c72b775` | `.gitattributes` (LF für `*.sh`), `logs/` ignoriert |
| `0aad812` | CMake: clang/MSVC-Ziel, wgpu-Importbibliothek, DLL-Kopie, 16-MiB-Stack |
| `35b1244` | GPU: HWND-Surface, `PS2_GPU_BACKEND` |
| `323e21a` | SDL-Fenster unter Windows |
| `2ef27e1` | `scripts/port.py` |
