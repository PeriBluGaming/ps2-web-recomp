# Leistung der nativen Windows-Fassung (Wild Wild Racing)

Testsystem:
- GPU: NVIDIA GeForce RTX 2060 SUPER, Treiber 32.0.16.1088 (wgpu meldet „610.88“).
- Betriebssystem: Windows 11 Pro 26300.
- Build: Release (`-O2`), clang 23.1.7 mit MSVC-Ziel, wgpu-native v29.0.1.1, Backend Vulkan.
- Rohdaten in `logs/windows-port/m7-window-*.{log,tsv}`, `m8-window-stats.txt` und `m8-frame-time.log`.

## Fensterbetrieb (Normalbetrieb, mit Pacing auf 60 Hz)

Die Werte stammen aus dem Fenstertitel der Runtime, sekündlich abgegriffen. Gemessen wurde ein Lauf über
9000 Frames vom Boot bis ins Rennen. Größenänderung und F11 fielen in die Sekunden 70–100.

| Phase | fps Mittel | fps min | fps max | CPU (Summe aller Threads) | GPU belegt | Emu-Thread im Leerlauf | RAM |
|---|---|---|---|---|---|---|---|
| Intro und Menüs (55 s) | 57,4 | 22,0 | 59,5 | 52 % | 4 % | 54 % | 535 MB (max. 555) |
| Rennen, mit Fensterereignissen (87 s) | 59,9 | 55,5 | 64,3 | 108 % | 46 % | 76 % | 592 MB |
| Rennen ohne Fensterereignisse (51 s) | **60,0** | **57,5** | 62,9 | 105 % | 45 % | 77 % | 595 MB |

- „CPU 105 %“ heißt etwa ein Kern ausgelastet, verteilt auf Emulations-, VU-, GS-/Render- und Audio-Thread.
- Der Emulations-Thread wartet im Rennen drei Viertel der Zeit auf das 60-Hz-Pacing. Es bleibt also
  reichlich Reserve.
- Das Minimum von 22 fps in der Menüphase fällt in eine Ladepause von der Disc, ein einzelner
  Sekundenwert.
- Werte über 60 fps (bis 64) sind Ausgleich nach einer kurzen Verzögerung: Das Audio-Pacing holt auf.
- Interpretierte VU1-Aufrufe: **0**. Die Runtime zeigt „vu1 interpreted“ nur an, wenn welche auftreten,
  und das kam in keiner Sekunde vor.
- Fehlende EE-Code-Einsprungpunkte (Interpreter-Rückfall): **0** in allen Läufen.

## Rechenzeit pro Frame ohne Pacing (headless, ein Thread)

`PS2_TIME=<ab>,<anzahl>` misst die Wanduhrzeit über einen Frame-Bereich, ohne Fenster, mit
Emulation, VU und GS auf einem Thread.

| Bereich | ms/Frame | entspricht |
|---|---|---|
| Frames 1000–1600 (Intro-FMV) | 9,45 | ca. 106 fps |
| Frames 6000–7500 (Rennen), vier Messungen | 11,58 / 11,63 / 12,50 / 16,84 | ca. 59–86 fps |
| ganzer Lauf 0–7500 | 9,5–10,2 ms im Mittel (71–76 s) | ca. 100 fps |

Die Streuung im Rennen ist nicht genauer untersucht; vermutlich kommt sie vom Taktverhalten von CPU und GPU auf einem Desktop, der nebenbei benutzt
wird. Im Fensterbetrieb laufen VU1 und GS in eigenen Threads, deshalb liegt die Last dort weit unter dem
16,7-ms-Budget.

Hinweis: Eine frühere Zwischenangabe von 270–300 fps headless betraf nur Läufe, die bis Titel und Demo
kamen, nicht das Rennen.

## Start- und Buildzeiten

| Vorgang | Zeit |
|---|---|
| `disc.py iso` (cue/bin → iso, 512 MB) | 3,9 s |
| Recompiler-Werkzeuge (`eerecomp`, `vurecomp` …) | ca. 9 s |
| `port.py` komplett: Übersetzung, ein Erkundungslauf über 3600 Frames, VU-AOT, Build | 53 s |
| inkrementeller Neubau nach neuen VU1-Programmen | 7 s |

## Optimierungen

Keine. Die Zielrate wird mit großer Reserve erreicht. Genauigkeit und Synchronisation sind unverändert.
