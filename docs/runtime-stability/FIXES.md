# M3.1 – Korrekturen

Stand: 2026-12-12 · Branch `fix/runtime-performance-audio` · Referenzspiel: Wild Wild Racing (USA)

Dieses Dokument beschreibt die fünf Korrekturen, die aus der Ursachenanalyse (`ROOT_CAUSE_ANALYSIS.md`) und dem persönlichen Test folgen. Jede Korrektur behebt eine nachgewiesene Ursache, und keine ist auf Wild Wild Racing zugeschnitten. F1–F4 verändern die Emulationssemantik nicht. F5 bildet ein Hardwareverhalten der SPU2 genauer nach. Messwerte vorher und nachher stehen in `PERFORMANCE.md` und `TEST_RESULTS.md`.

| Nr. | Korrektur | Datei | Ursache | Plattformen |
|---|---|---|---|---|
| F1 | Wecken des Verbrauchers einer Render-/VU-Queue passend zu seinem Warten | `runtime/src/gs/queue.cpp`, `queue.hpp` | H1: verlorene Weckrufe auf Windows und macOS | Windows, macOS (Linux und Web unverändert korrekt) |
| F2 | Kein Batch-Abbruch, wenn eine Zeichnung nur das unbenutzte obere Byte eines 24-Bit-Framebuffers liest | `runtime/src/gs/gpu/gpu.cpp` | H11: hunderte Mini-Dispatches pro Frame, GPU durch Dispatch-Latenz ausgelastet | alle (Native und Web) |
| F3 | Frame-Pacing über eine gleichmäßige Uhr, die die Audio-Queue nur nachregelt | `host/window.cpp` | H2: Frames paarweise, weil das Audio-Gerät in groben Blöcken liest | alle mit SDL2-Fenster |
| F4 | Texturen eines Batches nur vordekodieren, wenn sie mindestens so oft gelesen werden, wie sie Texel haben | `runtime/src/gs/gpu/gpu.cpp` | H12: nach F2 ein Decode-Dispatch pro Textur, ~2000 pro schwerem Frame | alle (Native und Web) |
| F5 | SPU2: Block-DMA wartet, solange der Transfermodus in ATTR auf „Stop“ steht | `runtime/src/iop/spu2.cpp`, `runtime/src/system.cpp` | H13: Musikstrom überschrieb den ganzen SPU-RAM, Soundeffekte im Rennen unhörbar (nach dem persönlichen Test gefunden) | alle (Native und Web) |

---

## F1 – Weckrufe der Thread-Queues

### Problem

Emulations-, VU- und Render-Thread tauschen Arbeit über Ringpuffer (`gs::Ring`) aus. Ein wartender Verbraucher schläft in `Ring::wait_for_work(timeout)`:

- unter Linux auf einem Futex über dem Zähler `posted_`,
- im Web über `Atomics.wait` auf demselben Zähler,
- unter Windows und macOS aber auf einer `std::condition_variable`.

Der Erzeuger weckte in `Ring::post()` jedoch auf allen Plattformen mit `notify(posted_)`, also unter Windows und macOS mit `std::atomic::notify_all()`. Das weckt niemanden, der auf der Condition Variable schläft. Nur `Ring::wake()` benutzte den richtigen Weg.

Folge: Ein schlafender VU-Thread bemerkte neue Arbeit erst nach Ablauf seines Timeouts von 50 ms, der Render-Thread nach 4 ms. Der Emulations-Thread wartete dann in `post_present()` auf den Render-Thread (höchstens zwei Frames Vorlauf). Im Menü fiel das kaum auf: Drei Frames pro 50 ms ergeben zufällig genau 60 fps, allerdings in Schüben mit Audio-Füllständen bis hinunter auf 1 ms. Bei jeder zusätzlichen Last brach die Bildrate ein.

### Korrektur

