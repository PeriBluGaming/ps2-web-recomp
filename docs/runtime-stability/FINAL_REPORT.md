# M3.1 – Abschlussbericht „Runtime Performance & Audio Stability“

Stand: 2026-12-12 · Branch `fix/runtime-performance-audio` (lokal, nicht gepusht) · Referenzspiel: Wild Wild Racing (USA)

---

## 1. Zusammenfassung

Beide Probleme aus dem Spieltest nach M3 sind auf ihre Ursachen zurückgeführt und behoben:

- **P2 (Einbrüche bis 27 fps im Rennen):** Zwei unabhängige Fehler addierten sich.
  - Verlorene Weckrufe zwischen den Threads unter Windows (F1).
  - Ein GPU-Renderer, der Rennszenen in rund 2000 Mini-Dispatches pro Frame zerlegte (F2). Nach F2 kam eine unnötige Vordekodierung von Texturen zum Vorschein, die unter DirectX 12 noch knapp über dem Budget lag (F4).
  - Das Problem bestand schon im Original-Windows-Port. Es hängt weder an der UI noch am Grafik-Backend.
- **P1 (schlechter Ton im Rennen):** direkte Folge von P2. Der Soundchip erzeugt Samples im Takt der emulierten Zeit. Lief die Emulation mit 0,76× Echtzeit, fehlten 23 % der Samples, und das Gerät spielte Stille. Mit P2 verschwindet P1.
- **Mikroruckeln:** Das Frame-Pacing gab Frames paarweise frei. Es läuft jetzt nach einer gleichmäßigen Uhr, die die Audio-Queue nur nachregelt (F3).
- **Nachtrag aus dem persönlichen Test (2026-12-12):** Das Rennen lief ruckelfrei (60,1 fps, 1,002× Echtzeit), und die Musik klang gut. Motor- und Crash-Geräusche fehlten aber. Ursache war ein älterer SPU2-Fehler (H13): Nach dem Ende der Menümusik überschrieb deren Datenstrom den ganzen Soundspeicher samt Effektbank. Behoben mit F5. Der zweite persönliche Test war erfolgreich: 60,2 fps, Effekte hörbar, keine Ereignisse im Spielverlauf, keine Render-Hänger (`TEST_RESULTS.md`, Abschnitt 6.2).

Ergebnis im Rennen, Vulkan und DX12:

- 60,0 fps statt 45–47 fps;
- schlechteste Sekunde 59 statt 28 fps;
- Emulation wieder 1,000× Echtzeit;
- keine Unterläufe mehr;
- GPU-Last etwa 40 % statt 100 %.

Alle Korrekturen sind allgemein, und keine ist auf Wild Wild Racing zugeschnitten. F1–F4 verändern die Emulationssemantik nicht, und headless sind alle Bilder bitgleich. F5 bildet ein Verhalten der SPU2 genauer nach und ändert deshalb die Zykluszahlen leicht. Kein Puffer wurde vergrößert, keine Synchronisation entfernt, nichts übersprungen oder verworfen.

**Offen:** In einem Teil der Langläufe traten vereinzelt Render-Hänger von 50 ms bis 5 s auf. Sie lassen sich mit identischem Build und identischer Eingabe nicht reproduzieren und häufen sich zu bestimmten Uhrzeiten. Abschnitt 6 beschreibt den Stand.

---

## 2. Ursachen

| Nr. | Ursache | Wirkung | Nachweis |
|---|---|---|---|
| H1 | `Ring::post()` weckte unter Windows/macOS mit `atomic::notify_all`, der Verbraucher schlief auf einer Condition Variable | VU-Thread wachte erst nach 50 ms Timeout auf; Schübe im Menü, Stalls im Rennen | VU-Leerlauf pro Wartephase exakt 50,5–51,8 ms; nach F1 im Menü 101 → 0 Stalls |
| H11 | Abhängigkeitsprüfung auf Seitenebene schloss nach jedem Sprite einen Batch, wenn die Textur im unbenutzten oberen Byte des 24-Bit-Framebuffers lag | ~590 Batches à 2,5 Primitive pro Frame, GPU 100 % durch Dispatch-Latenz, Acquire blockiert | GPU-Profil, Batch-Abbruchgründe; nach F2 60 fps, GPU ≈ 60 % |
| H12 | Vordekodierung jeder Textur großer Batches, auch bei einmaligem Lesen | ~2000 Decode-Dispatches in jedem zweiten Frame; DX12 knapp über Budget | nach F4 2038 → ≈ 70 Pässe, DX12 ohne Stalls |
| H2 | Pacing direkt an der stufenweise fallenden Audio-Queue | Frames paarweise, P99 35,7 ms | nach F3 P99 23,4 ms |
| P1 | SPU2 erzeugt 48 000 Samples pro *emulierter* Sekunde | bei 0,76× Echtzeit 23 % Stille | Unterläufe enden mit P2; A/B ohne Audio-Gerät zeigt dieselben Einbrüche |
| H13 | Block-DMA zur SPU2 lief auch bei Transfermodus „Stop“ und meldete sofort Ende | Musikstrom überschreibt den ganzen SPU-RAM, Effekt-Stimmen geben Vollausschlag aus, Ausgabe zu 90–99 % geclippt, Effekte unhörbar | SPU-RAM enthält an den Startadressen der Effekte PCM; nach F5 kein Gleichanteil, 0,1–2,5 % Clipping |

