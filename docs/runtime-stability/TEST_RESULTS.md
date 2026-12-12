# M3.1 – Testergebnisse

Stand: 2026-12-12 · Branch `fix/runtime-performance-audio` · Referenzspiel: Wild Wild Racing (USA)

Alle Fensterläufe nutzen das Szenario aus `BASELINE.md`, Abschnitt 3: automatische Eingabe bis ins aktive Rennen, ab Frame 5000 Gas mit Lenkimpulsen. Gemessen wurde mit dem Diagnose-Build des Endstands (F1–F4). Rennwerte gelten ab Frame 5000.

Abkürzungen:

- **Sek-1%:** Sekunden-1-%-low.
- **FZ-1%:** Frame-Zeit-1-%-low.
- **Stille:** stumm ausgegebene Audiozeit durch Unterläufe.

---

## 1. Kurze Prüfungen (9000–12 000 Frames)

| Test | Backend | Ergebnis |
|---|---|---|
| A/B ohne echte Tonausgabe (`SDL_AUDIODRIVER=dummy`), vorher | Vulkan | 45,65 fps, Minimum 27 fps, 401 Stalls, Acquire 31,9 %. Einbrüche auch ohne Audio-Gerät. |
| A/B ohne echte Tonausgabe, nachher | Vulkan | 59,78 fps, Minimum 59 fps, 0 Stalls im Rennen |
| Pause/Fortsetzen (5 × 3000 Frames Abstand, Test-Hook `PS2_PAUSE_TEST`) | Vulkan | 60,07 fps; alle Stalls und Unterläufe nach dem Start liegen im Kontext `pause` (Fortsetzen nach der Pause), keiner im Spiel |
| Pause/Fortsetzen | DX12 | 60,00 fps; wie Vulkan, dazu ein Stall von 54 ms beim Laden vor dem Rennen |
| F11 und Fenstergröße während des Rennens | Vulkan | 60,12 fps, kein Stall, längster Frame 40,5 ms; an den Markierungen höchstens 21,8 ms |
| F11 und Fenstergröße während des Rennens | DX12 | 60,04 fps, nach der Startphase kein Stall |
| Vollbild von Anfang an | DX12 | 59,46 fps; ein Ladeschritt vor dem Rennen mit 1,07 s Emulationsarbeit und ein Render-Hänger von 533 ms (siehe Abschnitt 4); im Rennen 60 fps |
| Menüstart über das Hauptmenü | Vulkan, DX12 | siehe Abschnitt 5 |

In der Startphase (erste 5 s) treten in allen Läufen einige Stalls von 50–70 ms auf, immer bei Frame 267–273. Das passiert beim ersten Erstellen der Shader-Pipelines und lag vorher genauso vor.

---

## 2. Langläufe, 3 × 15 Minuten pro Backend

59 000 Frames pro Lauf, Auswertung über Frames 5000–59 000 (900 s Rennen).

| Lauf | fps | Sek-min | Sek-1% | FZ-1% | P95 | P99 | max | Stalls > 50 ms | Sek < 55 | emul./real | Stille |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Vulkan 1 | 60,00 | 59 | 59 | 43,2 | 22,2 | 22,7 | 77,5 | 1 | 0 | 1,000 | 0 |
| Vulkan 2 | 59,99 | 53 | 59 | 42,9 | 22,2 | 22,7 | 184,1 | 1 | 1 | 1,000 | 6,7 ms/min |
| Vulkan 3 | 60,00 | 59 | 59 | 43,4 | 22,2 | 22,7 | 26,4 | 0 | 0 | 1,000 | 0 |
| DX12 1 | 60,00 | 59 | 59 | 43,4 | 22,2 | 22,7 | 26,2 | 0 | 0 | 1,000 | 0 |
| DX12 2 | 59,99 | 54 | 60 | 42,8 | 22,2 | 22,8 | 162,3 | 1 | 1 | 1,000 | 5,8 ms/min |
| DX12 3 | 59,79 | 28 | 51 | 33,0 | 22,2 | 22,8 | 588,0 | 12 | 11 | 0,997 | 208 ms/min |

