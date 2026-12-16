# Driver: Parallel Lines – Testport mit dem aktuellen Framework

Stand: 12.12.2026, Branch `fix/driver-parallel-lines`

Ziel war es, Driver: Parallel Lines (PAL, Europa) mit dem aktuellen Framework zu rekompilieren. Dabei durfte Wild Wild Racing (WWR) in keiner Weise beeinträchtigt werden.

## Ergebnis

| | erster Port | jetzt |
|---|---|---|
| Start | Halt nach 5,3 Mio. Zyklen (Sprung auf Adresse 0) | Menüs, Zwischensequenz und freie Fahrt durch die Stadt mit HUD |
| Geschwindigkeit im Spiel (Fenster, Vulkan) | – | 50,02 fps = 1,000× Echtzeit (PAL) |
| längster Frame (12 000 Frames) | – | 29,5 ms, kein Stall über 50 ms |
| Audio | – | 48 017 Samples/s; keine Aussetzer außer einem beim Start |
| interpretierter Code | – | keine EE-Interpreter-Einsprünge, 0 interpretierte VU1-Aufrufe |

Spielinhalte, Bilder und generierter Code bleiben lokal und sind nicht im Repository.

## Gefundene Ursachen und Änderungen

### 1. Das Spiel schreibt Aufrufe in seinem eigenen Code um (Commit `b044338`)

**Symptom:** `operator new` erhielt von `malloc` einen Nullzeiger. Das Spiel sprang danach auf Adresse 0 und hielt an.

**Ursache:** Beim Start ersetzt Driver in den libc-Funktionen `malloc`, `free`, `memalign` und `realloc` die `jal`-Befehle durch Sprünge zu seinem eigenen Speicherverwalter. Der rekompilierte Code enthielt aber noch die ursprünglichen Ziele. So landete der Aufruf in der libc-Version, deren Heap nie eingerichtet wurde.

**Änderung:**
- Explore-Läufe vergleichen den geladenen Code mit dem Stand am Laufende (`--code-patches`). Jeder umgeschriebene `j`/`jal`-Befehl wird gemeldet.
- `port.py` und `port.sh` sammeln diese Stellen in `games/<name>/dynamic.txt`.
- `eerecomp --dynamic` übersetzt genau diese Stellen als Sprünge, deren Ziel zur Laufzeit aus dem Speicher gelesen wird. Dafür wird der vorhandene Mechanismus für dynamische Sprünge verwendet.

Bei Driver sind das fünf Stellen. WWR schreibt keine Aufrufe um: Sein neu übersetzter Code ist bitgleich zum alten.

### 2. Die GPU war der Engpass (Commit `97260ce`)

**Messung vorher:** 41,4 fps (bei 50 Soll), GPU zu etwa 100 % ausgelastet. Es gab rund 1 070 Raster-Dispatches pro Frame. Fast alle Batch-Wechsel hatten denselben Grund: Das Spiel zeichnet jedes Objekt abwechselnd in zwei Framebuffer (CT16S, gleiche Breite) über denselben Z-Puffer. Jeder Wechsel beendete den Batch.

**Änderung:** Ein Batch darf jetzt zusätzlich in einen zweiten Framebuffer schreiben. Bedingungen dafür:
- gleiche Breite und gleicher Z-Puffer;
- beide Framebuffer, der Z-Puffer und alle Texturen, die der Batch liest, überschneiden sich im GS-Speicher nicht;
- das wird bei jedem neuen Primitiv über das gewachsene Rechteck geprüft.

Der Shader liest den Framebuffer ohnehin pro Primitiv und arbeitet die Primitive eines Pixels in ihrer Reihenfolge ab. Das Ergebnis bleibt deshalb exakt gleich. Batches mit nur einem Ziel verhalten sich wie bisher.

**Messung nachher:** 50,02 fps, mittlere Framezeit 20,0 ms, GPU etwa 84 %.

### 3. Diagnose für PAL-Spiele (Commit `a590f98`)

Die Diagnose rechnete fest mit 60 Hz. Ein PAL-Spiel mit vollen 50 fps erschien deshalb als „0,83× Echtzeit“, und der ganze Lauf galt als ein einziges „slow“-Ereignis. Die Schwellen sind jetzt 90 % bzw. 95 % der Bildrate des Spiels. Für NTSC-Spiele wie WWR ändert sich nichts (54/57 fps).

## Absicherung von Wild Wild Racing

| Prüfung | Ergebnis |
|---|---|
| WWR neu übersetzt (mit `--dynamic`-Unterstützung) | generierter Code bitgleich (SHA-256) |
| Headless 7 500 Frames | 36 883 590 286 Zyklen, unverändert |
| Headless 11 000 Frames mit Rennen, 55 Bilder alt gegen neu | alle 55 Bilder identisch, 54 087 275 172 Zyklen in beiden |
| Driver, 12 000 Frames, 60 Bilder alt gegen neu (GPU-Änderung) | alle 60 Bilder identisch |
| ctest Windows (UI-Build) | 8/10, nur die bekannten `gt3_state` und `gt3_core` |
| ctest Linux | 9/10, nur das bekannte `gt3_state` |
| Linux headless 1 500 Frames (beide Builds) | 7 390 676 414 Zyklen, unverändert |

## Persönlicher Spieltest (12.12.2026)

Gespielt wurde im Fenster mit Tastatur und Diagnosebuild, in zwei Läufen. Urteil: „Läuft super gut, keine Ruckler, Sound klingt super.“

| Lauf | Frames | Geschwindigkeit | Ereignisse |
|---|---|---|---|
| 1 | 5 309 (106 s) | 49,93 fps = 0,999× | Unterlauf beim Start; ein Hänger von 315 ms beim Laden mit kurzem Tonaussetzer; 78 ms beim Ändern der Fenstergröße |
| 2 | 4 642 (93 s) | 49,96 fps = 0,999× | Unterlauf beim Start; ein Hänger von 255 ms beim Laden mit kurzem Tonaussetzer |

Lenkung: Driver lenkt nur mit dem linken Analogstick, nicht mit dem Steuerkreuz. Das gilt auch beim Fahren mit gedrücktem Gas, gemessen ab einem Savestate. Das Pad liefert die Daten des Steuerkreuzes korrekt, auch im druckempfindlichen Modus. Auf der Tastatur lenkt man deshalb mit J/L, die Pfeiltasten sind das Steuerkreuz. Nach diesem Hinweis lief der Test ohne Probleme.

## Die Hänger aus dem Spieltest

In beiden Läufen gab es je einen einzelnen Hänger von 250–320 ms mit kurzem Tonaussetzer. Die Ursachen waren verschieden.

**Lauf 2, 255 ms: das Schreiben der Memory Card (Commit `6882803`).** In diesem Frame rechnete der Emulations-Thread selbst 243 ms, ohne Disc-Zugriffe und ohne Interpreter. Die Kartendatei bekam genau zu diesem Zeitpunkt ihren Zeitstempel (Profil gespeichert). Das Framework schrieb die 8,6 MB große Kartendatei nach 50 ruhigen Frames im Emulations-Thread: erst in eine Temporärdatei, dann mit `FlushFileBuffers` auf die Platte, dann per Umbenennen an ihren Platz. Jetzt kopiert der Emulations-Thread die Karte nur noch, und ein eigener Thread schreibt die Kopie auf demselben sicheren Weg. Das Ergebnis wird beim nächsten Flush übernommen. Schlägt das Schreiben fehl, gilt die Karte wieder als ungespeichert und der Versuch wird wiederholt. Explizites Speichern beim Beenden, `cards_unsaved` und Reset warten auf einen laufenden Schreibvorgang. Im Web-Build ändert sich nichts.

**Lauf 1, 315 ms: Der Render-Thread gab drei Frames lang kein Bild aus.** Die Emulation wartete 312 ms auf ihn. Der Render-Thread selbst meldete dabei kaum Arbeit. Er war also außerhalb seiner Messpunkte blockiert, in der Fensternachrichtenschleife. Alle GPU-Pipelines entstehen schon beim Start, Shader-Kompilieren scheidet damit aus. Der Hänger trat in keinem anderen Lauf auf, auch nicht in fünf eigenen Fensterläufen. Am wahrscheinlichsten ist ein Verschieben oder Anklicken des Fensters: Windows hält die Nachrichtenschleife an, solange die Titelleiste gezogen wird. Die Diagnose markiert deshalb jetzt auch Verschieben und Fokuswechsel als Fensterereignis (Commit `5eabbe0`).