Ausgeschlossen wurden UI und Host-Lebenszyklus, Grafik-Backend, Disc-Zugriffe, Emulationslast, Interpreter und VU-Last. Die Einzelheiten stehen in `ROOT_CAUSE_ANALYSIS.md`.

---

## 3. Korrekturen

| Nr. | Korrektur | Datei |
|---|---|---|
| F1 | Weckruf passend zum Warten des Verbrauchers, auf jeder Plattform | `runtime/src/gs/queue.cpp`, `queue.hpp` |
| F2 | Kein Batch-Abbruch, wenn eine Textur nur das obere Byte eines PSMCT24-Framebuffers liest (das der Shader dort nie schreibt) | `runtime/src/gs/gpu/gpu.cpp` |
| F3 | Frame-Pacing nach gleichmäßiger Uhr; Audio-Queue regelt höchstens ± 5 % nach | `host/window.cpp` |
| F4 | Vordekodierung nur, wenn die gelesene Fläche mindestens die Texelzahl erreicht | `runtime/src/gs/gpu/gpu.cpp` |
| F5 | SPU2: Block-DMA wartet, solange `ATTR` den Transfermodus „Stop“ zeigt; Savestate-Version 9 | `runtime/src/iop/spu2.cpp`, `runtime/src/system.cpp` |

Dazu kommen die optionale Diagnose (`PS2_DIAGNOSTICS`, Standard aus), Startskripte für die Diagnose, der Test-Hook `PS2_MENU_TEST_PRESSES` und eine Korrektur der Build-Anleitung. Einzelheiten stehen in `FIXES.md`.

---

## 4. Vorher / Nachher

| Kennzahl (Rennen) | vorher | nachher |
|---|---|---|
| mittlere Bildrate | 45,6 (Vulkan) / 46,8 (DX12) fps | 60,0 / 60,0 fps |
| schlechteste Sekunde | 28–30 fps | 59 fps |
| Sekunden-1-%-low | ≈ 30 fps | 59 fps |
| Stalls > 50 ms pro 67 s | 377 / 408 | 0 |
| emulierte / reale Zeit | 0,76 / 0,78 | 1,000 |
| Stille durch Unterläufe | ≈ 23 % | 0 |
| Frame-Zeit P99 | 35,7 ms | 22,7 ms |
| GPU-Auslastung | 100 % | ≈ 40 % |
| Arbeitsspeicher über 30 min | – | 696 → 697 MB |

Die Frame-Zeit-1-%-low liegt bei etwa 43 fps. Sie misst den Abstand der VBlanks auf dem Emulations-Thread, und dieser schwankt durch die wechselnde Arbeit pro Frame (Vier-Frame-Rhythmus des Spiels) zwischen 11 und 22 ms. Jede Sekunde hat trotzdem 59–60 Bilder. Einzelheiten stehen in `PERFORMANCE.md`, Abschnitt 2.

### Abnahmekriterien

| Kriterium | Ergebnis |
|---|---|
| ≈ 60 fps im Mittel | erfüllt (59,6–60,0 in allen Langläufen) |
| 1 % low ≥ 55 | Sekunden-Definition: erfüllt in 5 von 7 Langläufen (59–60); Frame-Zeit-Definition: nicht erfüllt (≈ 43, siehe oben) |
| keine Einbrüche auf 27 fps | im Spielverlauf erfüllt; Ausnahme sind die nicht reproduzierbaren Render-Hänger (Abschnitt 6) |
| emulierte ≈ reale Zeit | erfüllt (0,994–1,000) |
| keine regelmäßigen Unterläufe | erfüllt; Unterläufe nur in der Startphase und bei den Hängern |
| keine Abstürze, keine Lecks | erfüllt (alle Läufe regulär beendet, Speicher konstant) |