Zeiten in ms.

In allen sechs Läufen gilt:

- Der Audio-Füllstand liegt im Mittel bei 80 ms.
- Es werden keine Samples verworfen.
- Es wird nie interpretiert.
- Der Arbeitsspeicher wächst nicht.

Vier der sechs Läufe erfüllen die Abnahmekriterien vollständig. Die Abweichungen in Vulkan 2, DX12 2 und vor allem DX12 3 sind einzelne Render-Hänger, siehe Abschnitt 4.

## 3. Stabilitätslauf, 30 Minuten (Vulkan)

113 000 Frames, Auswertung über Frames 5000–113 000 (1811 s).

| fps | Sek-min | Sek-1% | P99 | max | Stalls > 50 ms | Sek < 55 | emul./real | Stille | Speicher |
|---|---|---|---|---|---|---|---|---|---|
| 59,62 | 1 | 49 | 22,8 ms | 5095 ms | 42 | 28 | 0,994 | 377 ms/min | 696 → 697 MB |

Der Lauf endete regulär, ohne Absturz. Die Abweichungen sind Render-Hänger derselben Art wie in DX12 3, siehe Abschnitt 4.

---

## 4. Vereinzelte Render-Hänger in Langläufen

In einem Teil der Läufe blockierte der Render-Thread einzelne Frames für 50 ms bis 5,1 s. Der Emulations-Thread wartete dann auf die Präsentation (`emu_wait_present`), und der Ton setzte kurz aus. Die Ereignisse stehen im Kontext `loading`, weil das Spiel auch während des Rennens regelmäßig kleine Mengen von der Disc liest (Musik). Die Disc-Zeit dieser Frames beträgt aber nur 0,0–0,2 ms.

| Lauf | Uhrzeit | Hänger > 50 ms im Rennen |
|---|---|---|
| Vulkan 1 | 18:57–19:14 | 1 (78 ms) |
| DX12 1 | 19:14–19:30 | 0 |
| Vulkan 2 | 19:30–19:47 | 1 (184 ms) |
| DX12 2 | 19:47–20:03 | 1 (162 ms) |
| Vulkan 3 | 20:04–20:20 | 0 |
| DX12 3 | 20:20–20:37 | 12 (bis 588 ms), ab 20:28 |
| 30 min Vulkan | 20:37–21:08 | 42 (bis 5,1 s) |
| Kontrolllauf Vulkan (Messversion) | 21:11–21:27 | 0 |
| Menüstart Vulkan | 21:28–21:31 | 1 (804 ms) |
| Menüstart DX12 | 21:31–21:34 | 0 |
| Kontrolllauf DX12 (Messversion) | 21:34–21:50 | 0 |
| Endstand mit Markierung, Vulkan | 21:52–21:55 | 0 |

Was die Daten zeigen:

- **Keine Folge des Spielverlaufs.** Build, Eingabe und emulierter Ablauf sind in allen Läufen gleich (deterministisch), aber die Hänger fallen auf verschiedene Frames und treten in den meisten Läufen gar nicht auf.
- **Häufung nach Uhrzeit.** Die Hänger häufen sich ab etwa 20:28 Uhr in zwei aufeinanderfolgenden Läufen. Beide Backends sind betroffen, auch über Programmneustarts hinweg.
- **Wo die Zeit nicht steckt:** nicht in `wgpuSurfaceGetCurrentTexture`, nicht in `wgpuSurfacePresent`, nicht im Warten auf die GPU, nicht in Disc-Zugriffen. Der Arbeitsspeicher wächst nicht.
- **Was die Messversion zeigt:** Sie protokolliert jeden Render-Befehl und jeden wgpu-Aufruf über 30 ms. In zwei Läufen von je 15 Minuten trat kein Hänger auf, sie hat also nichts eingefangen.