Absicherung: Der Memory-Card-Test besteht unter Windows und Linux, unter Windows auch 30-mal hintereinander. WWR bleibt bei 7 500 Frames und 11 000 Frames mit 55 Bildern zyklen- und bildgleich. Die Tests stehen unverändert bei 8/10 unter Windows und 9/10 unter Linux, Linux headless bleibt bei 7 390 676 414 Zyklen.

Praxistest mit Speichern (12.12.2026): Die Karte wurde geschrieben. Die längste Rechenzeit der Emulation in einem Frame lag im ganzen Lauf bei 12 ms, vorher waren es 243 ms. Es gab keine Tonaussetzer, die Geschwindigkeit lag bei 50,12 fps.

## Robustheit: zufällige Explore-Läufe (12.12.2026)

Missionen und spätere Spielteile lassen sich nicht einfach ansteuern. Deshalb wurde Driver mit zufälliger, aber plausibler Eingabe erkundet. Die Läufe protokollieren jeden Code-Einsprung, der noch nicht übersetzt ist, jedes neue VU1-Programm und jeden umgeschriebenen Aufruf.

| Läufe | Start | Spielzeit | Inhalt |
|---|---|---|---|
| 3 | Savestate in der Fahrt | je 15 000 Frames (5 min) | Fahren, Aussteigen, zu Fuß, Schießen, Pausenmenü mit Karte |
| 2 | Savestate in der Fahrt | je 25 000 Frames (8,3 min) | dasselbe, länger; Taxi, Neustart-Dialog |
| 2 | Spielstart | je 9 000 Frames | zufälliges Klicken durch alle Menüs: Profil, Namenseingabe, Setup, Memory-Card-Dialoge |

Ergebnis:
- Kein Absturz.
- Kein fehlender EE-Code: Die statische Analyse hatte alle Einsprünge schon gefunden.
- Nur die fünf bekannten Code-Umschreibungen.
- Zwei neue VU1-Programme, die bisher interpretiert liefen. Sie sind jetzt übersetzt, der Port enthält 168 statt 165 VU1-Programme.
- Die einzige Warnung, `[vu0] cfc2 28`, war das Lesen von FBRST. Es lieferte schon vorher korrekt 0 und ist jetzt ausdrücklich behandelt (Commit `1211d16`), die Warnung entfällt.

Nebenbefund: Das Setup-Menü von Driver bietet selbst „Aspect Ratio: Widescreen“.

## Höhere interne Auflösung (12.12.2026)

Mit `PS2_SCALE=2` oder `PS2_SCALE=3` rendert die GPU intern in doppelter oder dreifacher Auflösung (1280×1024 bzw. 1920×1536 statt 640×512).

Zwei Änderungen waren dafür nötig:

- **CLUT-Laden parallel (Commit `f9804d9`):** Paletten wurden bisher von einer einzigen Arbeitsgruppe nacheinander geladen. Jetzt lädt je ein GPU-Thread einen Paletteneintrag. Das spart in der Stadtfahrt etwa 3 ms GPU-Zeit pro Bild (4,4 → 1,5 ms).
- **Zwei Hänger in der Befehlswarteschlange (Commit `1736cce`):** Bei 2× und 3× blieb das Spiel nach etwa einer Minute stehen. Der VU-Thread wartete auf Platz in der Warteschlange zum Render-Thread, und dieser wartete auf Arbeit in der leeren Warteschlange. Es gab zwei Ursachen:
  - Ein großer Eintrag am Pufferende passte nie, auch nicht in den leeren Puffer.
  - Der Render-Thread konnte das „ich warte“-Signal des VU-Threads löschen, bevor dieser schlief. Danach weckte ihn niemand mehr.

  Bei 1× trat das nur deshalb nicht auf, weil die Warteschlange dort nie voll lief.

Messung im Fenster (3000 Frames Stadtfahrt mit zufälliger Eingabe, RTX 2060 SUPER):

| Interne Auflösung | Geschwindigkeit | Längstes Bild | Ton |
|---|---|---|---|
| 1× | 50,06 fps | 31,7 ms | ohne Aussetzer |
| 2× | 50,03 fps | 30,1 ms | praktisch ohne Aussetzer (17 ms pro Minute) |
| 3× | 41,9 fps | 64,8 ms | deutliche Aussetzer |

2× läuft also mit voller Geschwindigkeit. 3× ist auf dieser Grafikkarte zu schwer.

Absicherung: WWR (55 Bilder, 54 087 275 172 Zyklen; 7500 Frames mit 36 883 590 286 Zyklen) und Driver (60 Bilder) sind bit-identisch zu vorher. Die übrigen Tests sind unverändert: ctest unter Windows 8/10 (bekannte Fehlschläge gt3_state und gt3_core), Linux 9/10 mit 7 390 676 414 Zyklen, Memory-Card-Test 30/30.

## Krisseln im Spieltest bei 2× (12.12.2026)

Im Spieltest wurde das Bild nach einer Weile „krisselig“: Auf Auto, Figur und Boden lagen viele helle Einzelpunkte. Zwei Dinge wurden gefunden.

**Mipmaps fehlten (behoben, Commit `8ae66cc`).** Driver nutzt Mipmaps auf breiter Front: bis zu drei Zusatzstufen mit Filterung zwischen den Stufen. Der GPU-Renderer tastete bisher immer die volle Textur ab, verkleinert dargestellte Texturen flimmerten daher. Jetzt wählt er die Stufe pro Pixel wie die PS2 (LOD = log2(1/Q)·2^L + K). Entfernte Texturen sind dadurch ruhiger. Absicherung: WWR bleibt bit-identisch, alle Zyklen sind unverändert. Bei Driver ändern sich 34 von 60 Testbildern; entfernte Texturen sind dort weicher, Bildfehler gibt es nicht.

**Punkte im Licht von Laternen und Scheinwerfern (behoben am 13.12., siehe „Lichtmaske bei Nacht“).** Die Punkte selbst entstehen anders:
- Nachts baut Driver für Lichtkegel eine Maske. Es zeichnet den Kegel mit Tiefentest gegen die Szene, zeichnet ihn weich, zieht einen Schwellwert ab und überträgt das Ergebnis per Alpha-Bit in den Bildpuffer.
- Danach hellt das Spiel nur dort auf, wo das Bit gesetzt ist (Destination-Alpha-Test).
- Am Auto bleibt die Maske an einzelnen Pixeln offen, dort scheint das Licht punktförmig durch.

Deshalb tritt es erst „nach einer Weile“ auf, nämlich bei Dämmerung und Nacht. Es zeigt sich auch bei 1× und genauso im Software-Renderer.

Ausgeschlossen wurden:
- veraltete Teilpixel im Grafikspeicher,
- der VU-Code,
- die bilineare Filterung,
- die Genauigkeit der Tiefenberechnung: Der Software-Renderer rechnet in doppelter Genauigkeit und zeigt dasselbe.

Das GS-Dithering, das Driver dabei gezielt einschaltet, löst es ebenfalls nicht. Ohne Vergleich mit echter Hardware bleibt offen, ob die PS2 hier anders rechnet.

## Stabilität bei 2× (12.12.2026)

Langläufe bei 2× mit zufälliger Eingabe:
- drei Läufe ohne Fenster nacheinander, je 30 000 Frames (10 Minuten Spielzeit),
- ein 10-Minuten-Lauf im Fenster.

Alle liefen ohne Absturz durch.

**Absturz unter fremder GPU-Last (behoben, Commit `8d642c2`).** Liefen drei Instanzen gleichzeitig ohne Fenster, stürzten welche mit „Device lost“ ab. Bei 1× war es genauso, es hing also nicht an der Auflösung. Im Log stand zuerst „Not enough memory left“ beim Hochladen von Daten.

Ursache: Der Render-Thread gab GPU-Arbeit ab, ohne je auf die GPU zu warten. Im Fenster bremst die Bildausgabe das von selbst, ohne Fenster nichts. Teilten sich mehrere Programme die GPU, fiel sie zurück. Die wartenden Uploads belegten dann immer mehr Speicher, bis wgpu keinen mehr bekam und das Gerät verlor.

Jetzt wartet der Render-Thread einmal pro Halbbild, sodass höchstens vier Halbbilder bei der GPU offen sind. Hält die GPU mit, wartet er nie.

