# M3.1 – Ursachenanalyse

Stand: 2026-12-12 · Branch `fix/runtime-performance-audio` · Referenzspiel: Wild Wild Racing (USA)

Ausgangslage aus dem persönlichen Spieltest nach M3:

- **P1:** Ton im In-Game-Menü gut, im Rennen deutlich schlechter; zuvor wurden Unterläufe beobachtet.
- **P2:** meist etwa 60 fps, im Rennen wiederholte Einbrüche bis 27 fps; das Spiel wird langsamer und ruckelt, auch ohne UI und ohne Pause.

Frühere Annahmen der Windows-Port- und M2/M3-Doku galten als unbewiesen. Methode und Szenario stehen in `BASELINE.md`.

---

## 1. Ergebnis in Kürze

1. **P2 hat zwei unabhängige Ursachen, die sich addieren** (dazu eine dritte, die erst nach Behebung der zweiten sichtbar wurde):
   - **H1:** Verlorene Weckrufe in den Thread-Queues unter Windows und macOS. Der VU-Thread bemerkte neue Arbeit erst nach seinem Timeout von 50 ms.
   - **H11:** Der GPU-Renderer zerlegte die Rennszenen in etwa 2000 winzige Compute-Dispatches pro Frame. Grund war eine zu grobe Abhängigkeitsprüfung bei Texturen im unbenutzten oberen Byte eines 24-Bit-Framebuffers. Die GPU war damit zu 100 % belegt, und das Acquire der Surface blockierte.
   - **H12:** Mit großen Batches dekodierte der Renderer jede Textur einzeln vor, auch wenn sie nur einmal gelesen wurde. Unter DX12 reichte das an einigen Stellen nicht für 60 fps.
2. **P1 ist eine direkte Folge von P2.** Die SPU2 erzeugt Samples im Takt der emulierten Zeit, also genau 48 000 pro emulierter Sekunde. Lief die Emulation im Rennen mit 0,76× Echtzeit, entstanden nur etwa 36 500 Samples pro realer Sekunde. Das Gerät spielte die fehlenden 23 % als Stille. Ein größerer Audiopuffer hätte daran nichts geändert, er wäre nur langsamer leergelaufen.
3. **Zusätzlich H2:** Das Pacing direkt an der Audio-Queue gab Frames paarweise frei, im Mittel 60 fps, aber mit unruhiger Kadenz. Das ist kein Einbruch, aber ein sichtbares Mikroruckeln.
4. **Nicht ursächlich:** UI und Hauptmenü (H9), Grafik-Backend (H8), Disc-Zugriffe (H6), Emulationslast und Interpreter (H7, H4), Windows-Timer (H5, nur als Teil von H2). Das Problem bestand unverändert schon im Original-Windows-Port.

---

## 2. Kette der Ursachen im Rennen (vor den Korrekturen)

```
GPU-Renderer: ~590 Batches à 2,5 Primitive pro Frame  (H11)
  → GPU 100 % belegt durch Dispatch-/Barrieren-Latenz (77 W von 184 W)
  → wgpuSurfaceGetCurrentTexture blockiert alle 4 Frames 15–40 ms
  → Render-Thread präsentiert zu langsam
VU-Thread schläft trotz neuer Arbeit bis zum Timeout (50 ms)    (H1)
  → Render-Thread wartet leer, obwohl Arbeit unterwegs ist
⇒ Emulations-Thread wartet in post_present (75–80 % seiner Zeit)
⇒ Emulation 0,75–0,78× Echtzeit, 45–47 fps, Sekunden bis 28 fps
⇒ SPU2 erzeugt nur ~36 500 statt 48 000 Samples/s
⇒ Audio-Queue läuft leer: ~23 % der Ausgabe ist Stille         (P1)
```

---

## 3. Hypothesen