`post()` und `wake()` benutzen jetzt dieselbe private Funktion `Ring::wake_consumer()`. Sie weckt so, wie die jeweilige Plattform wartet: Futex beziehungsweise `Atomics` unter Linux und im Web, Condition Variable unter dem Mutex sonst. Die Reihenfolge (Zähler erhöhen, dann `consumer_waiting_` tauschen, dann unter dem Mutex benachrichtigen) schließt verlorene Weckrufe aus. Der Verbraucher prüft sein Prädikat (`posted_` geändert oder Ring nicht leer) unter demselben Mutex. Den Mutex nimmt `post()` nur, wenn tatsächlich jemand wartet.

### Wirkung

Im In-Game-Menü verschwinden alle Stalls über 50 ms (vorher 101 in 40 s), die Unterläufe fallen auf null, und der Audio-Füllstand liegt stabil zwischen 71 und 85 ms. Im Rennen allein reicht F1 nicht, dort begrenzte zusätzlich die GPU (F2).

---

## F2 – Texturen im oberen Byte eines 24-Bit-Framebuffers

### Problem

Der GS-Renderer rastert auf der GPU mit Compute-Shadern. Er sammelt Primitive in Batches und schließt einen Batch, sobald eine neue Zeichnung von etwas abhängt, das der Batch schreibt (Read-after-Write). Für Texturen in einem anderen Puffer als dem Framebuffer prüfte er das auf Ebene von 8-KB-Seiten.

Wild Wild Racing legt in Rennen 8-Bit-Texturen (PSMT8H) in das obere Byte der 32-Bit-Wörter seines Framebuffers. Der Framebuffer selbst hat das Format PSMCT24, und das obere Byte ist dort unbenutzt. Seiten überlappen also, die Bits aber nicht. Die Prüfung schloss trotzdem nach jedem 64×64-Sprite einen Batch: im Mittel etwa 590 Batches mit je 2,5 Primitiven pro Frame, also rund 2000 Compute-Dispatches pro Frame. Die GPU war dadurch zu 100 % belegt, bei nur 77 W von 184 W Leistungsaufnahme. Begrenzend war die Latenz der vielen kleinen, durch Barrieren getrennten Dispatches, nicht die Rechenleistung.

### Korrektur

Neue Hilfsfunktion `reads_untouched_byte(fpsm, tpsm)`: wahr, wenn der Batch in einen PSMCT24-Framebuffer schreibt und die Textur ausschließlich das obere Byte liest (PSMT8H, PSMT4HL, PSMT4HH). Dann gilt:

- in `draw()`: Die Zeichnung zählt nicht als abhängig vom Framebuffer des Batches (die getrennte Prüfung gegen den Z-Puffer bleibt unverändert);
- in `snapshot_batch()`: Für sie wird keine Sicherungskopie des Framebuffer-Bereichs angelegt.

Begründung der Korrektheit: Der Shader schreibt PSMCT24 in `write_frame` immer mit der Maske `mask | 0xFF000000`. Er liest das alte Wort und setzt dessen oberes Byte unverändert wieder ein, unabhängig von FBMSK. Kein Pixel eines solchen Batches ändert also das Byte, das die Textur liest. Das entspricht dem Verhalten des echten GS, der im 24-Bit-Format das obere Byte nicht schreibt. Uploads in diesen Bereich (Host-zu-GS-Transfers, CLUT-Ladevorgänge) prüft weiterhin `queue_pre()` und schließt den Batch wie bisher.

### Nachweis

- Headless-Lauf mit derselben Eingabe, 11 000 Frames, Bild alle 200 Frames: alle 55 Bilder bitgleich mit dem Stand vor der Korrektur; Zykluszahl identisch (54 086 997 146).
- GPU-Profil (`PS2_GPU_PROFILE`): vorher 7–25 ms GPU-Zeit pro Frame im Vier-Frame-Rhythmus des Spiels, mit über 2000 Pässen in den schweren Frames.
- Im Fenster: Das Rennen läuft mit 60 fps, die GPU-Auslastung fällt von 100 % auf etwa 60 %, und das Warten in `wgpuSurfaceGetCurrentTexture` (vorher 30–41 % der Zeit des Render-Threads) verschwindet.