Danach liefen drei gleichzeitige 2×-Instanzen fehlerfrei durch, mit denselben Zyklenzahlen wie einzeln. Auch im Spiel kann so etwas vorkommen, wenn nebenher etwas anderes die GPU stark belastet; dann wird das Spiel jetzt langsamer, statt abzustürzen.

Im Fenster lief 2× danach 10 Minuten mit 49,97 fps. Zwei Ruckler von 250 und 279 ms gab es kurz vor Ladevorgängen. Die neue Wartestelle war daran nicht beteiligt (0 ms gewartet). Dieselben Ruckler zeigt auch der Spieltest mit dem alten Stand (bis 263 ms, siehe Offene Punkte).

Absicherung: WWR bleibt bit-identisch (55 Bilder, 54 087 275 172 Zyklen), ctest unter Windows unverändert 8/10.

## Hauptmenü (13.12.2026)

Driver hat jetzt das Hauptmenü aus M3. Es wird nur für Driver eingeschaltet, neu entwickelt wurde nichts.
- **Build:** `build/native-driverpl-ui` mit `PS2_UI=ON`.
- **Titel:** Das Manifest trägt „Driver: Parallel Lines“; geprüft wird das ISO gegen die SHA-256 des Startprogramms SLES_540.27 (PAL).
- **Ablage:** Konfiguration und Memory Card liegen unter `%APPDATA%\ps2-recomp\SLES-54027\`.

Zwei kleine Framework-Ergänzungen, Commit `9b7dd3f`:
- `ps2run --menu --widescreen`: Das aus dem Menü gestartete Spiel läuft in 16:9 wie mit `--widescreen` auf der Kommandozeile. Bei der Rückkehr ins Menü startet sich das Programm mit demselben Schalter neu.
- `port.py --ui` baut den Menü-Build neben dem normalen Build. Das Driver-Portskript nutzt das zusammen mit `--title`.

Tests:
- **Menüstart:** Ein falsches Image wird abgelehnt, das richtige als „SLES-54027 (PAL)“ erkannt.
- **Rückkehr ins Menü:** drei Zyklen „Play → 20 s Spiel → Rückkehr“ ohne verbleibende Prozesse. Der neu gestartete Prozess trägt `--menu --widescreen`.
- **Geschwindigkeit:** Aus dem Menü gestartet liefen bei 2× in 260 s Spielzeit 12 980 Frames (49,9 fps), bis in die freie Fahrt.
- **Gegenprobe Wild Wild Racing:** Menüstart und Rückkehr wie bisher, 55 Bilder bit-identisch mit unveränderten Zyklen, ctest 8/10 wie bisher.

Grenzen:
- Settings und Mods bleiben Platzhalter (M4).
- Die interne Auflösung kommt weiter aus `PS2_SCALE`; das Startskript setzt 2×.
- Der Diagnosebuild bleibt ohne Menü (`Driver-starten.bat <Ordner> diag`).

## Weitere Spielteile (13.12.2026)

Geprüft wurde ohne Fenster, Schritt für Schritt über Savestates und Bildausgaben. Als Spielstand diente eine Kopie der Memory Card aus dem persönlichen Spieltest.

| Bereich | Ergebnis |
|---|---|
| Videos | Logos beim Start, die Video-Kachelwand im Menü, unter Extras der Trailer und „Best of Car Chases“: laufen sauber durch, danach geht es zurück ins Menü |
| Laden | Der Spielstand lädt („Load Successful“) und führt in die Werkstatt, den Knotenpunkt nach der ersten Mission |
| Speichern | Pausemenü → Profiles → Save Profile → Überschreiben bestätigen: „Save Successful“, die Kartendatei ist geschrieben. Ein Kaltstart mit dieser Karte lädt den Stand wieder |
| Pausemenü | alle Reiter: Back to Game, Restart, Profiles, Settings, Stats, Extras |
| Settings | Controls, Display, Audio; Audio-Modus Stereo/Surround/Mono umschaltbar |
| Zufallsläufe ab der Werkstatt | 2 × 15 000 Frames: kein Absturz, kein fehlender Code |

**Fehler gefunden und behoben: Progressive Scan (Commit `2021452`).** Unter Settings → Display bietet Driver „Progressive Scan“ an und schaltet dann auf 480p um (`SetGsCrt` Modus 0x50, 60 Hz). Das Framework rechnete die sichtbaren Zeilen nur für PAL- und NTSC-Halbbilder. Deshalb zeigte es 214 der 480 Zeilen, nämlich die obere Bildhälfte vergrößert. Jetzt kennt die Bildausgabe den Videomodus und zeigt bei 480p alle 480 Zeilen ab Zeile 35.

Geprüft:
- Der Bestätigungsdialog mit Countdown ist vollständig sichtbar.
- Nach 15 Sekunden ohne Antwort schaltet das Spiel selbst auf PAL zurück.
- Mit „YES“ läuft das Spiel in 480p weiter, mit vollständigem Bild.

Absicherung: Driver 60 Bilder bit-identisch mit unveränderten Zyklen, WWR 55 Bilder bit-identisch, ctest 8/10 wie bisher.

**Nicht geprüft**, weil es gezieltes Fahren braucht: Missionen ab der ersten, Zwischensequenzen zwischen den Missionen sowie das Scheitern und Wiederholen einer Mission. Ohne Eingabe scheitert die erste Mission in den ersten Minuten nicht; das Auto steht, und die Polizei kreist. (Nachtrag: Sie scheitert nach gut 3 Minuten, siehe „Automatischer Missionstest“.)

## Lichtmaske bei Nacht (13.12.2026)

Die Punkte im Licht von Laternen und Scheinwerfern sind behoben (Commit `bf790bb`).

**Ursache:** Driver baut die Lichtmaske in einem 16-Bit-Puffer mit 5 Bit pro Farbkanal. Jeder Lichtkegel wird zweimal hineingezeichnet:
- Vorderseiten addieren 8,
- Rückseiten addieren 248, also −8, weil der Wert überläuft.

Wo beide Seiten den Tiefentest bestehen, heben sie sich auf. Die Farbe wird über das Dreieck interpoliert, auch wenn alle drei Ecken denselben Wert haben. Beide Renderer rechneten dabei eine gewichtete Summe in Gleitkomma. An manchen Pixeln ergab das 7,9999 statt 8. Beim Speichern in 5 Bit fiel dieser Schritt weg, die Maske blieb an dem Pixel offen, und das Licht schien punktförmig durch.

**Behebung:** Farbe und Nebel starten jetzt am ersten Eckpunkt und addieren nur die Differenzen, wie die Gradienten der GS. Ein Kanal, der an allen Ecken gleich ist, bleibt damit exakt. Die Änderung gilt im Software- und im GPU-Renderer.

**Nachweis:** Ein Nachbau des Kegel-Durchgangs in Python mit exaktem Tiefentest sagt die Maske voraus. Vorher wichen rund 44 000 Pixel davon ab, jetzt stimmt sie praktisch pixelgenau überein. Im fertigen Bild sind die Punkte auf Heckscheibe, Figuren und Straße verschwunden, bei 1× und bei 2×.

**Absicherung:**
- Die Zyklen sind unverändert: WWR 54 087 275 172, Driver 70 780 523 037.
- Die Testbilder ändern sich gewollt, mit dem Auge ist kein Unterschied zu sehen:
  - WWR: 42 von 55 Bildern. Fast alle Abweichungen betragen 1–3 Stufen. Konstante Farben wie 128 („Textur unverändert“) wurden vorher oft als 127,99 gerechnet und abgeschnitten.
  - Driver: 34 von 60 Bildern, meist genau eine Stufe des 16-Bit-Puffers.
- ctest unter Windows: unverändert 8/10, mit den bekannten Fehlschlägen gt3_state und gt3_core.

## Einstellungen im Hauptmenü (13.12.2026)

Hauptmenü und F2-Menü haben jetzt Einstellungen, die wirken (Commit `9564103`). Settings war bisher ein Platzhalter.

| Bereich | Zeile | Wirkung |
|---|---|---|
| Graphics | Internal resolution (1×, 2×, 3×) | beim Start der Grafik. Weicht die Wahl im Hauptmenü von der laufenden ab, startet „Start game“ das Programm einmal neu und geht direkt ins Spiel. Im Spiel gilt sie nach der Rückkehr ins Hauptmenü. |
| Graphics | Widescreen (16:9) | beim Spielstart: Driver liest die Bildformat-Einstellung der Konsole beim Booten |
| Graphics | Fullscreen | sofort, wie F11 |
| Audio | Volume (0–100 %) | sofort, auf quadratischer Kurve: 50 % ist ein Viertel des Pegels, damit die Stufen gleichmäßig klingen |
| Audio | Mute | sofort |

- **Speicherung:** Alles landet in `config.json` des Spiels (`graphics`, `audio`, dazu die Abdunkelung des F2-Menüs). Das Format bleibt Version 1. Ältere Builds lesen die Datei weiter und behalten die neuen Schlüssel.
- **Vorrang:** `--widescreen` auf der Kommandozeile oder die Umgebungsvariable `PS2_SCALE` haben Vorrang. Die betroffene Zeile ist dann gesperrt und nennt den Grund.
- **Kommandozeile:** Beim Start über die Kommandozeile bietet das F2-Menü Lautstärke, Stumm und Vollbild für diesen Lauf an. Gespeichert wird dabei nichts.
- **Startskript:** Es öffnet das Menü jetzt ohne `PS2_SCALE` und ohne `--widescreen`. Die bisherigen Werte (2×, 16:9) stehen in der Konfiguration.
- **Nebenbei behoben:** Das F2-Menü trug den Standardtitel „PS2 Recomp“ statt des Spieltitels.

**Absicherung:**
- Bedienung mit echten Tastenereignissen und Screenshots: Werte ändern sich, „Saved“ erscheint, die Hinweise auf den Neustart stehen an der richtigen Stelle.
- Ablauf: Auflösung umstellen, Start game, ein Neustart direkt ins Spiel mit 2×, Rückkehr ins Hauptmenü wieder mit 2×. Zwei Durchgänge Spielen und Zurück, kein Prozess bleibt übrig.
- Lautstärke gemessen: Dieselbe Spielszene ist bei 50 % genau 4-mal leiser im Pegel (2105 → 530). Bei 100 % geht der Ton unverändert ans Gerät.
- WWR-Hauptmenü ebenfalls geprüft. Neue Tests für Speichern und Laden der Einstellungen und für ungültige Werte.
- WWR und Driver bleiben bild- und zyklengleich. ctest: 8/10 wie bisher, mit den bekannten Fehlschlägen gt3_state und gt3_core.

## Tastenbelegung (13.12.2026)

Tastatur und Controller lassen sich jetzt im Hauptmenü und im F2-Menü umbelegen (Commit `4ca633b`). Neuer Bereich **Controls**:

| Zeile | Wirkung |
|---|---|
| Keyboard | eine Zeile je Pad-Taste und je Richtung der beiden Analogsticks |
| Controller | eine Zeile je Pad-Taste; die Trigger bleiben druckempfindlich auf L2/R2 |
| Left / Right stick deadzone (0–50 %) | Weg des Sticks, den das Spiel nicht sieht; der Rest wird auf den vollen Bereich gestreckt. 0 % (Standard) lässt den Stick unverändert. |
| Vibration (0–100 %) | Stärke der Motoren |

**Bedienung:**
- Enter auf einer Zeile wartet bis zu acht Sekunden auf die neue Taste oder den Knopf.
- Esc behält die alte Belegung, Entf löscht sie.
- Nimmt man eine Taste, die schon belegt ist, verliert die andere Funktion sie. Ein Hinweis nennt das, z. B. „Space no longer does Cross.“
- „Reset keyboard“ und „Reset controller“ (zweimal drücken) stellen die Standardbelegung wieder her.
- F1, F2, F9, F11 und Esc bleiben dem Programm vorbehalten.

**Speicherung und Anzeige:**
- Alles wird sofort in `config.json` unter `input` gespeichert.
- Tasten werden nach ihrer Position gespeichert. Die Zeilen zeigen aber die Beschriftung des aktiven Layouts.
- Auf deutscher Tastatur heißt die Standardtaste für Cross deshalb „Y“. Das ist dieselbe physische Taste wie das bisherige „Z“ im englischen Layout.

**Kommandozeile:** Bei einem Start über die Kommandozeile gelten Änderungen nur für diesen Lauf.

**Absicherung:**
- Bedienung mit echten Tastenereignissen und Screenshots: umbelegen, Konflikthinweis, löschen, zurücksetzen, Controller-Seite, Deadzone und Vibration. Die Werte landen in der Konfiguration.
- Im laufenden Spiel kommt eine umgelegte Taste als Cross an (Pad-Trace `4000`). Die alte Taste löst nichts mehr aus.
- Nach „Reset keyboard“ im F2-Menü gilt wieder die Standardbelegung.
- Neue Tests für Speichern und Laden der Belegung und für ungültige Werte.
- Ohne Änderung bleibt alles wie vorher: WWR und Driver bild- und zyklengleich, ctest 8/10 wie bisher.
- Ein echter Controller war beim Test nicht angeschlossen. Controller-Belegung, Deadzone und Vibration am Gerät prüft der Spieltest.

## VSync und Audiogerät (13.12.2026)

Zwei weitere Einstellungen im Hauptmenü und im F2-Menü (Commit `6b62e7b`):

**Graphics → VSync** (Standard: aus, wie bisher)
- Das Fenster wartet vor jedem Bild auf den Bildwechsel des Monitors. Dadurch gibt es kein Tearing, aber etwas mehr Verzögerung.
- Die Umschaltung wirkt ab dem nächsten Bild.
- Driver läuft weiter mit 50 fps. Auf einem 60-Hz-Monitor werden die 50 Bilder dabei ungleichmäßig verteilt; das liegt an PAL. Ein Monitor mit variabler Bildrate (G-Sync/FreeSync) vermeidet das.

**Audio → Output device**
- Zur Wahl stehen der Systemstandard und die angeschlossenen Ausgabegeräte. Der Wechsel wirkt sofort, auch mitten im Spiel. Was schon in der Warteschlange liegt, spielt auf dem neuen Gerät weiter.
- Fehlt das gespeicherte Gerät beim Start, steht es als „(not connected)“ in der Liste, und der Standard spielt.
- Damit der Wechsel unter laufender Emulation sicher ist, schützt jetzt eine eigene Sperre den Tonpuffer statt der Gerätesperre von SDL.

**Speicherung:** in `config.json` als `graphics.vsync` und `audio.device`.

**Absicherung:**
- Im Menü umgeschaltet: Das Log zeigt „vsync on“ und den Gerätenamen.
- Im Spiel mit VSync und ausdrücklich gewähltem Gerät gestartet: 50 fps, Ton läuft.
- Über F2 zurück auf den Standard gewechselt: Der aufgezeichnete Ton läuft nach dem Menü weiter.
- Neue Config-Tests.
- WWR und Driver bild- und zyklengleich, ctest 8/10 wie bisher.

## Themes pro Spiel (13.12.2026)

Hauptmenü und F2-Menü lassen sich jetzt pro Spiel gestalten (Commit `2a3afb3`). Das Aussehen steht in `theme.ini`-Dateien. Gelesen werden zwei, Werte der späteren gewinnen:

1. `theme\theme.ini` neben dem Programm: das Theme, das der Port mitbringt;
2. `theme\theme.ini` im Konfigordner des Spiels: eigene Änderungen des Spielers.

| Abschnitt | Inhalt |
|---|---|
| `[theme]` | Grund-Theme (eines der Konsolen-Themes von recomp-ui), Hintergrundbild hinter dem Hauptmenü und seine Abdunkelung, Logo links neben dem Menü (wo das Fenster Platz lässt), Deckkraft der Panels |
| `[colors]` | die 16 Farben von recomp-ui, z. B. `accent = #F05A28` |