Wahrscheinlich ist ein äußerer Einfluss auf den Präsentationspfad, zum Beispiel durch die Remote-Desktop-Sitzung oder andere Programme. Bewiesen ist das nicht.

Damit der persönliche Test die Stelle eingrenzen kann, markiert der Diagnose-Build jetzt jeden Render-Schritt über 30 ms mit seinem Namen. Die Markierung erscheint in der Spalte `marks` von `events.csv`:

- `slow_present`, `slow_gif` und weitere Namen für einzelne Render-Befehle;
- `slow_flush`, `slow_upload` und `slow_submit` innerhalb der GPU-Übergabe;
- `slow_acquire` und `slow_surface_present` an der Surface.

Mit niedriger Schwelle (`PS2_DIAG_SLOW_MS=8`) wurde die Markierung geprüft: Die Stalls der Startphase (Frames 266–273) tragen `slow_acquire|slow_present`.

---

## 5. Menüstart

Endstand, Start über das Hauptmenü im portablen Modus, dieselbe Eingabe über `PS2_MENU_TEST_PRESSES`, Rennen Frames 5000–9000:

| Backend | fps | Sek-min | Sek-1% | P99 | Stalls | emul./real | Stille |
|---|---|---|---|---|---|---|---|
| Vulkan | 59,35 | 18 | 59 | 23,2 ms | 1 (Render-Hänger 804 ms, siehe Abschnitt 4) | 0,989 | ein Aussetzer |
| DX12 | 60,00 | 59 | 60 | 23,2 ms | 0 | 1,000 | 0 |

Beim Laden der Strecke (vor dem Rennen) brauchte die Emulation im DX12-Lauf einmal 1,2 s für einen Frame (`emu_busy`). Dasselbe tritt auch beim CLI-Start auf, mit Werten zwischen 0,05 und 1,1 s. Das ist echte Ladearbeit des Spiels und gehört nicht zum Rennen.

---

## 6. Regression

| Prüfung | Ergebnis |
|---|---|
| Windows, Build ohne UI (`native-wildwildracing`) | baut ohne Warnungen |
| Windows, Build mit UI und Test-Hooks (`native-wildwildracing-ui`) | baut ohne Warnungen |
| Windows, Diagnose-Build | baut ohne Warnungen |
| Normale Builds frei von Diagnose | `PS2_DIAGNOSTICS=OFF`, keine Diagnose-Texte im Binary, kein Startskript im Ausgabeordner |
| `ctest` Windows (UI-Build und Diagnose-Build) | 8 von 10 bestanden; nur `gt3_state` und `gt3_core` schlagen fehl (bekannt, unverändert) |
| Determinismus Windows, 7500 Frames headless | ohne und mit UI identisch mit M3: 36 883 600 033 Zyklen im ersten Aufruf, 36 883 589 663 im Endstand mit frischer Memory Card (M3-Binary im selben Aufruf ebenfalls 36 883 589 663) |
| Bildvergleich headless, 11 000 Frames, Bild alle 200 Frames | 55 von 55 Bildern bitgleich mit dem Stand vor den Korrekturen (nach F2 und nach F4 geprüft), gleiche Zykluszahl 54 086 997 146 |
| Headless 60 000 Frames | läuft durch, bleibt im Rennen (294 935 784 248 Zyklen) |
| Linux (WSL), Build ohne UI und mit UI | Exit 0 |
| `ctest` Linux | 9 von 10 bestanden; nur `gt3_state` schlägt fehl (bekannt) |
| Linux, Diagnose-Build | übersetzt; `start-diagnostics.sh` wird kopiert |
| Determinismus Linux, 1500 Frames | 7 390 676 414 Zyklen ohne und mit UI, identisch mit M3 |
| Guard-Prüfung aller neuen Commits | keine Funde (keine Spieldaten, keine ELF, keine Images, kein generierter Code, keine privaten Pfade) |