---

## F3 – Gleichmäßiges Frame-Pacing

### Problem

Mit Audio-Gerät wartete der Emulations-Thread nach jedem Frame, solange mehr als 80 ms Ton in der Host-Queue lagen. SDL2 liest unter Windows (WASAPI) in Blöcken von 1024 Samples, mit Abständen zwischen etwa 20 und 30 ms. Der Füllstand fiel also in Stufen, und Frames wurden paarweise freigegeben: zwei Frames sofort, dann eine Lücke von etwa 24 ms. Das ergibt im Mittel 60 fps, aber ein unruhiges Bild (Frame-Zeiten zweigipflig um 0–6 ms und 22–26 ms, P99 36 ms).

### Korrektur

`pace()` gibt Frames jetzt nach einer gleichmäßigen Uhr frei: eine Periode pro Frame (1/60 s, PAL 1/50 s), über `SDL_GetPerformanceCounter` gemessen. Gewartet wird mit `SDL_Delay(1)` bis 1,5 ms vor der Frist, danach mit `std::this_thread::yield()`. Die Audio-Queue regelt nur nach:

- Ein gleitender Mittelwert des Füllstands (Glättung 0,05 pro Frame) verlängert oder verkürzt die Periode proportional zur Abweichung von 80 ms, um höchstens 5 %. Emulierte Zeit bleibt so an die Uhr des Audio-Geräts gekoppelt, und die Queue bleibt nahe 80 ms.
- Unter 40 ms Füllstand läuft die Emulation ungebremst, bis die Queue wieder gefüllt ist; das entspricht dem bisherigen Verhalten bei Rückstand.
- Liegt die Uhr mehr als zwei Perioden zurück, beginnt sie neu, statt verlorene Frames im Schnelldurchlauf nachzuholen.

Ohne Audio-Gerät gilt dieselbe Uhr ohne Nachregelung. Bisher wurde dort mit ganzen Millisekunden gerundet.

Es werden keine Samples verworfen, und die Spielgeschwindigkeit bleibt unverändert: Im Mittel entstehen weiterhin 48 000 Samples pro Sekunde, und die Queue bleibt beschränkt.

Bewusst nicht umgesetzt wurde, das fertige Bild bis zur Frist zurückzuhalten. Das würde auch den restlichen Jitter entfernen, der aus der wechselnden Emulationsarbeit pro Frame stammt (etwa 0,5 ms und 4 ms im Wechsel), kostete aber bis zu einen Frame zusätzliche Eingabelatenz.

### Wirkung

Im Rennen fällt das P99 der Frame-Zeit von 35,7 auf 23,4 ms und das Maximum von 38,8 auf 24,1 ms. Der Audio-Füllstand bleibt bei 80 ms im Mittel, ohne Unterläufe. Die zusätzliche CPU-Last durch das kurze Aktivwarten beträgt etwa 2,6 % eines Kerns.

Verworfen wurde ein Zwischenschritt: Den zuletzt gelesenen Audio-Block linear als abfließend zu zählen, glättete das Signal nur teilweise. Grund sind die ungleichmäßigen Callback-Abstände von 20 bis 30 ms. Außerdem stieg die Audio-Latenz auf etwa 102 ms (siehe `ROOT_CAUSE_ANALYSIS.md`, Abschnitt „Fehlgeschlagene Versuche“).

---

## F4 – Vordekodierung nur, wenn sie sich lohnt

### Problem

Seit einem Upstream-Commit („large batches sample textures decoded to plain RGBA“) konvertiert der Renderer vor jedem Batch mit mehr als 64 Primitiven jede benutzte Textur einmal in ein lineares RGBA-Format. Danach ist jeder Texelzugriff ein einzelner Lesezugriff. Das lohnt sich, wenn eine Textur oft gelesen wird.