- **Theme-Auswahl:** Unter Graphics → **Menu theme** wechselt man sofort zwischen dem Theme des Spiels („Game“) und den Konsolen-Themes (PS2, PS1, PSP, Xbox, GameCube, Dreamcast, Saturn, N64). Die Wahl wird gespeichert.
- **Bilder:** Bilder müssen PNG sein, höchstens 32 MB und 8192 Pixel pro Seite. Sie werden mit stb_image geladen (gemeinfrei/MIT, auf einen Commit gepinnt). Fehlende oder kaputte Bilder werden übersprungen und im Log genannt.

**Driver-Theme** (im Driver-Repo unter `theme/`):
- Farben: Dunkelgrau mit Orange-Rot als Akzent und Bernstein für Überschriften und Fokus.
- Hintergrund: eine nächtliche Skyline. Sie ist per Skript aus Zufallszahlen erzeugt (`scripts/theme-hintergrund.py`) und enthält keine Spieldaten.
- Das Bild selbst liegt nicht im Repo, weil `*.png` dort zum Schutz vor Screenshots ausgeschlossen ist. `port-driver.sh` erzeugt es.
- Ein Logo liegt nicht bei, weil das Spiel-Logo Spieldaten wäre. Wer eines möchte, legt es mit einer eigenen `theme.ini` im Konfigordner fest.
- Das Startskript kopiert das Theme bei jedem Start neben das Programm.