---

## 5. Plattformen

| Plattform | Stand |
|---|---|
| Windows, Vulkan und DX12 | gemessen, Fenster und Vollbild, CLI- und Menüstart |
| Linux (WSL) | Builds ohne/mit UI und Diagnose-Build übersetzen; `ctest` 9/10 (nur bekanntes `gt3_state`); Zyklen identisch mit M3. Fenster nicht gemessen. F1 ändert unter Linux nichts. |
| Web | nicht gebaut (emsdk nicht eingerichtet); F2/F4 sind plattformunabhängig und headless bitgleich |
| macOS | nicht getestet; F1 behebt dort denselben Fehler wie unter Windows |

---

## 6. Einschränkungen und offene Punkte

1. **Vereinzelte Render-Hänger in Langläufen.** In 5 von 7 Langläufen und im Vollbildtest blockierte der Render-Thread einzelne Frames, typischerweise 100–600 ms, einmal 5,1 s. Der Emulations-Thread wartete dann auf die Präsentation, und der Ton setzte kurz aus.
   - **Häufung nach Uhrzeit:** 0–1 Hänger pro 15 min zwischen 18:57 und 20:20 Uhr, danach 13 und 46 in den beiden folgenden Läufen. Beide Backends waren betroffen, auch über Programmneustarts hinweg.
   - **Kein Bezug zum Spielverlauf:** Ein späterer Kontrolllauf mit identischem Build und identischer Eingabe lief 15 min ohne einen einzigen Hänger. Die Emulation ist deterministisch, die Hänger fallen aber auf verschiedene Frames.
   - **Wo die Zeit nicht steckt:** Weder Acquire noch Present noch ein Warten auf die GPU noch Disc-Zugriffe noch Speicherwachstum.
   - **Messversion:** Eine temporäre Fassung, die jeden Render-Befehl und jeden wgpu-Aufruf über 30 ms protokolliert, lief zweimal 15 Minuten (Vulkan und DX12) ohne einen Hänger. Ein Menüstart-Lauf mit dem normalen Diagnose-Build dazwischen hatte einen (804 ms). Siehe `TEST_RESULTS.md`, Abschnitt 4.
   - **Wahrscheinlichste Erklärung:** Einflüsse der Remote-Desktop-Sitzung oder anderer Programme auf den Präsentationspfad. Bewiesen ist das nicht.
   - Ob es die Hänger schon vorher gab, lässt sich nicht sagen: Dort gingen sie in hunderten echten Stalls unter.
   - **Für den persönlichen Test:** Der Diagnose-Build markiert jetzt jeden Render-Schritt über 30 ms mit seinem Namen (Spalte `marks` in `events.csv`). Tritt ein Hänger am lokalen Bildschirm auf, zeigt die Markierung, wo er entsteht.
2. **Remote-Desktop-Sitzung:** Alle Fenstermessungen liefen über einen virtuellen Bildschirm. Der lokale Eindruck ist ungeprüft.
3. **Rest-Jitter der Frame-Zeit** (11–22 ms um 16,7 ms) aus der wechselnden Arbeit pro Frame. Ihn zu beseitigen kostet Eingabelatenz und wurde bewusst nicht umgesetzt.
4. **Automatisches Fahren:** Mit der festen Lenkfolge kreist das Auto in Langläufen ab etwa Frame 13 000 an einer Begrenzung. Die Szene bleibt ein Rennen mit voller Grafiklast, deckt aber nicht alle Streckenabschnitte ab.
5. **Andere Spiele** können andere Batch-Abbruchmuster treffen. F2 ist allgemein formuliert, behebt aber nur das nachgewiesene Muster.
6. **Kein ETW/WPR-Trace:** Werkzeuge mit Administratorrechten wurden nicht installiert.

---

## 7. Anleitung für den persönlichen Test

### 7.1 Diagnose-Build erstellen

Wie der normale UI-Build, zusätzlich mit `-DPS2_DIAGNOSTICS=ON` und in einem eigenen Ordner:

```
cmake -S . -B build/diag -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS2_UI=ON -DPS2_DIAGNOSTICS=ON <weitere Optionen wie im normalen Build>
cmake --build build/diag --target ps2run
```