| Nr. | Hypothese | Methode | Beobachtung | Belege | Gegenbelege | Ergebnis | Restunsicherheit |
|---|---|---|---|---|---|---|---|
| H1 | Thread-Synchronisation | Code-Lektüre `gs/queue.cpp`; Diagnosezähler für Warten und Leerlauf; A/B mit Korrektur F1; A/B mit einem Thread | `Ring::post()` weckt mit `atomic::notify_all`, der Verbraucher schläft auf einer Condition Variable. VU-Leerlauf pro Wartephase 50,5–51,8 ms, also genau der Timeout. Im Menü 3 Frames pro 50 ms, dann `post_present`-Wartezeit von ~49 ms | Stalls im Menü 101 → 0 und Unterläufe → 0 nach F1; Linux (Futex auf beiden Seiten) ist nicht betroffen | Im Rennen allein reicht F1 nicht (46,1 fps) | **Ursache** (Menü-Schübe, Teil der Rennstalls) | gering |
| H2 | Audio und Pacing | Frame-Zeit-Verteilung; Abstände der Audio-Callbacks; Füllstand pro Frame | Frame-Zeiten zweigipflig (0–6 ms und 22–26 ms); Callbacks alle 20–30 ms in 1024er-Blöcken; Pacing gab Frames frei, wenn der Füllstand stufenweise unter 80 ms fiel | P99 35,7 → 23,4 ms und Max 38,8 → 24,1 ms nach F3, Füllstand unverändert bei 80 ms | Mittelwert war schon vorher 60 fps | **Ursache des Mikroruckelns**, nicht der Einbrüche | Wahrnehmung am lokalen Bildschirm ungeprüft |
| H3 | GPU-Sync, Present, Acquire, Readbacks | Zeit in Acquire, Present, GPU-Waits und Readbacks gemessen | Acquire 30–41 % der Zeit des Render-Threads, in einem Vier-Frame-Rhythmus 15–40 ms; Present ≤ 0,2 %, Readbacks 0 % | Acquire verschwindet nach F2 vollständig (0,1 %) | – | **Folge von H11**, keine eigene Ursache | gering |
| H4 | VU-Arbeit | Zähler für interpretierte VU1-Aufrufe; CPU des VU-Threads | 0 interpretierte VU1-Aufrufe; VU-Thread 15–18 % CPU, im Rennen 80–84 % Leerlauf | – | – | **ausgeschlossen** | gering |
| H5 | Windows-Scheduling und Timer | Pacing-Wartezeiten, `SDL_Delay`-Granularität, Thread-CPU | Altes Pacing schlief in ganzen Millisekunden; keine Hinweise auf Verdrängung (alle Wartezeiten erklärt) | Teil von H2 | – | **nur als Teil von H2** | kein ETW/WPR-Trace (nicht installiert) |
| H6 | Disc-Zugriffe | Zähler Lesezugriffe, Bytes, Zeit | 446 Lesezugriffe mit zusammen 6,9 ms in 67 s Rennen | – | Ereignisse mit Kontext „loading“ liegen in Lade- und Menüphasen | **ausgeschlossen** für das Rennen | gering |
| H7 | Emulationslast | Arbeitszeit des Emulations-Threads pro Frame; Interpreter-Einsprünge; Headless-Durchsatz | 3,3 ms Arbeit pro Frame im Rennen (≈ 300 fps möglich); 0 EE-Interpreter-Einsprünge | Emulations-Thread zu 75–80 % wartend | – | **ausgeschlossen** | gering |
| H8 | Grafik-Backend | Alle Varianten mit Vulkan und DX12 | Original-Port Vulkan 48,1 / DX12 49,2 fps im Rennen; nach den Korrekturen beide 60 fps | GPU 100 % auf beiden | – | **ausgeschlossen** als Ursache; beide gleich betroffen | gering |
| H9 | UI und Host-Lebenszyklus | Original ohne UI vs. M3 ohne UI vs. M3 mit UI (CLI) vs. Menüstart | alle vier Varianten im Rennen 48–49 fps, Tiefstwerte 28–30 fps | Problem besteht im Original-Port vor M0 | – | **ausgeschlossen** | gering |
| H10 | Messmethode | Vergleich Fenstertitel, Diagnosezähler, nvidia-smi, frühere Doku; Dateizeiten der Diagnose gegen Stalls | (a) Frühere Doku: „Rennen 60 fps“, aber die Eingabe endete bei Frame 5000, das Auto stand oder fuhr falsch herum. (b) Interne GPU-Anzeige unter DX12 ~22 %, laut nvidia-smi 100 %. (c) Ein Stall von 1034 ms fiel exakt auf das Schreiben einer Ereignisdatei durch den Emulations-Thread. (d) Das Pass-für-Pass-GPU-Profil zeigte für F4 unter Vulkan mehr GPU-Zeit, die Fenstermessung weniger Last | aktiv gefahrenes Rennen zeigt die Einbrüche in jedem Build | – | **frühere Entwarnung war ein Messfehler**; DX12-GPU-Anzeige im Titel unzuverlässig; Ereignisdateien schreibt jetzt der Hintergrund-Thread; Pass-Profil nur für die Zusammensetzung, nicht für Summen | gering |
| H12 | Vordekodierung von Texturen (neu, nach F2) | GPU-Profil der schweren Szene (Frames 7700–7716) mit Vulkan und DX12; Fenstermessung | nach F2 jeder zweite Frame ~2000 `decode`-Dispatches (eine 128×128-Textur pro 64×64-Sprite); DX12 17 ms GPU-Zeit in diesen Frames, Vulkan 13,6 ms; unter DX12 Stalls und Unterläufe an immer denselben Frames (7707, 7714, 8978) | nach F4: DX12 60 fps ohne Stalls, GPU 64 → 39 % | – | **Ursache der DX12-Reste nach F2** | gering |
| H11 | GPU-Arbeitsaufteilung im GS-Renderer (neu) | `PS2_GPU_PROFILE` pro Pass; temporäre Instrumentierung der Batch-Abbruchgründe; nvidia-smi | Rennframes: 7–25 ms GPU-Zeit, bis über 2000 Pässe; 590 Batch-Abbrüche pro Frame wegen „Textur im Framebuffer“; alle mit PSMCT24-Framebuffer und PSMT8H-Textur, Rechteck 64×64 | Nach F2: 60 fps, GPU ~60 %, Bilder bitgleich | – | **Hauptursache im Rennen** | andere Spiele mit anderen Mustern können andere Abbruchgründe treffen |
| H13 | Soundeffekte im Rennen fehlen (neu, aus dem persönlichen Test) | Pegel getrennt nach Stimmen und Eingang (`PS2_SPU2_LEVELS`); temporäre Pegel pro Stimme; Inhalt des SPU-RAM an den Startadressen; Protokoll aller SPU2-DMAs mit `ATTR` und `ADMAS`; Aufnahme der Ausgabe (`PS2_DUMP_AUDIO`) | Mehrere Effekt-Stimmen auf Core 0 geben einen fast konstanten Vollausschlag aus. An ihren Startadressen liegt PCM statt ADPCM. Nach dem Abschalten von ADMA laufen rund 3700 Block-DMAs des Musikstroms bei Transfermodus „Stop“ in wenigen Millisekunden über den ganzen SPU-RAM. | Nach F5 ist die Ausgabe ohne Gleichanteil und nur zu 0,1–2,5 % statt 90–99 % geclippt. | Stand vor M3.1 identisch fehlerhaft, also keine Regression | **Ursache** | Hörprobe bestanden (zweiter persönlicher Test); andere Spiele nicht geprüft |