**Absicherung:**
- Screenshots: Hauptmenü mit Hintergrund, Logo und Farben; Umschalten der Themes, auch zurück auf „Game“; eine Spielerdatei, die nur den Akzent ändert; das F2-Menü im Spiel.
- Unbrauchbare Bilder (kein PNG, Datei fehlt) werden übersprungen, das Menü läuft weiter.
- Tests für das Lesen und Zusammenführen der Dateien und für die Theme-Wahl in der Config.
- WWR ohne Theme-Dateien sieht aus wie vorher. WWR und Driver bild- und zyklengleich, ctest 8/10 wie bisher.

## Schlichteres Menü-Design (13.12.2026)

Menüliste und Schrift sind moderner und ruhiger. Das Menümodell von recomp-ui (Abschnitte, Seiten, Navigation, Bestätigungen, Hinweise) bleibt unverändert. Gezeichnet wird es jetzt aber von einem eigenen Renderer (`ui/src/recomp_view.cpp`) statt von recomp-ui's ImGui-Renderer. Die vendorte Kopie von recomp-ui ist nicht verändert.

**Aussehen:**

| Bereich | Darstellung |
|---|---|
| Panel | ein Panel mit Spieltitel und dezentem Untertitel (Spiel-ID bzw. „Paused“) |
| Abschnitte | schlichte Textliste links; der gewählte mit weicher Fläche und Akzentstrich |
| Zeilen | flache Zeilen mit feinen Trennlinien |
| Werte | Schalter statt „On/Off“, „‹ Wert ›“ für Auswahllisten, Füllbalken mit Prozent für Zahlen, „›“ statt „OPEN“ |
| Tastenbelegung | Steuerung links, belegte Taste rechts (statt „Cross: Y“) |
| Hilfe | Beschreibung nur für die gewählte Zeile, in einer Hilfezeile unter der Liste |
| Fußzeile | Tasten als kleine Tastenkappen; im F2-Menü ein „Resume“-Knopf |
| Hinweise | als Karte am oberen Rand |

- **Schrift:** Inter (SIL Open Font License 1.1), Regular und SemiBold. Die Schrift ist ins Programm eingebettet; es liegen keine Schriftdateien neben der exe. Herkunft und Prüfsummen stehen in `third_party/inter/VENDORED.md`. Inter steht auch unter About → Licenses.
- **Skalierung:** Panel, Schrift und Abstände wachsen ab 720 Pixel Fensterhöhe in Viertelschritten mit.
- **Schmale Fenster:** Abschnitte und Seite erscheinen nacheinander statt nebeneinander.
- **Themes:** Farben, Hintergrund und Logo der Themes wirken wie bisher.

**Absicherung:**
- Screenshots aller Seiten des Hauptmenüs, Controls → Keyboard, Belegen einer Taste mit Hinweis, F2-Menü im Spiel, Umschalten der Konsolen-Themes, WWR ohne Theme, schmales Fenster.
- WWR und Driver bild- und zyklengleich, ctest 8/10 wie bisher.

## Mods, Stufe 1 (13.12.2026)

Die Mods-Seite im Launcher ist kein Platzhalter mehr. Mods sind normale PCSX2-Patchdateien (`.pnach`):

