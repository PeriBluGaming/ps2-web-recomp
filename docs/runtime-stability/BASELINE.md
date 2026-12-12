# M3.1 – Baseline

Stand: 2026-12-11 · Branch `fix/runtime-performance-audio` · Referenzspiel: Wild Wild Racing (USA, SLUS-20108)

Dieses Dokument beschreibt die Messumgebung, das reproduzierbare Szenario, die Messmethoden mit ihren Schwellen und die Baseline vor den Korrekturen. Ergebnisse nach den Korrekturen stehen in `PERFORMANCE.md` und `TEST_RESULTS.md`.

---

## 1. Referenzsystem

| Komponente | Stand |
|---|---|
| CPU | AMD Ryzen 7 5800X, 8 Kerne / 16 Threads |
| GPU | NVIDIA GeForce RTX 2060 SUPER, 8 GB, Treiber 610.88 (32.0.16.1088), Leistungsgrenze 184 W |
| RAM | 32 GB |
| Betriebssystem | Windows 11 Pro, Build 26300 |
| Energieprofil | „Höchstleistung“ (nur gelesen, nicht verändert) |
| Anzeige | 1920 × 1080 bei 60 Hz; die Sitzung lief über einen virtuellen Bildschirm (Remote-/Virtual-Desktop-Treiber) |
| Compiler | clang 23.1.7 (Release, Ninja), CMake 4.4.2 |
| Bibliotheken | SDL 2.32.10, wgpu-native v29.0.1.1 |

Es wurden keine Treiber, BIOS-Einstellungen, Energieprofile, Defender-Einstellungen oder sonstigen systemweiten Einstellungen verändert. Es wurde nichts mit Administratorrechten installiert. Die GPU-Auslastung wurde mit dem bereits vorhandenen `nvidia-smi` nur gelesen.

Hinweis: Die Fenster liefen in einer Remote-Desktop-Sitzung. Das Präsentieren der Bilder kann sich dort von einer lokalen Sitzung unterscheiden, deshalb ist die persönliche Gegenprobe am lokalen Bildschirm vorgesehen (`FINAL_REPORT.md`, Testanleitung).

---

## 2. Varianten

| Kürzel | Binary | Beschreibung |
|---|---|---|
| `orig` | Original-Windows-Port (Stand `feature/native-windows-support`) | ohne UI, ohne Diagnose |
| `m3noui` | M3-Stand (`9529791`), `PS2_UI=OFF` | ohne UI |
| `m3ui` | M3-Stand, `PS2_UI=ON`, `PS2_TEST_HOOKS=ON` | Start über die Kommandozeile |
| `before` | M3-Stand + Diagnose + Test-Hook, ohne Korrekturen | detaillierte Baseline, CLI- und Menüstart |
| `fixed` | M3.1 mit Korrekturen F1–F4 + Diagnose | Ergebnis |

Jede Variante wurde mit Vulkan und DirectX 12 gemessen (`PS2_GPU_BACKEND=vulkan|dx12`). Der Menüstart lief im portablen Modus mit einem leeren `userdata`-Ordner. Echte Spielstände des Nutzers blieben unberührt.

---

## 3. Reproduzierbares Szenario

Alle Fensterläufe bekommen dieselbe Eingabe. Auf der Kommandozeile geschieht das über `--press`, beim Menüstart über den Test-Hook `PS2_MENU_TEST_PRESSES`:

| Frames | Eingabe | Spielphase |
|---|---|---|
| 0–2700 | keine | Start, Logos, Intro/FMV |
| 2700, 2850, 3000 | Start (20 Frames) | Titelbild, In-Game-Hauptmenü |
| 3200–4900 | Kreuz alle 90 Frames | Menüs, Fahrzeugwahl, Laden der Strecke |
| ab ca. 4000 | – | Rennstart („READY“), Countdown |
| ab 5000 | Kreuz gehalten (Gas), alle 120 Frames 25 Frames Stick links | aktiv gefahrenes Rennen |