### 6.1 Nach F5 (SPU2-DMA, 2026-12-12)

| Prüfung | Ergebnis |
|---|---|
| Windows, alle drei Builds (ohne UI, mit UI, Diagnose) | bauen ohne Warnungen |
| `ctest` Windows (UI-Build) | 8 von 10; nur `gt3_state` und `gt3_core` (bekannt) |
| Determinismus Windows, 7500 Frames headless | dreimal 36 883 590 286 Zyklen (zweimal ohne UI, einmal mit UI). Vorher 36 883 589 663; die Differenz von 623 Zyklen entsteht beim Ende der Menümusik, wo jetzt die DMA-Flut entfällt |
| Rennen, 9000 Frames headless | 44 256 422 005 statt 44 256 450 225 Zyklen; Ausgabe ohne Gleichanteil, 0,1–2,5 % statt 90–99 % geclippt (Messung pro 10 s mit `PS2_DUMP_AUDIO`) |
| Rennen, 20 000 Frames headless | läuft durch; bei jedem der drei Musikstopps genau eine gehaltene Übertragung, keine später mit alten Daten ausgeführt |
| Linux (WSL), Builds ohne/mit UI und Diagnose-Build | Exit 0 |
| `ctest` Linux | 9 von 10; nur `gt3_state` (bekannt) |
| Determinismus Linux, 1500 Frames | 7 390 676 414 Zyklen ohne und mit UI, unverändert (die Menümusik endet erst später) |
| Hörprobe Soundeffekte | bestanden im zweiten persönlichen Test (Abschnitt 6.2) |

### 6.2 Persönliche Tests am lokalen Bildschirm (Diagnose-Build mit UI, Menüstart)

| Test | Stand | Ergebnis |
|---|---|---|
| 1 (2026-12-12, nach F1–F4) | 9718 Frames, 161,6 s | 60,12 fps, 1,002× Echtzeit, längster Frame 99,7 ms; Ereignisse nur `startup` und `loading` (2 Stalls, 2 Unterläufe), 16,8 ms Stille pro Minute; keine F9-Markierung. Eindruck: keine Ruckler, Musik gut, **Motor- und Crash-Geräusche fehlen** → H13/F5 |
| 2 (2026-12-12, nach F5) | 5347 Frames, 88,8 s | 60,23 fps, 1,004× Echtzeit, längster Frame 79,0 ms; 4 Stalls von 50–79 ms, alle im Kontext `loading` (Sekunde 22–25, Emulationsarbeit beim Laden), 1 Unterlauf beim Start, 14,4 ms Stille pro Minute; keine F9-Markierung, kein Ereignis im Spielverlauf. Eindruck: **Spieltest erfolgreich**, Soundeffekte hörbar |

Die Render-Hänger aus den Langläufen (Abschnitt 4) traten am lokalen Bildschirm in beiden Tests nicht auf. Die Diagnosedateien bleiben lokal.

## 7. Nicht getestet

- **Web-Build:** nicht gebaut, weil emsdk auf diesem Rechner nicht eingerichtet ist. F1 ändert dort nichts. F2 und F4 sind plattformunabhängiger Renderer-Code; ihre Ergebnisgleichheit ist headless nachgewiesen.
- **macOS:** kein Gerät. F1 betrifft macOS genauso wie Windows (Condition Variable), ist dort aber nicht ausgeführt worden.
- **Lokaler Bildschirm:** Alle Fensterläufe liefen in einer Remote-Desktop-Sitzung.
- **Echte Bedienung:** Controller, mehrere Strecken, Rückkehr ins Menü nach einem Rennen.
- **Subjektiver Ton:** Knacken oder Verzerrung ohne Unterlauf erfasst kein Zähler.

Alle Punkte gehören zur persönlichen Prüfung (`FINAL_REPORT.md`).