Neben `ps2run.exe` liegt danach `start-diagnostics.bat`.

### 7.2 Spielen und markieren

1. `start-diagnostics.bat` starten. Das Hauptmenü öffnet sich, und das Spiel wird wie gewohnt gestartet.
2. Möglichst am lokalen Bildschirm spielen, nicht über Remote Desktop. Mehrere Rennen auf verschiedenen Strecken fahren, einmal pausieren und fortsetzen, einmal F11 drücken, nach einem Rennen ins Menü zurückkehren.
3. Bei jedem gefühlten Ruckler oder Tonaussetzer sofort **F9** drücken.
   Nach F5 bitte besonders auf Motor-, Crash- und Bremsgeräusche im Rennen achten und auf die Menümusik nach einem Rennen.
4. Das Spiel normal beenden, damit `summary.txt` geschrieben wird.
5. Wer vergleichen möchte, spielt eine kurze Runde mit dem normalen Build ohne Diagnose. Der Eindruck sollte gleich sein.

### 7.3 Ergebnis ansehen

Die Daten liegen im Ordner `diagnostics\<Datum-Uhrzeit>` neben dem Programm und bleiben lokal:

- `summary.txt`: mittlere Bildrate, Verhältnis zur Echtzeit, Stille pro Minute, längster Frame, Ereignisse nach Typ und Kontext;
- `events.csv`: jedes Ereignis mit Kontext; `+user_mark` zeigt, dass F9 in der Nähe gedrückt wurde, und die Spalte `marks` nennt langsame Render-Schritte (`slow_…`).

Erwartet wird:

- im Rennen etwa 60 fps und 1,000× Echtzeit;
- keine Ereignisse außerhalb von `startup`, `pause` und `loading`;
- F9-Markierungen ohne nahes Ereignis würden auf etwas hindeuten, das die Zähler nicht erfassen (zum Beispiel Bildausgabe oder Ton am Gerät).

Rückmeldung genügt mit dem Inhalt von `summary.txt` und `events.csv`. Spieldaten, Bilder oder Tonaufnahmen werden nicht gebraucht.

---

## 8. Commits

Branch `fix/runtime-performance-audio`, abgezweigt vom M3-Stand `9529791`:

| Commit | Inhalt |
|---|---|
| `f754b33` | Optionale Performance- und Audio-Diagnose (`PS2_DIAGNOSTICS`) |
| `fa70516` | Test-Hook `PS2_MENU_TEST_PRESSES` |
| `ca9d3ca` | F1: Weckruf der Queues passend zum Warten |
| `14ae814` | F2: Texturen im unbenutzten Byte eines 24-Bit-Framebuffers brechen keinen Batch |
| `fff5c5b` | F4: Vordekodierung nur, wenn sie sich lohnt |
| `1b8c09e` | F3: gleichmäßige Uhr für das Frame-Pacing |
| `e103172` | Build-Anleitung: `CMAKE_RC_COMPILER` |
| `456eb75` | Diagnose: Markierung langsamer Render-Schritte (`diag::SlowStep`) |
| `33ca7cf` | Dokumentation `docs/runtime-stability/` |
| `8ac4c72` | F5: SPU2-Block-DMA bei Transfermodus „Stop“ |
| `99e0652` | Dokumentation F5 |
| (dieser Commit) | Ergebnis des zweiten persönlichen Tests |

Nichts wurde gepusht, kein Pull Request erstellt. Das Backup von `feature/recomp-ui-integration` ist vorbereitet, aber nicht gepusht.

---

## 9. Empfehlung für M4

**GO.** Die nachgewiesenen Ursachen von P1 und P2 sind behoben und auf beiden Backends in Langläufen gemessen. Die fehlenden Soundeffekte (H13) sind mit F5 behoben. Der persönliche Test am lokalen Bildschirm war erfolgreich, und die Render-Hänger traten dort nicht auf. Die beiden Bedingungen unten sind damit erfüllt. M4 beginnt erst nach ausdrücklicher Freigabe.

M4 sollte erst beginnen, wenn zwei Bedingungen erfüllt sind:

1. Der persönliche Test am lokalen Bildschirm bestätigt 60 fps und sauberen Ton im Rennen.
2. Die vereinzelten Render-Hänger treten dort nicht auf. Treten sie auf, helfen die Diagnosedaten mit F9-Markierungen bei der weiteren Eingrenzung, vor M4.