Die Lenkfolge wurde headless mit Bildern alle 200 Frames geprüft. Das Fahrzeug fährt über die Strecke und passiert wiederholt Checkpoints. Mit nur gehaltenem Gas bleibt es ab etwa Frame 7000 an einer Begrenzung hängen; mit Lenken nur nach rechts erscheint „WRONG WAY“. Die frühere Messfolge der Windows-Port-Doku endete bei Frame 5000, das Auto stand danach oder fuhr falsch herum. Deshalb zeigte sie im Rennen 60 fps.

Phasen in der Auswertung:

- Menü: Frames 1500–3900
- Rennen: Frames 5000–9000 (≈ 67 s, kurze Läufe) beziehungsweise bis zum Ende der langen Läufe

Lade- und Pausenstrecken werden getrennt ausgewiesen (siehe Ereigniskontext unten).

---

## 4. Messmethoden

### 4.1 Grobmessung ohne Diagnose-Build

Der Fenstertitel aller Builds zeigt einmal pro Sekunde fps, CPU, GPU, Leerlaufanteile der Threads, RAM und Audio-Füllstand. Ein PowerShell-Skript liest ihn von außen einmal pro Sekunde. Damit lassen sich auch die unveränderten Baseline-Binaries ohne Eingriff messen. Daraus folgen: mittlere fps, minimale Sekunden-fps und Sekunden unter 55 fps.

### 4.2 Diagnose-Build (`PS2_DIAGNOSTICS=ON`)

Für jeden emulierten Frame wird ein Datensatz geschrieben. Zeiten werden mit `std::chrono::steady_clock` gemessen (monoton, hochauflösend). Die Zähler sind atomar, und ein Hintergrund-Thread schreibt die CSV-Dateien alle 500 ms; kein synchrones Logging auf den heißen Pfaden. Gemessen werden:

- Frame-Zeit (Abstand der VBlanks auf dem Emulations-Thread), emulierte und präsentierte fps, Verhältnis emulierter zu realer Zeit;
- Wartezeiten des Emulations-Threads: auf den Render-Thread (`post_present`), auf den VU-Thread, auf volle Queues, auf Readbacks, im Pacing;
- VU- und Render-Thread: Leerlauf, Arbeit, Präsentationen; `wgpuSurfaceGetCurrentTexture` (Acquire), `wgpuSurfacePresent`, GPU-Wartezeiten;
- Audio: erzeugte, verworfene und abgespielte Samples, Stille durch Unterlauf, Callbacks, längster Abstand zwischen zwei Callbacks, Füllstand der Host-Queue;
- Disc-Zugriffe (Anzahl, Bytes, Zeit), Einsprünge in den EE-Interpreter, interpretierte VU1-Aufrufe;
- einmal pro Sekunde: CPU des Prozesses und jedes Threads, GPU-Auslastung (Zeitstempel-Abfragen), Arbeitsspeicher.

Ergänzend: `PS2_GPU_PROFILE=<von>,<bis>,<datei>` (bereits vorhanden) für die GPU-Zeit jedes Compute-Passes, und `nvidia-smi` alle 500 ms für Auslastung, Takt und Leistungsaufnahme.

### 4.3 Automatische Ereigniserkennung

| Ereignis | Schwelle |
|---|---|
| `stall` | ein Frame länger als 50 ms (mehr als drei Frame-Perioden) |
| `slow` | Mittel der letzten 60 Frames unter 90 % der Bildrate (54 fps bei NTSC, 45 fps bei PAL), Ende bei 95 % (57 bzw. 47,5 fps) |
| `underrun` | das Audio-Gerät bekommt Stille, obwohl nicht pausiert; Unterläufe innerhalb von 30 Frames zählen als ein Ereignis |

Jedes Ereignis bekommt eine Zeile in `events.csv` und eine eigene Datei mit den 300 Frames davor und danach (Ringpuffer der letzten 3600 Frames). Kontext: `startup` (erste 5 s), `pause` (Pause oder Fortsetzen in der Nähe), `window` (Größenänderung, Vollbild, Verschieben oder Fokuswechsel des Fensters), `loading` (Disc-Zugriffe in der Nähe), sonst `gameplay`; dazu `+user_mark`, wenn der Spieler mit F9 markiert hat. Pausierte Frames setzen das gleitende Fenster zurück und zählen nicht als Einbruch.

