# M3.1 – Performance

Stand: 2026-12-11 · Branch `fix/runtime-performance-audio` · Referenzspiel: Wild Wild Racing (USA)

Dieses Dokument enthält die Messwerte vor und nach den Korrekturen F1–F4 und beschreibt die Diagnose-Werkzeuge mit ihrem Overhead. Messumgebung, Szenario und Definitionen der Kennzahlen stehen in `BASELINE.md`. Die vollständige Testliste steht in `TEST_RESULTS.md`.

---

## 1. Vorher / Nachher im Rennen

Diagnose-Build, Rennen ab Frame 5000, Fenster 1280 × 960, Audio über WASAPI.

| Kennzahl | vorher (`before`) | nachher (F1–F4), Vulkan | nachher (F1–F4), DX12 |
|---|---|---|---|
| mittlere Bildrate | 45,6 / 46,8 fps | 60,0 fps | 60,0 fps |
| schlechteste Sekunde | 28–30 fps | 59 fps | 59–60 fps |
| Sekunden-1-%-low | ≈ 30 fps | 59 fps | 59 fps |
| Stalls > 50 ms (67 s Rennen) | 377 / 408 | 0 | 0 |
| emulierte / reale Zeit | 0,76 / 0,78 | 1,000 | 1,000 |
| Stille durch Unterläufe | ≈ 23 % | 0 | 0 |
| Frame-Zeit P99 | 35,7 ms | 22,7 ms | 22,7 ms |
| Emulations-Thread wartet auf Render-Thread | 75–79 % | 0,0 % | 0,0 % |
| Render-Thread in `GetCurrentTexture` | 31–38 % | 0,1 % | 0,1 % |
| Render-Thread beschäftigt | – | 26–30 % | 28–32 % |
| GPU-Auslastung (`nvidia-smi`) | 100 % | ≈ 42 % / 54 W | ≈ 39 % / 51 W |
| Audio-Füllstand im Mittel | schwankend, oft 0 | 80 ms | 80 ms |

Werte nach den Korrekturen stammen aus den drei 15-Minuten-Läufen pro Backend (`TEST_RESULTS.md`, Abschnitt 3), die Werte davor aus den 67-Sekunden-Rennen in `BASELINE.md`.

### Schrittweise Wirkung (Vulkan, Rennen)

| Stand | fps | Stalls | Bemerkung |
|---|---|---|---|
| vorher | 45,6 | 377 | GPU 100 %, Emulation wartet auf Präsentation |
| + F1 | ≈ 46 | viele | Menü jetzt 60,0 fps ohne Stalls; im Rennen begrenzt die GPU |
| + F2 | 60,0 | 0 | GPU 100 % → ≈ 60 %; Frames noch paarweise (P99 35,7 ms) |
| + F3 | 60,0 | 0 | P99 35,7 → 23,4 ms, Maximum 38,8 → 24,1 ms |
| + F4 | 60,0 | 0 | DX12: letzte Stalls weg, GPU 64 % → 39 %; Render-Thread 42 → 26 % (Vulkan) |

### Ein einzelner Thread als Gegenprobe

Mit `PS2_ONE_THREAD=1` laufen Emulation und Renderer auf dem Haupt-Thread, ohne getrennten Emulations-Thread. Vorher lief das Rennen dort mit 41,1 fps, nachher mit 59,26 fps (5 von 67 Sekunden unter 55 fps; Stand F1–F3). Die GPU-seitigen Korrekturen wirken also unabhängig von der Thread-Aufteilung.

---

## 2. Frame-Zeiten

Gemessen wird der Abstand der VBlanks auf dem Emulations-Thread. Nach F3 verteilen sich die Frame-Zeiten im Rennen so:

| Mittel | Median | P95 | P99 | Frame-Zeit-1-%-low |
|---|---|---|---|---|
| 16,67 ms | 16,85 ms | 22,2 ms | 22,7 ms | ≈ 43 fps |

Die Frame-Zeit-1-%-low (Kehrwert des Mittels der langsamsten 1 % der Frames) liegt bei 43 fps, obwohl jede Sekunde 59–60 Bilder hat. Dafür gibt es einen Grund: Das Spiel rechnet in einem Vier-Frame-Rhythmus abwechselnd leichte (≈ 0,5 ms) und schwere (≈ 4–5 ms) Frames. Die Uhr in `pace()` hält die Frist, aber der Abstand zweier VBlanks enthält die Arbeit des Frames. Deshalb schwankt er zwischen etwa 11 und 22 ms um die Periode von 16,7 ms, ohne dass Frames verloren gehen.

Wer diesen Rest ebenfalls entfernen will, müsste das fertige Bild bis zur Frist zurückhalten. Das kostet bis zu einen Frame Eingabelatenz und wurde deshalb nicht umgesetzt (`FIXES.md`, F3). Ob der Rest am lokalen Bildschirm sichtbar ist, klärt die persönliche Prüfung.