Nach F2 sind die Batches in Wild Wild Racing groß: rund 2900 Primitive mit rund 2000 verschiedenen Textur-Setups. Jede 128×128-Textur (16 384 Texel) wurde für ein einziges 64×64-Sprite (höchstens 4096 Pixel) dekodiert, mit je einem eigenen Dispatch. In jedem zweiten Frame entstanden so etwa 2000 Decode-Dispatches. Unter Vulkan reichte das knapp für 60 fps, unter DirectX 12 nicht mehr: einzelne Stalls, Sekunden mit 53–54 fps und wenige Unterläufe an immer denselben Stellen der Strecke.

### Korrektur

`plan_decodes()` summiert pro Textur die Fläche (Begrenzungsrechtecke) aller Primitive des Batches, die sie benutzen. Setups mit derselben Textur teilen sich die Fläche. Dekodiert wird nur, wenn diese Fläche mindestens so groß ist wie die Zahl der Texel; sonst liest der Shader direkt aus dem GS-Speicher, wie bei kleinen Batches schon immer. Die Suche nach bereits dekodierten gleichen Texturen läuft jetzt über eine Hash-Tabelle statt über eine quadratische Schleife, mit vollständigem Vergleich der Schlüsselwörter bei einem Treffer.

Beide Lesewege liefern dasselbe Ergebnis: Die Dekodierung liest den Speicherstand zu Beginn des Batches, der direkte Weg ebenfalls (oder die Sicherungskopie, wo der Batch selbst schreibt). Die Regel betrifft nur die Kosten.

### Nachweis

- Headless: 55 von 55 Rennbildern bitgleich mit dem Stand vor allen Korrekturen; gleiche Zykluszahl.
- Pässe pro schwerem Frame: 2038 → etwa 70.
- Fenster, Rennen DX12: 59,8 → 60,0 fps, Stalls 2–3 → 0, Unterläufe → 0, P99 27,2 → 23,0 ms, Render-Thread 48 → 28 % beschäftigt, GPU 64 % / 74 W → 39 % / 51 W.
- Fenster, Rennen Vulkan: weiterhin 60,0 fps ohne Stalls; Render-Thread 42 → 26 % beschäftigt, GPU 42 % / 54 W.
- Das Pass-für-Pass-Profil (`PS2_GPU_PROFILE`) zeigte für Vulkan zunächst eine höhere Summe der Pass-Zeiten. Es misst jeden Dispatch in einem eigenen Pass und erfasst die Lücken zwischen tausenden Dispatches nicht. Maßgeblich ist die Fenstermessung.

---

## F5 – SPU2-DMA bei Transfermodus „Stop“

### Anlass

Im persönlichen Test nach F1–F4 lief das Rennen ruckelfrei, und die Musik klang gut. Motor- und Crash-Geräusche waren aber nicht zu hören. Der Fehler bestand schon vor M3.1: Der Stand vor allen Korrekturen erzeugt im Rennen dieselben Pegel mit derselben Zykluszahl.

### Problem

Im Menü spielt Wild Wild Racing seine Musik als PCM-Strom über AutoDMA (ADMA) in den Eingang von Core 0. Zum Rennstart schaltet das Spiel ADMA ab und setzt in `ATTR` den Transfermodus (Bits 4–5) auf 0 („Stop“). Die DMA-Routine des Musikstroms startet Kanal 4 aber noch weiter.

Die Emulation schrieb jede solche Übertragung als gewöhnliche Block-DMA ab `TSA` in den SPU-RAM und meldete sie nach wenigen hundert Zyklen als fertig. Die Fertigmeldung löste sofort die nächste Übertragung aus. So liefen rund 3700 Übertragungen zu je 6 KB in wenigen Millisekunden emulierter Zeit, und der Musikstrom überschrieb den gesamten SPU-RAM (2 MB) einschließlich der eben geladenen Effektbank.