---

## 4. Ablauf der Analyse

### 4.1 Erste Diagnosemessung

Schon der erste Lauf mit dem Diagnose-Build zeigte im Menü Stalls von fast genau 50 ms. Alle wurden vom Warten in `post_present` dominiert, bei nur etwa 0,7 ms Emulationsarbeit. 50 ms ist exakt der Timeout von `run_vu_thread` (`wait_for_work(50)`). Daraus folgte die Code-Prüfung von `Ring::post` und `Ring::wait_for_work`, die den Plattformunterschied zeigte (siehe `FIXES.md`, F1).

### 4.2 Nach F1: das Rennen bleibt langsam

Mit F1 lief das Menü perfekt. Das Rennen blieb bei 46 fps. Pro Frame zeigte sich jetzt ein klares Muster:

- Alle vier Frames blockierte `wgpuSurfaceGetCurrentTexture` 35–40 ms.
- Der Render-Thread war zu 77 % beschäftigt.
- nvidia-smi meldete 100 % GPU-Auslastung bei nur 77 W und 2 GHz.

Ein Upscaling ist nicht aktiv (`PS2_SCALE` = 1), und die Fenstergröße beeinflusst nur den abschließenden Blit.

### 4.3 GPU-Profil

`PS2_GPU_PROFILE` (headless, Frames 6000–6012 desselben Rennens):