Vor F3 lag die Frame-Zeit-1-%-low bei etwa 28 fps (paarweise Frames mit Lücken von 22–26 ms und einzelnen von 36 ms).

---

## 3. CPU, GPU und Speicher

Rennen, F1–F4, Vulkan, 30-Minuten-Lauf (Werte aus `seconds.csv`, Prozent eines Kerns):

| Thread | CPU |
|---|---|
| Render (Haupt-Thread) | ≈ 32 % |
| VU1 | ≈ 28 % |
| Emulation (EE/IOP) | ≈ 20–25 % |
| Prozess gesamt | ≈ 80–89 % |

- Arbeitsspeicher: 696–697 MB vom Beginn des Rennens bis zum Ende des 30-Minuten-Laufs; kein Wachstum.
- GPU: laut Zeitstempel-Abfragen 32–43 % beschäftigt.
- Die zusätzliche CPU-Last von F3 (Aktivwarten in den letzten 1,5 ms vor der Frist) beträgt etwa 2,6 % eines Kerns.

---

## 4. Diagnose-Werkzeuge

### 4.1 Diagnose-Build

```
cmake -S . -B build/diag -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS2_UI=ON -DPS2_DIAGNOSTICS=ON <weitere Optionen wie im normalen Build>
cmake --build build/diag
```

`PS2_DIAGNOSTICS` ist standardmäßig aus. In normalen Builds werden alle Messaufrufe zu leeren Inline-Funktionen. Das Binary enthält dann keinen Diagnose-Code und keine Diagnose-Texte, und das Startskript wird nicht kopiert.

### 4.2 Aufzeichnen

Im Diagnose-Build liegt neben `ps2run` das Skript `start-diagnostics.bat` (Windows) beziehungsweise `start-diagnostics.sh` (Linux). Es setzt `PS2_DIAG` auf den Ordner `diagnostics` neben dem Programm und startet es. Ohne Argumente öffnet sich das Hauptmenü, Argumente werden an `ps2run` weitergereicht. Jede Sitzung bekommt einen eigenen Unterordner mit Datum und Uhrzeit.

Während des Spiels setzt **F9** eine Markierung (Ereigniskontext `+user_mark`, Logzeile auf der Konsole). Damit lässt sich ein gefühlter Ruckler später in den Daten wiederfinden.

Die Daten bleiben lokal. Nichts wird hochgeladen.

### 4.3 Dateien

| Datei | Inhalt |
|---|---|
| `summary.txt` | Klartext-Übersicht: Frames, mittlere Bildrate, Verhältnis zur Echtzeit, Audio pro Sekunde, Stille pro Minute, längster Frame, Ereignisse nach Typ und Kontext |
| `frames.csv` | ein Datensatz pro emuliertem Frame (Zeiten, Wartezeiten, Audio, Disc, Markierungen) |
| `seconds.csv` | ein Datensatz pro Sekunde: CPU des Prozesses und jedes Threads, GPU-Auslastung, Arbeitsspeicher |
| `events.csv` | ein Datensatz pro Ereignis (`stall`, `slow`, `underrun`) mit Kontext und vorherrschender Wartezeit |
| `event_NNNN_typ.csv` | die 300 Frames vor und nach dem Ereignis |

Die Spalte `marks` enthält neben F9 (`user`), Pause und Fenstereignissen auch Namen langsamer Render-Schritte. Jeder Render-Befehl (`slow_present`, `slow_gif` und weitere), die GPU-Übergabe (`slow_flush`, `slow_upload`, `slow_submit`) Acquire und Present an der Surface (`slow_acquire`, `slow_surface_present`) sowie die Teile eines Present-Befehls (`slow_present_host` für die Statistik des Hosts, `slow_present_gs` für die Ausgabe und darin `slow_present_rest` für alles nach dem Flush) markieren den Frame, wenn sie länger als 30 ms dauern. Die Schwelle ist mit `PS2_DIAG_SLOW_MS=<ms>` einstellbar.

### 4.4 Overhead

| Messung | ohne Diagnose | mit Diagnose |
|---|---|---|
| Bildrate im Rennen (Fenstertitel) | 60,0 fps | 60,0 fps |
| Prozess-CPU | 88 % | 87 % |

Ein Unterschied liegt innerhalb der Streuung und ist nicht messbar. Die Zähler sind atomare Additionen, und alle Dateien schreibt ein Hintergrund-Thread alle 500 ms.

### 4.5 Weitere Werkzeuge

- `PS2_GPU_PROFILE=<von>,<bis>,<datei>`: GPU-Zeit jedes Compute-Passes für einen Frame-Bereich (höchstens 2048 Abfragen pro Submit). Bei tausenden kleinen Dispatches unterschätzt es die echte Zeit, weil die Lücken zwischen den Pässen fehlen.
- Fenstertitel aller Builds: fps, CPU, GPU, Leerlauf der Threads, RAM und Audio-Füllstand einmal pro Sekunde.