Die Effekt-Stimmen dekodierten danach PCM-Daten als ADPCM. Dabei entstanden gesättigte, fast konstante Werte. Ihre Summe übersteuerte Core 0 dauerhaft:

- Ausgabe im Rennen zu 90–99 % geclippt;
- Gleichanteil −9 000 bis −31 000;
- die Effekte gingen darin unter, die Musik auf Core 1 blieb hörbar.

### Korrektur

Eine Block-DMA (also ohne ADMA), die startet, während der Transfermodus „Stop“ ist, wird nicht ausgeführt, sondern gehalten.

- Sie läuft, sobald `ATTR` den passenden DMA-Modus erhält (2 für Schreiben, 3 für Lesen).
- Sie entfällt, wenn der Kanal gestoppt oder neu gestartet wird.

Das entspricht der Hardware, die Daten nur in einem DMA-Modus anfordert. Ein gehaltener Transfer meldet kein Ende, deshalb hält der Strom nach einer Übertragung an. Der gehaltene Transfer ist Teil des Savestates (Version 9; ältere Stände laden weiter).

### Nachweis

- **Rennen, 9000 Frames headless:** Die Ausgabe hat keinen Gleichanteil mehr (−335 bis +65) und ist zu 0,1–2,5 % geclippt statt zu 90–99 %. Der RMS-Wert der Stimmen fällt von etwa 55 000 auf etwa 11 000.
- **Ablauf:** Bei jedem Musikstopp wird genau eine Übertragung gehalten. Keine wurde später mit alten Daten ausgeführt. Der nächste Musikstart ersetzt sie.
- **20 000 Frames:** ohne Hänger.
- **Zykluszahlen:** Sie ändern sich leicht, weil die Flut von DMA-Interrupts entfällt (siehe `TEST_RESULTS.md`).

---

## Diagnose-Werkzeuge (kein Fix)

Ebenfalls Teil des Branches, aber keine Korrektur:

- Build-Option `PS2_DIAGNOSTICS` (Standard: aus) mit `runtime/include/ps2/diag.hpp` und `runtime/src/diag.cpp`; Beschreibung in `PERFORMANCE.md`. Alle Dateien schreibt ein Hintergrund-Thread. In einer frühen Fassung schrieb der Emulations-Thread die Ereignisdateien selbst, und das Schließen einer neuen Datei blockierte einmal 1,0 s (wahrscheinlich durch den Virenscanner). Dieser Messfehler ist behoben, siehe `ROOT_CAUSE_ANALYSIS.md`, H10.
- Markierung langsamer Render-Schritte (`diag::SlowStep`, nur im Diagnose-Build): Jeder Render-Befehl, die GPU-Übergabe sowie Acquire und Present an der Surface markieren den aktuellen Frame, wenn sie länger als 30 ms dauern (`PS2_DIAG_SLOW_MS`). Ein Stall in `events.csv` nennt so den Schritt, der die Zeit gekostet hat. Anlass sind die nicht reproduzierbaren Render-Hänger der Langläufe (`TEST_RESULTS.md`, Abschnitt 4).
- Startskripte `scripts/diagnostics/start-diagnostics.bat` und `.sh`, die CMake in Diagnose-Builds neben `ps2run` kopiert, und eine Klartext-Übersicht `summary.txt` pro Aufzeichnung.
- Test-Hook `PS2_MENU_TEST_PRESSES` (nur mit `PS2_TEST_HOOKS`), damit ein über das Hauptmenü gestartetes Spiel dieselbe Eingabe bekommt wie `--press` auf der Kommandozeile.
- Korrektur der Build-Anleitung in `ui/README.md`: `CMAKE_RC_COMPILER` gehört bei clang unter Windows wieder in den Konfigurationsaufruf. Ohne ihn bricht CMake ab.