| Frame im Vier-Frame-Zyklus | GPU-Zeit | Pässe |
|---|---|---|
| 1 | 11 ms | ~1200 |
| 2 | 25 ms | ≥ 2048 (Profilgrenze) |
| 3 | 23 ms | ≥ 2048 |
| 4 | 7 ms | ~1000 |

Die Raster-Pässe hatten einen Median von 13 µs bei 3–16 Workgroups. Dazu kamen etwa 645 `load_clut`-Pässe mit je einer Workgroup. Begrenzend war also nicht die Rechenleistung, sondern die Zahl der durch Barrieren getrennten Mini-Dispatches.

### 4.4 Warum die Batches so klein waren

Eine temporäre Instrumentierung (nicht Teil des Branches) schrieb den Grund jedes Batch-Abschlusses in das GPU-Profil:

| Grund | Batches pro Frame | GPU-Zeit pro Frame | Primitive pro Batch |
|---|---|---|---|
| Textur liegt im Framebuffer-Bereich des Batches | 590,7 | 9,6 ms | 2,5 |
| Konflikt mit Upload/CLUT | 15,5 | 1,4 ms | 367 |
| sonstige | < 1 | < 0,2 ms | – |

Eine zweite Aufschlüsselung zeigte: Alle diese Abbrüche betreffen den Seitenvergleich (nicht denselben Puffer), mit Framebuffer PSMCT24 bei Blockadresse 0, Texturen PSMT8H bei den Blockadressen 640–1024 und Rechtecken von 64×64 Texeln. Das Spiel legt seine Texturen also in das unbenutzte Alpha-Byte des eigenen Framebuffers. Seiten überlappen, Bits nicht. Der Shader erhält das obere Byte bei PSMCT24-Schreibzugriffen immer (`write_frame`). Damit war die Abhängigkeit nachweislich keine echte (F2).

### 4.5 Nach F2: DirectX 12 knapp über dem Budget

Die Serie mit dem korrigierten Build zeigte unter Vulkan in allen Startarten 60 fps ohne Stalls. Unter DX12 gab es wenige Stalls und Unterläufe, immer an denselben Frames. Die Diagnose zeigte dort Render-Arbeit von 25–50 ms für zwei Bilder. Das GPU-Profil zeigte: Die Raster-Arbeit war jetzt klein, aber die Vordekodierung erzeugte etwa 2000 einzelne Decode-Dispatches pro schwerem Frame (H12, F4).

Ein weiterer DX12-Stall von 1034 ms lag nicht in der Emulation. Der Emulations-Thread selbst hatte die Datei eines Diagnose-Ereignisses geschrieben (H10 c).

### 4.6 Nach F2: Kadenz

Mit F1 und F2 lief das Rennen mit 60 fps ohne Stalls und ohne Unterläufe. Die Frame-Zeit-Verteilung blieb aber zweigipflig, mit P99 36 ms. Ursache war die Freigabe der Frames über den stufenweise fallenden Füllstand der Audio-Queue (H2, F3).

---

## 5. Zusammenhang P1 – P2

Nachgewiesen über die Zählung erzeugter und abgespielter Samples:

| Situation | Emulation vs. Echtzeit | erzeugt pro s | abgespielt pro s | Stille pro s |
|---|---|---|---|---|
| Rennen vorher | 0,76 | 36 519 | ~36 700 | ~11 400 (≈ 23 %) |
| Menü vorher | 0,98 | 46 857 | ~46 800 | ~1 180 (≈ 2,5 %) |
| Rennen nachher | 1,00 | 48 018 | 48 033 | 0 |
| Menü nachher | 1,00 | 48 019 | 48 018 | 0 |

Verworfene Samples gab es in keinem Lauf. Ein Overflow der Host-Queue kommt also nicht vor. Die Stille entsteht ausschließlich, weil zu wenig erzeugt wird. Verzerrung, falsches Timing oder Mischfehler der SPU2 zeigen die Zähler nicht. Ob Knacken hörbar bleibt, kann nur der persönliche Test beurteilen.

---

## 6. Fehlgeschlagene und verworfene Versuche

- **Geglättete Audio-Queue als Taktgeber** (Zwischenstand zu F3): Der zuletzt gelesene Block wurde linear als abfließend gezählt. Die Frame-Zeiten wurden nur teilweise ruhiger (Gipfel um 10 und 20 ms), weil die Callbacks selbst unregelmäßig im Abstand von 20–30 ms kommen. Die Audio-Latenz stieg auf etwa 102 ms. Verworfen zugunsten der gleichmäßigen Uhr mit Nachregelung.
- **Pass-Profil als Maßstab für F4**: Nach dem Profil schien F4 unter Vulkan die GPU-Zeit zu erhöhen (Mittel 8,9 → 10,5 ms). Die Fenstermessung zeigte das Gegenteil (Render-Thread 42 → 26 %, GPU 42 % bei 54 W statt 60 % bei höherer Leistung). Das Profil misst Pässe einzeln und sieht die Lücken zwischen tausenden Dispatches nicht.
- **Größeres Abfragefenster für Zeitstempel**: Das GPU-Profil sollte mehr als 2048 Pässe pro Submit erfassen. wgpu lehnt Abfragesätze dieser Größe ab („QuerySet ... is invalid“). Die Analyse arbeitete deshalb mit der vorhandenen Grenze.
- **Bild bis zur Frist zurückhalten**: Das hätte den Rest-Jitter aus der wechselnden Emulationsarbeit beseitigt. Nicht umgesetzt, weil es bis zu einen Frame Eingabelatenz kostet.

---

## 7. Offene Punkte

- Der GS-Renderer kann in anderen Spielen andere Abbruchmuster treffen. F2 behebt nur das nachgewiesene Muster (PSMCT24 mit Texturen im oberen Byte), ist aber allgemein formuliert und nicht an Wild Wild Racing gebunden.
- ETW/WPR war nicht vorhanden und wurde nicht installiert. Die Thread-Analyse stützt sich auf die eigenen Zähler.
- Die Fenstermessungen liefen in einer Remote-Desktop-Sitzung.
- **Vereinzelte Render-Hänger in Langläufen (50 ms bis 5,1 s)** nach allen Korrekturen. Sie treten nicht reproduzierbar auf und häufen sich nach Uhrzeit, unabhängig von Backend und Programmneustart. Die Zeit steckt im Render-Thread, aber nicht in Acquire, Present, GPU-Wartezeit oder Disc. Eine Messversion, die jeden Render-Befehl und jeden wgpu-Aufruf über 30 ms protokolliert, sah in 30 Minuten keinen Hänger. Vermutet wird ein äußerer Einfluss (Remote-Sitzung, andere Programme); nicht bewiesen. Der Diagnose-Build markiert solche Schritte jetzt mit Namen. Daten: `TEST_RESULTS.md`, Abschnitt 4.
- **Kontext `loading` im Rennen:** Das Spiel liest auch während des Rennens regelmäßig kleine Mengen von der Disc. Ereignisse im Rennen stehen deshalb oft im Kontext `loading`, obwohl die Disc-Zeit vernachlässigbar ist. Maßgeblich ist die Spalte `dominant`.