### 4.4 Kennzahlen

- **Frame-Zeit**: Mittel, Median, P95, P99, Maximum der Abstände der VBlanks.
- **1 % low**: zwei Definitionen, die beide berichtet werden:
  - Sekunden-1-%-low: niedrigste 1 % der Bildraten aus ganzen Sekunden;
  - Frame-Zeit-1-%-low: Kehrwert des Mittels der langsamsten 1 % der Frame-Zeiten.
- **Einbrüche**: Sekunden unter 55 und unter 45 fps, Stalls über 50 und 100 ms.
- **Unterläufe**: stumm ausgegebene Sample-Frames pro Minute.

### 4.5 Was automatisiert ist und was persönlich geprüft werden muss

Automatisiert: das gesamte Szenario bis ins aktive Rennen, Vulkan und DX12, CLI- und Menüstart, Fenster und Vollbild, alle Zahlen oben, Bildvergleiche headless.

Persönlich zu prüfen: der subjektive Eindruck von Bild- und Tonfluss am lokalen Bildschirm (nicht über Remote Desktop), Knacken oder Verzerrung, die kein Zähler erfasst, Controller-Eingabe, echte Rennen über mehrere Strecken und die Rückkehr ins Menü mit echter Bedienung.

---

## 5. Baseline-Ergebnisse

### 5.1 Grobmessung (Fenstertitel, Rennen, letzte 63 s eines 9000-Frame-Laufs)

| Variante | Vulkan Mittel / Minimum | DX12 Mittel / Minimum |
|---|---|---|
| `orig` | 48,1 / 29,3 fps | 49,2 / **27,6** fps |
| `m3noui` | 49,2 / 28,9 fps | 49,4 / 28,7 fps |
| `m3ui` | 48,6 / 29,2 fps | 49,1 / 30,3 fps |

In jeder Variante lagen etwa 37 von 63 Sekunden unter 55 fps. Die Einbrüche sind also **älter als die UI**. Sie stecken schon im Original-Windows-Port und hängen nicht vom Backend ab.

### 5.2 Diagnose-Build `before` (Rennen, Frames 5000–9000)

| Lauf | fps | Stalls > 50 ms | emulierte / reale Zeit |
|---|---|---|---|
| CLI Vulkan | 45,6 | 377 | 0,76 |
| CLI DX12 | 46,8 | 408 | 0,78 |
| Menüstart Vulkan | 45,2 | 375 | 0,75 |
| Menüstart DX12 | 46,5 | 375 | 0,78 |
| CLI Vulkan, Audiotreiber `dummy` | 45,7 (Minimum 27) | 401 | 0,76 |

Weitere Werte im Rennen:

- **Audio:** etwa 11 450 stumme Sample-Frames pro Sekunde, also rund 23 % Stille.
- **Emulations-Thread:** wartet 75–79 % der Zeit auf den Render-Thread (`post_present`).
- **Render-Thread:** steckt 31–38 % der Zeit in `wgpuSurfaceGetCurrentTexture`.
- **GPU:** laut `nvidia-smi` dauerhaft bei 100 %.
- **Kein Einfluss:** Die Disc fällt nicht ins Gewicht (446 Zugriffe, zusammen 6,9 ms). EE-Interpreter und VU1-Interpreter werden nie angesprungen.
- **Eigentliche Emulationsarbeit:** etwa 3,3 ms pro Frame.

Im Menü (Frames 1500–3900) lief `before` mit 58,5 fps, 79–94 Stalls und etwa 2,5 % Stille.

Der Lauf mit dem Audiotreiber `dummy` zeigt, dass die Einbrüche auch ohne echte Tonausgabe auftreten. Der Ton ist also Folge, nicht Ursache (siehe `ROOT_CAUSE_ANALYSIS.md`).