- **Ordner:** `mods\` neben dem Programm (vom Port mitgeliefert) und `mods\` im Konfigordner des Spiels (eigene des Spielers, „Open mods folder“ öffnet ihn).
- **Einträge:** Jeder `[Abschnitt]` einer Datei ist ein eigener Schalter. Autor und Beschreibung kommen aus der Datei.
- **Passende Version:** Dateien, deren Name ein anderes Spiel oder eine andere Programmversion nennt (Serial bzw. CRC wie bei PCSX2), werden unter „Left out“ mit Grund aufgeführt. Die CRC von Driver ist `D720770D`.
- **Speichern:** Die Schalter stehen in der Konfiguration (`mods.enabled`) und wirken beim nächsten Spielstart.

**Code oder Daten:** Driver läuft als statisch übersetzter Code.

| Patch ändert | Wirkung |
|---|---|
| Daten | wirkt beim Spielstart wie bisher `--patches` (einmal beim Boot oder jedes Bild) |
| Instruktionen im übersetzten Code | ändert nur den Speicher, nicht den übersetzten Code |

Ein Mod mit einem Code-Patch steht deshalb als „Needs rebuild“ auf der Seite und lässt sich nicht einschalten. So wird kein Mod halb angewendet. Wirksam wird er nur in einem neu übersetzten Port (`scripts/port.py --pnach`). Das betrifft die meisten Widescreen- und FPS-Patches aus der PCSX2-Community. Ob eine Adresse übersetzter Code ist, sagt die Laufzeit (`ps2::translated_address`). Sie zählt den ganzen Bereich der übersetzten Einheiten; ein Daten-Patch darin gilt vorsichtshalber als Code.

**Absicherung:**
- Tests für das Lesen der Dateien (Abschnitte, Metadaten, `extended`, Big-Endian, nicht unterstützte Zeilen), die Einordnung Code/Daten, die Namensprüfung, die CRC, das Durchsuchen der Ordner (Datei des Spielers ersetzt die des Ports) und die Schalter in der Konfiguration.
- Praxistest mit drei Testdateien: Daten-Mod eingeschaltet und beim Start übernommen (Spiel läuft normal mit 50 fps), Code-Mod als „Needs rebuild“ mit Erklärung, Datei mit falscher CRC unter „Left out“, leere Seite mit Hinweis auf den Ordner. Die Testdateien sind wieder entfernt.
- Ohne Mods: WWR und Driver bild- und zyklengleich, ctest 8/10 wie bisher.

**Stufe 2 (offen):** Das Port-Skript übernimmt eingeschaltete Code-Mods beim Neubau.

## Hänger beim Laden (13.12.2026)

In einer langen Spielsitzung mit Diagnose (86 944 Frames) gab es zwei Arten von Hängern:

- **Bild hängt 195–263 ms.** Der Render-Thread war in dieser Zeit beschäftigt, die GPU aber nicht
  (Erwerb, Anzeige und Warten jeweils unter 0,1 ms). Alle drei Hänger begannen 28–45 ms, nachdem die
  Diagnose ihre Sekundenzeile (`seconds.csv`) geschrieben hatte – und das tat sie direkt auf dem
  Render-Thread, mit `fflush`, auf eine Festplatte. Die Zeile wird jetzt nur noch zusammengesetzt und
  dem Schreib-Thread der Diagnose übergeben, der die übrigen Dateien ohnehin schreibt. Betrifft nur
  Läufe mit `PS2_DIAG`.
- **Einzelne Disc-Lesezugriffe von 32–75 KB brauchten 119–170 ms** (das Abbild liegt auf einer
  Festplatte, die erst suchen muss). Das betrifft auch normale Builds. Die Disc wird jetzt auf einem
  eigenen Thread mit eigenem Datei-Handle gelesen: Das Laufwerk kündigt einen Bereich an
  (`disc::ready`), der Thread liest ihn, und bis er da ist, wartet der Lesebefehl in emulierter Zeit –
  wie auf der Konsole. Spiel und Ton laufen weiter.

Der Hintergrund-Leser ist an, wenn im Fenster ohne Frame-Grenze gespielt wird (Launcher und
`--window`). Läufe mit `--frames` und ohne Fenster lesen wie bisher sofort, damit Vergleichsläufe
genau gleich bleiben. `PS2_DISC_THREAD=1` bzw. `=0` erzwingt das eine oder andere.

Prüfung:

- Vergleichslauf im Fenster, 12 000 Frames, Festplatte durch einen Lese-Job belastet: alte und neue
  Version ohne Hänger (längster Frame 31,8 bzw. 31,9 ms). Das Abbild lag dabei im Datei-Cache von
  Windows; ein „kalter“ Lesezugriff lässt sich ohne Administratorrechte nicht erzwingen. Mit dem
  Hintergrund-Leser sank die Lesezeit im Emulations-Thread von 27 ms auf 5,5 ms (über den ganzen Lauf).
- WWR 55 Bilder, Driver 60 Bilder ohne Unterschied, Zyklen unverändert; ctest 8/10 wie zuvor.
- Linux (WSL, clang 18): ohne Warnungen, 9/10 Tests (gt3_state wie bisher), 1500 Frames headless mit
  denselben Zyklen in beiden Builds.

## Dreifache Auflösung (13.12.2026)

Messung mit GPU-Zeitstempeln bei 3× (Stadtfahrt, 200 Bilder): 25,1 ms GPU-Zeit pro Bild, davon 19,4 ms
Rastern und 3,7 ms Kopien („Snapshots“).

**Snapshots nur noch seitenweise.** Liest ein Batch Speicher, in den er selbst zeichnet, bekommt er den
Stand von vor dem Batch: Diese Stellen werden vorher kopiert. Bisher war die Kopie ein zusammenhängender
Adressbereich. Driver zeichnet seine Bildeffekte (Tiefenunschärfe u. ä.) aber in 20 senkrechten Streifen,
und jeder Streifen beginnt am oberen Rand. Dort galt der gelesene Bereich als unbegrenzt: die ganze
1024×1024-Textur, die rechnerisch den Z-Puffer überdeckt. So wurden pro Bild 74-mal bis zu 12 MB kopiert.
Jetzt werden genau die 8-KB-Seiten kopiert, die ein Batch liest und zugleich beschreibt. Der Raster-Shader
findet sie über eine Tabelle mit 512 Einträgen. Ein Lesebereich, der im REPEAT-Modus über den Rand der
Textur hinausgeht, zählt als zwei Stücke statt als ganze Textur.

Ergebnis bei 3×:

| | vorher | nachher |
|---|---|---|
| GPU-Zeit pro Bild (Zeitstempel) | 25,1 ms | 21,3 ms |
| davon Kopien | 3,7 ms | 0,5 ms |
| im Fenster, 3000 Bilder Stadtfahrt | 44,9 fps | 49,3 fps |
| Tonaussetzer | 6,2 s pro Minute | 1,0 s pro Minute |
| längstes Bild | 72 ms | 40 ms |

Die Bilder sind bit-identisch: WWR 55 und Driver 60 Bilder (1×), dazu 24 Bilder der Stadtfahrt bei 3×
im Vergleich mit dem alten Stand. Zyklen unverändert, ctest 8/10 wie zuvor, Linux 9/10 mit denselben Zyklen.

Ausprobiert und verworfen (jeweils GPU-Zeit bei 3×, Ausgangswert 21,3 ms):

- Ein GPU-Thread pro PS2-Pixel mit allen 9 Teilpunkten statt einem Thread pro Teilpunkt: 57 ms. Die GPU
  braucht viele Threads gleichzeitig, um Speicherwartezeiten zu überbrücken.
- Texturseiten großer Batches vorher in einen normalen Puffer kopieren (nicht-atomare Lesezugriffe): 21,4 ms.
- Swizzle-Tabellen der 32- und 16-Bit-Formate durch Rechnung ersetzen (nur als Obergrenze gemessen): 21,5 ms.
- Ein atomarer statt zwei Schreibzugriffe für 16-Bit-Pixel (nur als Obergrenze gemessen): 20,8 ms.
- Einstellungen pro Dreieck neu laden statt halten: 23,5 ms.
- DX12 statt Vulkan: 27,5 ms.

Hinweis zur Messung: Mit `PS2_GPU_PROFILE` bekommt jeder GPU-Auftrag einen eigenen Durchgang mit
Zeitstempeln. Kleine Aufträge erscheinen dort teurer als im normalen Betrieb, in dem alle Aufträge eines
Bildes in einem Durchgang laufen. Maßgeblich ist die Messung im Fenster.

Rest: In einzelnen dichten Stellen der Stadt fällt 3× noch auf 37–42 fps. 2× läuft durchgehend mit vollen
50 fps.

## Automatischer Missionstest (13.12.2026)

Bisher hieß es, die erste Mission scheitere ohne Eingabe nicht. Das stimmte nur für die ersten Minuten:
Ohne Eingabe steht das Auto, der Kunde stirbt (das Ziel wechselt auf „Your client's dead. Get to Hunt's
Point.“), und die Polizei schießt das Auto zusammen. Nach gut 3 Minuten ist die Lebensanzeige leer, die
Mission scheitert, und das Spiel bietet „Restart“ und „Profiles“ an.

Daraus entstand ein deterministischer Test im Driver-Repository (`scripts/missionen-test.sh`): 31 000
Bilder ohne Fenster, etwa 7 Minuten.

| Bild | Inhalt |
|---|---|
| 0–5 700 | Logos, Sprache, Memory-Card-Hinweise, ohne Profil weiter |
| bis 7 000 | Zwischensequenz: Times Square, Verfolgung, Taxi-Unfall |
| 7 000 | Mission „Lose the cops. Drop the punk in Harlem.“ mit HUD |
| um 15 500 | Mission gescheitert, Auswahl „Restart“ / „Profiles“ |
| 18 000 | „Restart“: Zwischensequenz und Mission ein zweites Mal |
| um 28 000 | zweites Scheitern |

Der Test prüft: Ende bei Bild 31 000, keine nicht übersetzten Code-Einsprünge (`--misses` bleibt leer),
keine Warnungen, 62 Bilder. Mit einem Referenz-Ordner vergleicht er jedes Bild. Zwei Läufe ergaben
dieselben 182 851 100 944 Zyklen und dieselben Bilder. Von Hand geprüft wurden zusätzlich die Auswahl
„Restart“/„Profiles“ auf dem Fehlschlag-Bildschirm und, mit dem eigenen Spielstand, die Werkstatt mit der
Pager-Meldung für den nächsten Job.

Weiterhin **nicht automatisch prüfbar**: eine Mission erfolgreich abschließen und die Missionen danach.
Dafür muss man gezielt durch die Stadt fahren; das bleibt dem Spieltest.

## Schnellspeichern und -laden (13.12.2026)

Speicherstände gab es bisher nur über die Kommandozeile (`--save-state`, `--load-state`). Jetzt hat ein
aus dem Hauptmenü gestartetes Spiel einen Schnellplatz und fünf weitere Plätze:

- **F5** speichert auf den Schnellplatz, **F8** lädt ihn, mitten im Spiel. Eine Meldung oben sagt, wie es
  ausging.
- Im Pausenmenü (F2) gibt es den Abschnitt **Save states** mit den Listen „Save“ und „Load“. Jeder Platz
  zeigt, wann er gespeichert wurde. Überschreiben und Laden brauchen einen zweiten Druck.
- Die Dateien liegen neben den Memory Cards im Ordner `states` (bei 2× etwa 60 MB pro Platz). Sie
  enthalten nicht die Memory Card: Ein Spielstand auf der Karte bleibt, auch wenn man einen älteren
  Speicherstand lädt.

Absicherungen in der Laufzeit:
- Gespeichert wird über eine temporäre Datei; ein Absturz beim Schreiben lässt den alten Stand stehen.
- Vor dem Laden behält die Laufzeit den laufenden Zustand im Speicher. Ist die Datei beschädigt oder aus
  einer anderen Version, läuft das Spiel unverändert weiter, statt anzuhalten.
- Bei offenem Pausenmenü wird sofort gespeichert bzw. geladen, ohne dass das Spiel dazwischen weiterläuft.

Geprüft (2×, mit Kopie des eigenen Spielstands in einem portablen Ordner):

| Fall | Ergebnis |
|---|---|
| F5 bei Bild 2005, F8 bei Bild 2745 | zurück auf Bild 2005, Spiel läuft weiter |
| Speichern auf Platz 1 über das Menü | Datei geschrieben, während das Spiel pausiert war |
| Laden von Platz 1 über das Menü (zweimal Enter) | zurück auf den gespeicherten Stand |
| absichtlich abgeschnittene Datei mit F8 laden | Meldung „Cannot load the state“, Spiel läuft unverändert weiter |
| Fahrszene (1×-Zustand) bei 2× laden, dort F5 und F8 | Fahrszene richtig dargestellt, zurück auf den neuen Stand |

Für solche Tests gibt es in Builds mit `PS2_TEST_HOOKS` die Variable `PS2_KEY_TEST`, die Tasten
zeitgesteuert einspeist (siehe `ui/README.md`).

## Cheats (13.12.2026)

Das Pausenmenü hat eine Seite **Cheats**: ein Schalter pro Cheat, der sofort wirkt. Cheats sind
PCSX2-Patchdateien in einem Ordner `cheats` neben dem Programm (die der Portierung) und im
Spielerordner. Die Laufzeit führt sie als schaltbare Patch-Gruppen, die jedes Bild geschrieben werden,
solange sie an sind. Neu unterstützt sind die PCSX2-Bedingungscodes `extended` D und E („gleich“,
„ungleich“), damit ein Cheat nur schreibt, wenn die Lage im Speicher stimmt.

Erster Cheat (im Driver-Repository): **Infinite health**. Gefunden durch Vergleich von RAM-Abzügen bei
den Gesundheitswerten 100, 90 und 62:

| Adresse | Inhalt | Wirkung beim Überschreiben |
|---|---|---|
| `0x004594D8` | Anzeigewert des HUD (100,0 / 90,0 / 62,0) | keine, die Mission scheitert trotzdem |
| `0x01ED6E00` | Gesundheit im Spielerobjekt (1,0 / 0,903 / 0,629) | Gesundheit bleibt bei 100, die Mission scheitert nicht mehr |

Das Spielerobjekt liegt auf dem Heap. In allen vorhandenen Zuständen der ersten Mission, auch nach
„Restart“, lag es an derselben Stelle, und der Zeiger bei `0x0043DFF0` zeigte auf `0x01ED6750`. Der Cheat
schreibt deshalb nur, wenn dieser Zeiger stimmt. In späteren Missionen kann das Objekt woanders liegen,
dann wirkt der Cheat nicht, schreibt aber auch nichts Falsches. Geprüft im Fenster: Cheat im Pausenmenü
eingeschaltet, nach 220 s Gesundheit 100. Ohne Cheat scheitert die Mission nach etwa 160 s.

## Steam Deck: Dateiauswahl und Menü per Controller (14.12.2026)

Der erste Test auf dem Steam Deck lief auf Anhieb. Zwei Dinge fehlten aber für die Bedienung ohne
Tastatur:

- **Dateiauswahl:** Im Spielmodus des Decks gibt es den Dateiauswahl-Dienst des Desktop-Portals
  nicht („No such interface org.freedesktop.portal.FileChooser“). „Choose disc image...“ öffnet
  deshalb jetzt ein eigenes Auswahlfenster, wenn der Systemdialog fehlt oder einmal gescheitert ist.
  Das Fenster zeigt Ordner und `.iso`-Dateien und lässt sich mit Tastatur, Maus oder Controller
  bedienen. Unter „Places“ stehen der Home-Ordner, Wechseldatenträger (SD-Karte unter `/run/media`)
  und das ganze System. Mit `PS2_NO_FILE_DIALOG=1` lässt es sich auch unter Windows erzwingen. Der
  Test unter Windows mit simulierten Tasten zeigte: Ordner öffnen, zurückgehen, das Abbild wählen
  (es wird geprüft und gespeichert) und Abbrechen mit Esc funktionieren.
- **In-Game-Menü:** Select gedrückt halten und Start drücken öffnet oder schließt das Menü (wie F2).

## Dunklere Bildränder (14.12.2026)

Im Spieltest fielen links und rechts dunklere Bereiche auf, unter Linux und unter Windows. Geprüft
wurde eine Szene aus dem Spielstand des Tests:

- Software- und GPU-Renderer liefern dasselbe Bild. Die Helligkeit von linkem Rand, Mitte und
  rechtem Rand stimmt auf 0,2 Stufen überein.
- Es gibt keine harte senkrechte Kante an den Grenzen der 32 Pixel breiten Streifen, mit denen das
  Spiel seine Nachbearbeitung zeichnet. Keine Spalte springt in mehr als etwa 45 % der Zeilen in
  dieselbe Richtung; das sind Kanten im Bildinhalt.
- Der Tiefen-Dunst des Spiels hellt nur ferne Objekte auf, nahe Häuser am Rand bleiben dunkler.

Die dunkleren Seiten sind damit sehr wahrscheinlich das Aussehen des Spiels selbst (Dunst und Licht in
der Bildmitte) und kein Fehler der Darstellung. Ein Vergleich mit einer echten PS2 oder PCSX2 steht
noch aus.

## Steam Deck: Leistung (14.12.2026)

Auf dem Deck lief das Spiel mit 39 fps (Standard-Takt) bzw. 42 fps (GPU fest auf 1600 MHz), also
spürbar verlangsamt (79 bzw. 85 % der echten Geschwindigkeit) und mit Tonaussetzern. 50 Hz allein
änderte nichts. Die Messdaten (`PS2_DIAG`, Mittel pro Bild) zeigen, wo die Zeit bleibt:

| | Standard | 1600 MHz |
|---|---|---|
| Emulation rechnet | 17,8 ms | 17,3 ms |
| Emulation wartet auf die Bildausgabe | 7,7 ms | 6,4 ms |
| Render-Thread gesamt | 25,3 ms | 23,5 ms |
| davon Warten auf ein freies Bild der GPU | 12,2 ms | 10,0 ms |

Der Render-Thread ist der Engpass. Etwa die Hälfte seiner Zeit wartet er darauf, dass die GPU ein
Bild freigibt. Das GPU-Profil zählt aber nur 2–5 ms echte Rechenzeit pro Bild. Die übrige GPU-Zeit
geht in den Übergängen zwischen den rund 900 kleinen Aufträgen pro Bild verloren: Jeder Auftrag
liest und schreibt denselben Speicher, die GPU muss davor jedes Mal leerlaufen.

Erster Schritt: weniger Stapel. Ein Stapel endete bisher, wenn eine Farbtabelle aus einem Bereich
geladen wurde, in den er zeichnet. Dieser Bereich wurde immer ab dem Anfang des Puffers gerechnet.
Driver legt seine Farbtabellen oben in einen Puffer, in den es weiter unten zeichnet, und beendete
dadurch rund 80 Stapel pro Bild ohne Grund. Jetzt zählen nur die Seitenzeilen, die der Stapel
tatsächlich berührt. In der Stadt-Szene aus dem Spieltest sinken die GPU-Aufträge pro Bild von etwa
900 auf 746 (−17 %); die Bilder von WWR und Driver bleiben bitgleich.

Die übrigen Stapelenden pro Bild sind echte Abhängigkeiten:
- etwa 105 Wechsel des Zielpuffers;
- 78 Mal liest die Nachbearbeitung, was sie im selben Stapel gezeichnet hat (Streifen mit einem
  Texel Rand);
- etwa 55 Uploads in einen Texturbereich, den der Stapel noch liest.

Die CPU-Arbeit des Render-Threads liegt auf dem PC bei etwa 9 ms pro Bild: Zeichenbefehle umsetzen
2 ms, Stapel abschließen 1,2 ms, Abschicken 1,7 ms (davon 1,3 ms in WebGPU), der Rest im Auswerten
der GS-Daten.

Auf dem Deck brachte der erste Schritt keine messbare Verbesserung: Die Aufträge pro Bild sanken
um 24–31 %, die Bildrate blieb bei 39,5 fps (mit `PS2_DECODE=0` bei 40,3 fps). Die Leerläufe der
GPU sind also nicht der Engpass. Laut Zeitstempeln ist die GPU auf dem Deck nur zu etwa 5 % mit
unseren Rechenaufträgen beschäftigt.

Zweiter Schritt: mehr Bilder in der Swapchain. Der Render-Thread wartete pro Bild 12–13 ms darauf,
dass ihm die Bildausgabe ein freies Bild gibt. wgpu wartet dabei auf der CPU, bis Gamescope eines
der drei Bilder zurückgibt, und Gamescope behält sie lange genug, dass dieses Warten zur reinen
Rechenzeit hinzukommt (≈ 12,6 + 12 ms ≈ 40 fps). Ein eigener Ausgabe-Thread hilft hier nicht:
wgpu hält während des Wartens eine Sperre, an der jedes Abschicken von GPU-Arbeit aus einem
anderen Thread ebenfalls warten müsste. Stattdessen erlaubt die Bildausgabe jetzt drei statt zwei
Bilder in Arbeit, also vier Swapchain-Bilder statt drei. `PS2_FRAME_LATENCY=1…4` stellt das für
Messungen ein; das Log nennt den Wert (`[gpu] up to 3 frames in flight`). Ergebnis auf dem Deck
(Standardtakt): 50 fps, niedrigster Wert 48 fps. Das ist die volle PAL-Bildrate, vorher waren es
39,5 fps.

Ton: In zwei Deck-Läufen fehlte der Ton, obwohl die Diagnosedaten dieselben Werte zeigen wie in
den Läufen mit Ton zuvor (960 Samples pro Bild erzeugt und an das Gerät übergeben). Das Log nennt
jetzt den Tontreiber, das Gerät und das Format (`[window] audio: driver …`), damit sich so ein
Fall künftig einordnen lässt.

## Lichteffekte abschwächen (15.12.2026)

Über dem Bild liegt eine Lichtschicht des Spiels. Der Mitschnitt aller GS-Zeichenbefehle eines Bildes
(`PS2_CAPTURE`) zeigt ihren Aufbau:
- Das Spiel zeichnet Lichtschächte (über 2000 additive Dreiecke) und helle Bildteile in einen
  Hilfspuffer bei 0x1400, zeichnet ihn dort weich und addiert ihn mit einem Sprite auf das Bild
  (Puffer 0x50, gelesen als CT16S, Blend `(Cs − 0) · FIX + Cd`).
- Ein kleinerer Glow entsteht aus verkleinerten Kopien bei 0x3320 und wird ebenso addiert.
- Davon unabhängig ist der Tiefen-Dunst (Tiefenpuffer als T8H gelesen); er bleibt unverändert.

Im Grafikmenü schaltet „Light effects“ zwischen Original (Standard), Reduced und Off. Reduced
halbiert den FIX-Faktor dieser beiden Sprites, Off lässt sie weg. Die Regeln stehen als kleine
Datei im Driver-Repo (`effects/SLES-54027_D720770D.ini`); Code und Speicher des Spiels bleiben
unangetastet. In der Stadt-Szene sinkt die mittlere Helligkeit von 85,6 auf 76,5 (Reduced) bzw.
69,7 (Off). Im 12000-Bilder-Lauf mit Off bleibt die Spiellogik gleich (gleiche Zyklen); Intro und
Menüs sind bitgleich, nur Szenen mit Lichtschicht ändern sich.

## Weitere Cheats (15.12.2026)

Vier neue Cheats im Pausenmenü: **Indestructible car**, **Infinite ammo**, **Infinite money** und
**No wanted level**. **Infinite health** wirkt jetzt überall: In einem Spielstand des Nutzers lag
das Spielerobjekt bei `0x01ED7FB0` statt `0x01ED6750`, dort hätte der alte Cheat nichts getan.

Gefunden durch RAM-Vergleiche von Zuständen (vor und nach einem Unfall, Spielstand gegen Mission)
und durch Lesen des Spielcodes:

| Cheat | Speicher | Wie gefunden |
|---|---|---|
| Indestructible car, Infinite ammo | Schalter der eingebauten Spiel-Cheats ROLLBAR (1) und GUNBELT (2): ein Byte pro Cheat im Profil (`0x006E0F10` + `0xBAA` + Nummer), Bit 0 freigeschaltet, Bit 1 an | Die Code-Tabelle (ROLLBAR, GUNBELT, ZOOMZOOM, IRONMAN, KEYSTONE, TOOLEDUP, GUNRANGE, CARSHOW) führt zur Funktion, die die Bits setzt; der Zeiger aufs Profil liegt bei `0x00456444`. GUNBELT füllt laut Code das Magazin nach; ROLLBAR lässt das Auto beim gleichen Unfall heil (kein Qualm) |
| Infinite money | Ganzzahl im Profil bei `0x006E233C` | Wert 100 im Spielstand, 0 am Missionsanfang; geschrieben erscheint er im Pausenmenü |
| No wanted level | Float (0 bis 1) im ersten Eintrag des Fahndungs-Managers, Zeiger bei `0x0045626C`, Offsets `0x1C` und `0x20` | Die Werkstatt-Anzeige „felony“ ruft eine Funktion des Managers auf, die den Wert dort liest; im Spielstand 0,65, passend zum Bogen der Anzeige |
| Infinite health | Float im Spielerobjekt, Zeiger bei `0x0043DFF0`, Offset `0x6B0` | wie bisher, jetzt über den Zeiger |

Dafür kann die Cheat-Engine zwei neue Dinge:
- **Zeiger-Codes** (PCSX2 `extended` 6, eine Zeigerstufe). Sie lesen die Adresse jedes Bild neu und
  schreiben nichts, solange der Zeiger nicht in den Hauptspeicher zeigt. In Menüs und
  Zwischensequenzen sind beide Zeiger 0.
- **`restore=on`** für einen Abschnitt: Beim Ausschalten setzt er zurück, was er beim Einschalten
  vorfand. So geht ein eingeschalteter Spiel-Cheat mit dem Schalter wieder aus. Das Geld bleibt beim
  Ausschalten, wie man es erwartet.

Geprüft ohne Fenster über den Test-Hook `PS2_CHEATS` (Spielstand, Unfallfahrt über 640 Bilder):
- **Alle Cheats an:** Gesundheit 100 statt 30, Fahndung 0, Schalter 3, Geld 999 999, das Auto
  qualmt nicht.
- **Nach 150 Bildern aus:** Die Spiel-Schalter stehen wieder auf 0.
- **Polizeijagd der ersten Mission:** Eine laufende Verfolgung geht weiter, die Fahndungsanzeige
  bleibt leer. Der Cheat verhindert Fahndung, beendet aber keine Jagd, die eine Mission startet.

Regressionen: Driver 60/0 und WWR 55/0 mit gleichen Zyklen, ctest 8/10 (`app_config` mit Tests für
Zeiger-Codes und `restore=`), Linux 9/10 mit 7390676414 Zyklen, Linux-Driver 8847417699 Zyklen.

## Spielstände der US-Version und Nachprüfung der Cheats (16.12.2026)

Ein 100-%-Spielstand von der echten PS2 erschien im Spiel nicht. Die Karte selbst war in Ordnung (PCSX2-Abbild mit ECC, 8 650 752 Bytes). Der Spielstand stammt aber aus der US-Version und liegt im Ordner `BASLUS-21271SAVE`. Die PAL-Version listet nur Ordner, die mit `BESLES-54027` beginnen. Beide Versionen speichern mit gleichem Aufbau (Dateien `ProfileData`, `VEditData`, Kopfwort `0x13`, gleiche Größen), und der Inhalt nennt weder Namen noch Region.

Das Skript `scripts/memcard-us-nach-pal.py` im Driver-Repository benennt deshalb nur die Ordner und die gleichnamige Datei darin um. Beide Präfixe sind gleich lang, also ändert es nur den Namen im Verzeichniseintrag und rechnet die ECC dieser Seiten neu. Die ECC-Rechnung stimmt mit 7055 von 7056 beschriebenen Seiten der Originalkarte überein. Nur Seite 1 weicht ab, und zwar schon im Abbild der echten Karte; sie wird nicht angefasst.

Geprüft ohne Fenster: Unter „Load Profile“ stehen alle 23 umbenannten Stände. „SAVE“ lädt mit „Load Successful“, im Profil stehen danach 544 000 $ und die freigeschalteten Spiel-Cheats. Im Spiel geht es in der 2006er-Hälfte zu Fuß weiter.

Damit ließen sich die zwei offenen Cheat-Punkte prüfen:
- **Infinite ammo:** Dauerfeuer mit R1 über 1250 Bilder. Ohne Cheat sinkt der Vorrat bei jedem Nachladen (0500, 0400, 0300, 0200), mit Cheat bleibt er auf 9999. Das Magazin leert sich in beiden Fällen und wird nachgeladen; so verhält sich der Spiel-Cheat GUNBELT selbst.
- **Infinite money in der 2006er-Hälfte:** Das Pausenmenü zeigt 544 000 $ ohne und 999 999 $ mit Cheat. Die Adresse im Profil gilt also in beiden Hälften.

## Offene Punkte

- Eine Mission erfolgreich abschließen, die Missionen danach und die Zwischensequenzen zwischen ihnen sind nicht geprüft; das geht nur im Spieltest. Scheitern und Neustart der ersten Fahrmission prüft der Missionstest (siehe oben).
- 3× erreicht auf der RTX 2060 SUPER im Schnitt 49,3 fps, an dichten Stellen der Stadt 37–42 fps (siehe „Dreifache Auflösung“). Der größte Posten ist das Rastern selbst, vor allem das Abtasten der Texturen (etwa 8 ms von 19 ms). Für weitere Schritte wäre ein GPU-Profiler (z. B. Nsight Graphics) nötig, um Registerdruck und Auslastung der Shader zu sehen.
