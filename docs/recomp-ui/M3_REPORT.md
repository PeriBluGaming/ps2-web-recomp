# recomp-ui-Integration – Ergebnisbericht M3

Stand: 2026-12-11 · Branch `feature/recomp-ui-integration` · Referenzspiel: Wild Wild Racing (USA)

Meilenstein M3: ein natives Hauptmenü vor dem Start der Simulation, der Start direkt vom Disc-Image, eine versionierte Konfiguration pro Spiel und die automatische Rückkehr aus dem Spiel ins Hauptmenü. Grundlage sind der Plan `M3_PLAN.md` und die Entscheidungen E1–E16. Dieser Bericht beschreibt Umsetzung, Entscheidungen, Tests, Performance, Einschränkungen und offene Fragen. Spätere Meilensteine wurden nicht begonnen.

---

## 1. Ergebnis in Kürze

- **Hauptmenü ohne laufende Simulation.** In UI-Builds öffnet `ps2run` ohne Argumente (oder mit `--menu`) das Hauptmenü: Play, Settings, Mods, About und Exit. Settings und Mods sind gekennzeichnete Platzhalter. Bis zum Spielstart läuft keine Emulation: kein EE, kein IOP, kein VU-Thread, kein Audio-Stream.
- **Dasselbe Fenster, dasselbe Device.** Play startet das Spiel im Fenster des Menüs, auf demselben wgpu-Adapter, Device und derselben Surface. Pro Prozess erscheint genau eine Geräteinitialisierung im Log.
- **Start direkt vom Disc-Image**, ohne separate ELF-Datei. Jedes gewählte Image wird vorher geprüft: ISO-Format, Vollständigkeit, `SYSTEM.CNF`, Startprogramm, Seriennummer und SHA-256 gegen das eingebettete Build-Manifest. Spiel, Region und Revision werden unterschieden. Jeder Fehlerfall hat eine eigene, verständliche Meldung, und ein ungültiges Image ersetzt nie ein gültiges.
- **Auswahl des Images** über den nativen Dateidialog (Native File Dialog Extended), per Drag-and-drop oder per Pfadeingabe. Abbrechen ändert nichts.
- **Konfiguration pro Spiel** als versioniertes JSON, atomar geschrieben, robust gegen fehlende, defekte, fremde und neuere Dateien. Unbekannte Schlüssel bleiben erhalten. Jedes Spiel hat eigene Memory Cards. Der portable Modus (`portable.txt` neben der Exe) legt alles in `userdata/` neben dem Programm ab.
- **Rückkehr ins Hauptmenü per automatischem Neustart.** Am sicheren Haltepunkt wird zuerst die Memory Card atomar geschrieben, dann die Konfiguration. Danach werden alle Ressourcen freigegeben, und das Programm startet sich selbst neu. Schlägt das Speichern fehl, bleibt das Spiel pausiert und das Menü sagt warum. Schlägt der Neustart fehl, erscheint eine Meldung; Karte und Einstellungen sind dann bereits gesichert.
- **Getestet** mit 20 + 3 + 2 × 2 Rückkehr-Zyklen ohne verbleibende Prozesse, auf Vulkan und DirectX 12 mit GPU-Validierung (0 Fehler). Dazu zehn Image-Fehlerfälle, sechs Konfigurations- und Ablagefälle, ein simulierter Neustartfehler und vier neue synthetische Testprogramme (Disc-Prüfung, Dateizugriff, Memory Card, Konfiguration). Der Kommandozeilenstart ist unverändert: 36 883 600 033 Zyklen nach 7 500 Frames, wie vor M3.
- **Keine Wild-Wild-Racing-Sonderlösungen.** Titel, Kennung, Programme, Theme und Branding kommen aus dem Build-Manifest, das `scripts/port.py` für jeden Port erzeugt.
- **P1 und P2 aus M2** (Audio-Unterläufe, sporadische Einbrüche) sind unverändert offen und nicht Teil von M3.
- **M3 ist gesichert** in sechs lokalen Commits (Abschnitt 2), ohne Push.

---

## 2. Sicherung von M3

### 2.1 Commits

| Commit | Inhalt |
|---|---|
| `c08c8bf` | Runtime: UTF-8-Dateizugriff, Disc-Image-Prüfung, SHA-256, atomares Speichern der Memory Card, Absicherung des Laufwerks; Tests `disc_check`, `files`, `memcard` |
| `7cb9c00` | Native File Dialog Extended und nlohmann/json als Submodules mit festem Commit |
| `c0d0711` | Hauptmenü, Lebenszyklus im Host, Konfiguration, Ablage, Neustart, `PS2_TEST_HOOKS`, Windows-Anwendungsmanifest; Test `app_config` |
| `643abcf` | `scripts/manifest.py` und Aufruf aus `port.py` |
| `8f3793b` | Dokumentation: `ui/README.md`, Nachtrag zur Nummerierung im Machbarkeitsbericht |
| (dieser Bericht) | `docs/recomp-ui/M3_REPORT.md` |

Gebaut und getestet wurde der Endstand. Die Commits sind so geschnitten, dass jeder für sich bauen sollte; einzeln kompiliert wurden die Zwischenstände nicht.

### 2.2 Prüfungen

- Pre-Push-Guard `--audit 25712de..HEAD`: 16 Commits, 88 Blobs, keine Befunde. Der Guard ist unverändert.
- Alle geänderten und neuen Dateien sind im Repository mit LF gespeichert.
- Keine privaten Pfade, E-Mail-Adressen oder Namen in Code und neuen Dokumenten. Erwähnungen von Wild Wild Racing gibt es nur im bereits früher committeten Text des Machbarkeitsberichts (Namen, keine Daten).
- Keine Disc-Images, ELF-Dateien, Memory Cards, Screenshots, Build-Artefakte oder generierten Spielinhalte. Das Build-Manifest liegt im nicht versionierten `generated/`-Ordner.
- Autor aller Commits: die PeriBluGaming-Identität. `feature/native-windows-support` steht unverändert auf `25712de`. Kein Push, kein Pull Request.

---

## 3. Entscheidungen und ihre Umsetzung

| Nr. | Entscheidung | Umsetzung |
|---|---|---|
| E1 | Fortlaufende Nummerierung, Hauptmenü = M3 | Zuordnungstabelle als Nachtrag am Anfang von `FEASIBILITY_REPORT.md`; der Text des Berichts ist unverändert |
| E2 | Rückkehr per automatischem Prozessneustart | Abschnitt 4.4 |
| E3 | Zweite Instanz der recomp-ui-Menükomponenten | `ui/src/recomp_adapter.cpp` verwaltet zwei Menü-Instanzen (Hauptmenü, In-Game-Menü); die Teilkopie von recomp-ui ist unverändert |
| E4 | JSON-Konfiguration pro Spiel | Abschnitt 6 |
| E5 | Nativer Dateidialog schon in M3 | Native File Dialog Extended v1.4.1 (zlib), Abschnitt 7.3. Drag-and-drop und Pfadeingabe bleiben |
| E6 | Start direkt vom Disc-Image mit Prüfung | Abschnitt 5 |
| E7 | Menü ohne Argumente, dazu `--menu` und `--no-menu` | `host/main.cpp`. Jeder andere Aufruf startet wie bisher über die Kommandozeile. Builds ohne `PS2_UI` zeigen weiterhin die Usage-Meldung |
| E8 | Settings und Mods als sichtbare Platzhalter | je ein Eintrag mit dem Wert „Later milestone“ und einer Beschreibung |
| E9 | Escape auf oberster Ebene → Beenden-Bestätigung | Esc öffnet das Menü wieder und zeigt drei Sekunden lang „Press Esc again to quit“; erst ein zweites Esc beendet. „Quit“ im Abschnitt Exit fragt ebenfalls nach („Press again to quit“) |
| E10 | Build-Manifest als JSON, beim Bauen eingebettet | `scripts/manifest.py`, von `port.py` aufgerufen; CMake bettet es als Zeichenkette ein (Abschnitt 8) |
| E11 | F1-Testpanel nur mit `PS2_UI_DEBUG=1` | `ps2ui::Options::debug_panel` |
| E12 | Testschalter hinter Build-Option | CMake-Option `PS2_TEST_HOOKS`: in Release und MinSizeRel standardmäßig aus, sonst an. Ein Release-Build enthält keinen der Schalter (im Binary geprüft, Abschnitt 10.1) |
| E13 | nlohmann/json als Submodule | v3.12.0 (MIT), geparst ohne Ausnahmen |
| E14 | Portabler Modus mit `portable.txt` und `userdata/` | `host/app/paths.cpp`; maßgeblich ist der echte Ort der Exe, nicht das Arbeitsverzeichnis |
| E15 | Keine automatische Übernahme bestehender Memory Cards | dokumentiert in `ui/README.md` (Karte bei geschlossenem Programm als `slot1.ps2` in den Kartenordner kopieren) |
| E16 | Prüfung beim Kommandozeilenstart nur als Warnung | `[disc] warning: …` im Log, der Start läuft trotzdem |

---

## 4. Architektur

### 4.1 Lebenszyklus

```
ps2run (UI-Build, keine Argumente oder --menu)
  └─ register_generated_code
  └─ app::run_main_menu()
       ├─ Manifest lesen (eingebettet) ─ Ablage finden ─ Konfiguration laden
       ├─ open_window + start_window   → Fenster, wgpu-Device, Surface, UI (einmal pro Prozess)
       ├─ Menüschleife: menu_frame()   → Ereignisse, UI zeichnen, bis zu 60 Hz, keine Emulation
       │     Play / Disc wählen / Pfad / Drop / Quit
       └─ Play: Programm aus dem Image laden → boot() → run_game() im selben Fenster
             └─ In-Game-Menü „Return to launcher“
                   → Pause am sicheren Haltepunkt → Memory Card schreiben → halt
                   → Threads beenden → UI abbauen → Konfiguration speichern → SDL_Quit
                   → relaunch("--menu") → Prozess endet
```

Der bisherige Direktstart (`ps2run <elf> …`) nimmt unverändert den Weg über `run_window`. Dieses ist nun aus `start_window` und `run_game` zusammengesetzt, so dass Menü und Direktstart dieselbe Initialisierung benutzen.

### 4.2 Komponenten

| Pfad | Aufgabe |
|---|---|
| `runtime/include/ps2/files.hpp`, `runtime/src/files.cpp` | Dateien über UTF-8-Pfade auf allen Plattformen (`_wfopen`, `\\?\` für lange Pfade), atomares Schreiben (temporäre Datei, auf die Platte geschrieben, dann ersetzt) |
| `runtime/include/ps2/sha256.hpp`, `runtime/src/sha256.cpp` | SHA-256 nach FIPS 180-4, eigene Implementierung |
| `runtime/include/ps2/disc_check.hpp`, `runtime/src/disc_check.cpp` | eigenständige, begrenzte Prüfung eines Disc-Images; lässt das emulierte Laufwerk unberührt |
| `runtime/src/iop/sio2.cpp` | Memory Card atomar schreiben; `save_cards()` schreibt sofort (für Rückkehr und Beenden) |
| `runtime/src/disc.cpp` | Laufwerk öffnet über `files::open`; Grenzen beim Lesen des Verzeichnisbaums |
| `host/app/manifest.*` | eingebettetes Build-Manifest lesen; ohne Manifest die registrierten Programmnamen |
| `host/app/paths.*` | Ort der Exe, Benutzerordner je Plattform, portabler Modus, Schreibprobe |
| `host/app/config.*` | Konfiguration laden und speichern |
| `host/app/relaunch.*` | Neustart des eigenen Programms |
| `host/app/app.*` | Hauptmenü-Ablauf: Image wählen, prüfen, starten, speichern, Rückkehr-Hooks |
| `host/window.*` | Fenster und Spiel getrennt startbar, Menüschleife, Drag-and-drop, Rückkehr- und Beenden-Ablauf |
| `ui/src/ps2ui.cpp`, `ui/include/ps2ui/ps2ui.hpp` | Hauptmenü, In-Game-Menü, Pfadeingabe, Hinweise, Aktionen an den Host |
| `ui/src/recomp_adapter.*` | zwei recomp-ui-Menüinstanzen (E3) |
| `ui/src/file_dialog.cpp` | nativer Dateidialog |
| `scripts/manifest.py`, `scripts/port.py` | Build-Manifest erzeugen |
| `host/ps2run.manifest` | Windows-Anwendungsmanifest: UTF-8 als Prozess-Codepage, lange Pfade |

Die Runtime kennt das Menü nicht. Neu sind dort nur allgemein nutzbare Funktionen: `load_elf_data()` (ELF aus dem Speicher), `save_memory_cards()` und `translated_programs()`.

### 4.3 Spielstart im selben Fenster

`start_window()` legt Fenster, wgpu-Instanz, Adapter, Device, Surface und UI genau einmal an. Die Menüschleife präsentiert über denselben Weg wie die Pause aus M2 (`present_paused_frame`, ohne vorheriges Spielbild nur Löschfarbe und Overlay). Play blendet das Menü aus und ruft `run_game()` auf. Das Spiel übernimmt Fenster und Device ohne erneute Initialisierung. In allen Läufen erscheint pro Prozess genau eine Zeile `[gpu] backend …`, auch über den Spielstart hinweg.

Das Spiel bootet aus den Bytes, die die Disc-Prüfung bereits gelesen und geprüft hat. Es wird also genau das Programm gestartet, dessen SHA-256 verglichen wurde. Die Argumente entsprechen `SYSTEM.CNF` (`cdrom0:\…;1`), wie bei einer echten Konsole. Fehlender Code läuft im Menüpfad im Interpreter, wie im Browser-Build. Der Lernmodus der Kommandozeile bleibt aus, und neben dem Image wird nichts geschrieben.

### 4.4 Rückkehr ins Hauptmenü (E2)

1. „Return to launcher“ im In-Game-Menü fordert die Pause an (`pause_test`/`pause_menu`).
2. Sobald die Emulation am sicheren Haltepunkt steht, wird die Memory Card geschrieben (`save_memory_cards`).
   - Fehler: Das Spiel bleibt pausiert. Ein Hinweis nennt den Grund („Memory card not saved“), und der Eintrag „Return without saving“ wird freigeschaltet (mit Bestätigung).
3. `halt("return to main menu")`, die Emulations- und VU-Threads enden (`join`).
4. Ein letzter Sicherungsversuch der Karte, Abbau der UI, Speichern der Konfiguration (Fenstergröße, Vollbild, Image).
5. `SDL_Quit` gibt Fenster, Audio und Device frei.
6. `relaunch({"--menu"})`:
   - Windows: `CreateProcessW` mit einer expliziten Handle-Liste (nur stdin, stdout, stderr), danach endet der alte Prozess. Kurz überlappen sich beide Prozesse, bis der alte beendet ist.
   - Linux und macOS: Alle Dateideskriptoren außer 0–2 werden als `FD_CLOEXEC` markiert, dann `execv`. Es ist derselbe Prozess, also gibt es keine Überlappung.
7. Neustartfehler: Meldungsfenster „Cannot return to the main menu“ mit Grund. Karte und Konfiguration sind dann bereits gespeichert, und der Prozess endet sauber.

„Quit game“ im In-Game-Menü und das Schließen des Fensters speichern auf dieselbe Weise, nur ohne Neustart.

---

## 5. Disc-Image-Prüfung (E6)

`ps2::disc_check::inspect()` öffnet das Image mit einem eigenen Datei-Handle. Jede aus dem Image gelesene Länge und Position wird gegen die Dateigröße geprüft, bevor gelesen wird. Obergrenzen: Verzeichnis 1 MiB, `SYSTEM.CNF` 64 KiB, Programm 32 MiB, Verzeichnistiefe 16. Ein beschädigtes oder manipuliertes Image führt deshalb immer zu einem Ergebnis, nie zu einem Absturz oder einer Endlosschleife.

| Ergebnis | Bedeutung | Meldung (gekürzt) |
|---|---|---|
| `ok` | passendes Programm, gleicher SHA-256 | „Disc image verified: SLUS-20108 (NTSC-U/C).“ |
| `not_found` | keine Datei | „… was not found. It may have been moved, renamed or deleted.“ |
| `unreadable` | Ordner, keine Rechte, Lesefehler | „… cannot be read: <Grund>.“ |
| `not_iso` | kein ISO-9660-Volume | „This file is not a PS2 DVD image (ISO) …“ |
| `raw_sectors` | BIN/IMG mit 2352-Byte-Sektoren | „… Only ISO images with 2048-byte sectors are supported.“ |
| `incomplete` | kürzer als das Volume angibt | „… incomplete (x of y). It may be damaged or still being copied.“ |
| `damaged` | Struktur zeigt aus dem Image heraus | „The disc image is damaged: <Stelle>.“ |
| `no_system_cnf` | keine `SYSTEM.CNF` | „… not a PS2 game disc.“ |
| `no_boot2` | kein `BOOT2` (z. B. PS1-Disc) | „… names no PS2 program to start.“ |
| `program_missing` | Startprogramm fehlt | „The program the disc names (…) is missing …“ |
| `wrong_game` | anderes Programm (Spiel oder Region) | „This disc is SLES-50001 (PAL), but this build was made for SLUS-20108 (NTSC-U/C) …“ |
| `wrong_revision` | gleicher Name, andere Bytes | „… in a different revision than this build was made for …“ |

Die Regionen werden aus der Seriennummer abgeleitet (SLUS/SCUS: NTSC-U/C, SLES/SCES: PAL, SLPS/SLPM/SCPS: NTSC-J, SLKA: NTSC-K, SLAJ: NTSC Asien). Ohne Manifest (alte Builds) wird nur der Programmname verglichen; Revisionen sind dann nicht unterscheidbar, und das Log sagt das.

Ein Build, dessen Startprogramm nicht das der Disc ist (z. B. mit Patches oder einem Ersatz-Kern), wird im Manifest als `"boot": "external"` markiert. Das Menü bietet Play dann nicht an und verweist auf die Kommandozeile.

Das emulierte Laufwerk (`disc.cpp`) wurde zusätzlich abgesichert: Beim erneuten Öffnen wird die vorige Datei geschlossen, und der Verzeichnisbaum wird nur innerhalb der Image-Grenzen gelesen (Tiefe, Größe, Datensatzlängen).

---

## 6. Konfiguration und Ablage (E4, E14)

### 6.1 Format

```json
{
  "format_version": 1,
  "game_id": "SLUS-20108",
  "disc": { "path": "D:\\Games\\PS2\\game.iso" },
  "memcards": { "slot1": "slot1.ps2" },
  "window": { "width": 1280, "height": 720, "fullscreen": false }
}
```

| Fall | Verhalten |
|---|---|
| Datei fehlt (erster Start) | Vorgaben; keine Meldung; die Datei entsteht beim ersten Speichern |
| kein gültiges JSON, kein Objekt, größer als 4 MB | wird als `config.json.bad-<Zeit>` beiseitegelegt (nie überschrieben, bei gleicher Sekunde mit Zähler), Hinweis im Menü, Vorgaben |
| andere `game_id` | Vorgaben, Hinweis; die Datei wird nie überschrieben |
| neuere `format_version` | wird gelesen, soweit bekannt; nie überschrieben |
| einzelner Wert falsch (Typ, Bereich) | nur dieser Wert fällt auf die Vorgabe zurück; im Log benannt |
| unbekannte Schlüssel | bleiben beim Schreiben erhalten |
| nicht lesbar (z. B. Ordner statt Datei) | Vorgaben, Hinweis; nichts wird verändert |
| Schreiben | über `config.json.tmp`, auf die Platte geschrieben, dann ersetzt (Windows `MoveFileExW` mit `WRITE_THROUGH`, POSIX `rename` und `fsync` des Ordners) |

Nur geprüfte Images werden als `disc.path` gespeichert. Pfade werden als UTF-8 gespeichert; ungültiges UTF-8 wird ersetzt statt eine Ausnahme auszulösen. Es gibt keine fest codierten lokalen Pfade.

### 6.2 Ordner

| | Konfiguration | Memory Cards |
|---|---|---|
| Windows | `%APPDATA%\ps2-recomp\<id>\` | `…\<id>\memcards\` |
| Linux | `$XDG_CONFIG_HOME/ps2-recomp/<id>/` | `$XDG_DATA_HOME/ps2-recomp/<id>/memcards/` |
| macOS | `~/Library/Application Support/ps2-recomp/<id>/` | `…/<id>/memcards/` |
| portabel | `userdata/<id>/` neben der Exe | `userdata/<id>/memcards/` |

`<id>` ist die Spielkennung aus dem Manifest, auf sichere Zeichen reduziert. Der Ort der Exe wird über das System ermittelt (`GetModuleFileNameW`, `/proc/self/exe`, `_NSGetExecutablePath`), nie über das Arbeitsverzeichnis. Beide Ordner werden beim Start angelegt und mit einer Schreibprobe geprüft. Ohne Schreibrecht nennt das Menü den Grund und, im portablen Modus, den Hinweis auf den `userdata`-Ordner; Play bleibt dann gesperrt, damit kein Spielstand verloren geht.

---

## 7. Hauptmenü

### 7.1 Aufbau

| Abschnitt | Einträge |
|---|---|
| Play | „Start game“ (nur mit geprüftem Image, sonst mit Begründung gesperrt) · „Disc image“ (Status und Meldung der Prüfung) · „Choose disc image...“ · „Enter path...“ |
| Settings | Platzhalter „Later milestone“ |
| Mods | Platzhalter „Later milestone“ |
| About | Spiel, Spielkennung mit Region, Version (`git describe`), Speicherort (Benutzerordner oder portabel), Lizenzen |
| Exit | „Quit“ mit Bestätigung |

Das In-Game-Menü (F2) ist die zweite Instanz mit den Standardeinträgen aus M2, darunter „Return to launcher“ (mit Bestätigung) und „Quit game“. Dazu kommt „Return without saving“, das nur nach einem fehlgeschlagenen Speichern freigeschaltet wird. Die Menüsprache ist Englisch.

### 7.2 Eingaben

- Tastatur, Maus und Controller bedienen beide Menüs über die Abbildung aus M2.
- Solange das Hauptmenü, die Pfadeingabe oder ein Menü offen ist, sieht das Spiel keine Eingaben. Eine Taste, die das Menü genommen hat (z. B. Enter auf „Start game“), bleibt dem Spiel fern, bis sie losgelassen wird.
- Esc auf oberster Ebene: siehe E9. F11 schaltet überall den Vollbildmodus um.

### 7.3 Image wählen (E5)

- **Nativer Dialog:** Native File Dialog Extended, Filter „PS2 disc image (ISO)“ (`*.iso`), Startordner ist der des aktuellen Images, das Elternfenster ist das Spielfenster.
  - Windows: `IFileOpenDialog` über COM, ohne zusätzliche Bibliothek.
  - macOS: AppKit.
  - Linux: das XDG-Desktop-Portal über D-Bus (`libdbus-1`), nicht GTK. Das hält die Abhängigkeit klein und funktioniert unter GNOME, KDE und anderen Desktops mit Portal. Der Wayland-Teil von NFD, der nur das Elternfenster setzt und ein weiteres Submodule bräuchte, ist aus.
  - Der Dialog wird pro Aufruf initialisiert und wieder freigegeben. Abbrechen ändert die Auswahl nicht. Ist der Dialog nicht verfügbar, öffnet sich die Pfadeingabe mit einem Hinweis.
- **Drag-and-drop** einer Datei auf das Fenster.
- **Pfadeingabe:** ein eigenes ImGui-Fenster ohne Längengrenze (das Textfeld von recomp-ui fasst nur 128 Bytes). Anführungszeichen beim Einfügen werden entfernt. Enter übernimmt, Esc oder „Cancel“ schließt ohne Änderung.
- Alle drei Wege führen in dieselbe Prüfung. Unicode, Leerzeichen und Pfade über 260 Zeichen funktionieren: Unter Windows macht das Anwendungsmanifest UTF-8 zur Prozess-Codepage, und alle Dateizugriffe gehen über `ps2::files`.

---

## 8. Build-Manifest und Branding (E10)

`scripts/manifest.py <iso> <out> [--title] [--theme] [--program …] [--external-boot]` liest `SYSTEM.CNF` und das Startprogramm aus dem Image und schreibt:

```json
{
  "format_version": 1,
  "title": "…",
  "game_id": "SLUS-12345",
  "boot": "disc",
  "programs": [{ "program": "SLUS_123.45", "serial": "SLUS-12345", "sha256": "…", "role": "boot" }],
  "theme": "ps2",
  "branding": { "subtitle": "", "accent_color": "", "logo": "" }
}
```

`port.py` ruft es vor dem Übersetzen auf (neue Option `--title`). Ein von Hand ergänztes `branding` bleibt bei späteren Läufen erhalten. CMake bettet die Datei aus `PS2_MANIFEST` (Vorgabe `<PS2_GENERATED>/manifest.json`) als Zeichenkette in `ps2run` ein und baut neu, wenn sie sich ändert. Das Manifest liegt im (nicht versionierten) `generated/`-Ordner. Es enthält nur Kennungen und Prüfsummen, keine Spieldaten. Titel, Kennung und Theme lassen sich so ohne Codeänderung austauschen. Logos liefert ein Port selbst; das Menü zeigt in M3 Titel und Untertitel.

---

## 9. Build-Optionen und Abhängigkeiten

| Option | Vorgabe | Wirkung |
|---|---|---|
| `PS2_UI` | aus | UI und Hauptmenü (wie bisher optional) |
| `PS2_UI_NATIVE_DIALOG` | an | nativer Dateidialog; unter Linux nur mit `libdbus-1-dev`, sonst Warnung und Bau ohne Dialog |
| `PS2_TEST_HOOKS` | aus in Release/MinSizeRel, sonst an | `PS2_PAUSE_TEST`, `PS2_AUDIO_RECORD`, `PS2_UI_TRACE`, `PS2_MENU_TEST`, `PS2_MENU_TEST_CHOOSE` |
| `PS2_MANIFEST` | `<PS2_GENERATED>/manifest.json` | eingebettetes Build-Manifest |

| Abhängigkeit | Version | Lizenz | Einbindung | Größe |
|---|---|---|---|---|
| Native File Dialog Extended | v1.4.1 (`65b2f07`) | zlib | Submodule `third_party/nfd`, shallow | 1,5 MB |
| nlohmann/json | v3.12.0 (`55f9368`) | MIT | Submodule `third_party/json`, shallow; nur der Header wird benutzt | 28 MB Checkout |

Beide sind mit den Lizenzregeln vereinbar (keine nichtkommerziellen Lizenzen). Es gibt keine neue Grafik-API und keine OpenGL-Abhängigkeit. Builds ohne `PS2_UI` brauchen keine der beiden. Der Pre-Push-Guard prüft Submodule-Inhalte nicht (er sieht nur den Gitlink) und ist unverändert.

Unter Windows führt das Anwendungsmanifest der Linker zusammen (CMake übergibt `.manifest`-Quellen). Das eingebettete Manifest enthält `asInvoker`, `activeCodePage UTF-8` und `longPathAware`.

---

## 10. Tests

Testumgebung: Windows 11 Pro, AMD Ryzen 7 5800X, NVIDIA GeForce RTX 2060 SUPER (Treiber 610.88), Build Release mit `PS2_TEST_HOOKS=ON`; Linux: WSL Ubuntu 24.04, clang 18. Die automatisierten Menüläufe steuert `PS2_MENU_TEST` (Play nach einer Wartezeit, Rückkehr nach einer Spielzeit, n Zyklen, dann Quit). Ein Skript verfolgt alle `ps2run`-Prozesse alle 100 ms, bis keiner mehr läuft. Die Test-Images in Abschnitt 10.3 sind synthetisch und werden zur Laufzeit erzeugt. Für Unicode-Pfade wurde das echte Image per Hardlink in einen Ordner `Ä disc ü 測試 🎮` gelegt; das Original blieb unverändert. Logs liegen unter `logs/recomp-ui/m3/` und werden nicht committet.

### 10.1 Übersicht

| Test | Ergebnis |
|---|---|
| Erster Start ohne Konfiguration | ✅ Menü erscheint, Ordner und `config.json` werden angelegt, Play mit Begründung gesperrt |
| Start mit gültiger Konfiguration | ✅ Image aus der Konfiguration geprüft („Disc image verified“), Fenstergröße übernommen und beim Beenden wieder gespeichert |
| Defekte Konfiguration | ✅ als `config.json.bad-<Zeit>` beiseitegelegt, Hinweis, neue gültige Datei |
| Konfiguration eines anderen Spiels / neueres Format | ✅ gelesen bzw. ignoriert, Datei byte-genau unverändert |
| Fehlendes oder verschobenes Image | ✅ Meldung „was not found …“, Play gesperrt |
| Falsches Spiel und falsche Region | ✅ „This disc is SLES-50001 (PAL), but this build was made for SLUS-20108 (NTSC-U/C)“ |
| Falsche Revision | ✅ gleicher Programmname, anderer SHA-256 → eigene Meldung |
| Beschädigte Images | ✅ abgeschnitten, defekter Verzeichniseintrag, ohne `SYSTEM.CNF`, PS1-Disc, BIN, Zufallsdaten, Ordner statt Datei; je eigene Meldung, kein Absturz |
| Ungültiges Image bei gültiger Auswahl | ✅ in allen 10 Fällen bleibt das gültige Image ausgewählt und gespeichert |
| Pfade mit Leerzeichen und Unicode | ✅ Image, Konfiguration und Testordner mit Umlauten, CJK und Emoji; Pfade über 260 Zeichen in den Unit-Tests |
| Persistenz nach Neustart | ✅ Image und Fenstergröße über alle Neustarts erhalten |
| Standardmodus | ✅ `%APPDATA%\ps2-recomp\SLUS-20108` |
| Portabler Modus | ✅ `userdata\SLUS-20108` neben der Exe, auch bei fremdem Arbeitsverzeichnis |
| Portabler Ordner nicht beschreibbar | ✅ verständliche Meldung mit Hinweis auf den portablen Modus, Play gesperrt, kein Absturz |
| Mehrfacher Wechsel Menü ↔ Spiel | ✅ 20 Zyklen (Vulkan), 3 Zyklen mit Unicode-Pfad, je 2 Zyklen Vulkan und DX12 mit GPU-Validierung |
| Keine verwaisten Prozesse | ✅ nach jedem Lauf 0 `ps2run`-Prozesse; höchstens 2 gleichzeitig während der Übergabe unter Windows |
| Neustartfehler (Exe während des Spiels umbenannt) | ✅ Konfiguration gespeichert, Meldung mit Grund („cannot find the file specified“), Prozess endet, nichts bleibt zurück |
| Memory Card speichern und neu laden | ✅ synthetisch über das SIO2-Protokoll (Abschnitt 10.2); ⚠️ mit dem Spiel nicht geprüft, weil kein automatisierter Ablauf bis zu einem Spielstand existiert |
| Memory-Card-Speicherfehler | ✅ synthetisch: Grund wird gemeldet, Karte bleibt „dirty“, alte Datei bleibt erhalten, nächster Versuch gelingt; ⚠️ der Hinweis „Return without saving“ im laufenden Spiel ist nur im Code geprüft |
| Abbrechen des Dateidialogs | ⚠️ nur im Code geprüft (`cancelled` lässt die Auswahl unverändert), braucht eine Person |
| Vulkan | ✅ |
| DirectX 12 | ✅ |
| GPU-Validierung | ✅ 0 Meldungen (DX12 mit Debug-Layer, Vulkan mit wgpu-Validierung) |
| Ressourcen | ✅ wgpu-Objekte nach dem UI-Abbau wie davor (12 Buffer, 2 Bind Groups, 1 Layout, 1 Pipeline) in jedem Prozess |
| Windows-Build mit und ohne UI | ✅ 0 Warnungen |
| Linux-Build mit und ohne UI | ✅ WSL Ubuntu 24.04, clang 18: beide Builds ohne Warnungen; der UI-Build mit Dateidialog über das Portal (neue Abhängigkeit nur `libdbus-1`; `libwayland-egl` kam schon in M2 über SDL2). Kommandozeile headless, 1 500 Frames: M2-Binary, M3 ohne UI und M3 mit UI je 7 390 676 414 Zyklen |
| Kommandozeilenstart unverändert | ✅ 7 500 Frames: 36 883 600 033 Zyklen ohne UI und mit UI, wie M2 |
| Release-Build ohne Testschalter | ✅ Im UI-Build mit `PS2_TEST_HOOKS=OFF` kommt keiner der Namen `PS2_MENU_TEST`, `PS2_PAUSE_TEST`, `PS2_UI_TRACE`, `PS2_AUDIO_RECORD` im Binary vor |
| `ctest` Windows | 8 von 10: die vier neuen bestehen; `gt3_state` und `gt3_core` scheitern wie vor M3 |
| `ctest` Linux | ohne UI 8 von 9, mit UI 9 von 10: die neuen Tests bestehen; `gt3_state` scheitert wie vor M3 |

### 10.2 Neue synthetische Tests

| Test | Inhalt |
|---|---|
| `disc_check` | SHA-256-Testvektoren; `SYSTEM.CNF`-Varianten (Leerzeichen, Tabs, Kleinschreibung, PS1); Seriennummer und Region; gültiges Image; Programm in Unterordner; anderes Spiel, andere Revision, zwei Programme; ohne `SYSTEM.CNF`, ohne `BOOT2`, Programm fehlt; abgeschnitten; Wurzelverzeichnis außerhalb, defekter Datensatz, 4-GB-Verzeichnis, Programm über das Ende hinaus; kein ISO, BIN, leere Datei, fehlende Datei, Ordner; Pfad über 260 Zeichen; 400 zufällig beschädigte Images (238 davon mit unbeschädigter Struktur weiterhin gültig, kein Absturz) |
| `files` | Ordner mit Leerzeichen, Akzenten, CJK und Emoji; Schreiben, Lesen, Größengrenze, 3-MB-Datei, leere Datei; Ersetzen schlägt fehl → keine temporäre Datei, Ziel unverändert; Pfad über 260 Zeichen; `\\?\`-Präfix hin und zurück |
| `memcard` | Befehle über die SIO2-Register wie der IOP-Kartentreiber: unveränderte Karte schreibt nichts; Schreibbefehl macht die Karte „dirty“; Entprellung wartet 50 ruhige Frames; `save_cards` schreibt sofort; blockierte Zieldatei → Fehler mit Grund, Karte bleibt „dirty“, nach Freigabe alles gespeichert |
| `app_config` | erster Start; Speichern und Laden mit Unicode-Pfad; unbekannte Schlüssel bleiben; ungültige Werte einzeln ersetzt; vier Arten defekter Dateien und eine über 4 MB, keine Kopie überschreibt eine andere; fremdes Spiel; neueres Format; unlesbar; Manifest gültig, extern, defekt, unbekanntes Format, ohne Programme; Ordnernamen; portabler Modus und nicht beschreibbarer portabler Ordner |

### 10.3 Image-Fälle über das echte Programm

Jedes Image wurde zweimal über `PS2_MENU_TEST_CHOOSE` gewählt: einmal mit gültigem Image in der Konfiguration (es muss gewählt bleiben), einmal ohne (Play muss abgelehnt werden).

| Image | Meldung | gültiges bleibt | Start abgelehnt |
|---|---|---|---|
| defekter Verzeichniseintrag | „damaged: a broken folder record at sector 18“ | ✅ | ✅ |
| Zufallsdaten | „not a PS2 DVD image (ISO)“ | ✅ | ✅ |
| ohne `SYSTEM.CNF` | „not a PS2 game disc“ | ✅ | ✅ |
| anderes Spiel, PAL | „SLES-50001 (PAL), but this build was made for SLUS-20108 (NTSC-U/C)“ | ✅ | ✅ |
| andere Revision | „different revision“ | ✅ | ✅ |
| PS1-Disc | „names no PS2 program to start“ | ✅ | ✅ |
| BIN mit 2352-Byte-Sektoren | „raw CD image … Only ISO images“ | ✅ | ✅ |
| abgeschnitten | „incomplete … still being copied“ | ✅ | ✅ |
| nicht vorhanden | „was not found“ | ✅ | ✅ |
| Ordner | „cannot be read: this is a folder“ | ✅ | ✅ |

### 10.4 Ungetestet – bitte persönlich prüfen

| Prüfung | Warum ungetestet |
|---|---|
| Optik und Lesbarkeit des Hauptmenüs, Gefühl beim Übergang Menü → Spiel → Menü | braucht eine Person |
| Nativer Dateidialog: Öffnen, Filter, Abbrechen, Unicode-Ordner | modaler Systemdialog, nicht automatisierbar ohne Eingabe-Simulation |
| Echte Maus, Tastatur-Navigation (Esc-Doppeldruck, Bestätigungen), Pfadeingabe mit Einfügen | automatisiert nur über den Testschalter; die Eingabe-Abbildung ist aus M2 übernommen |
| Gamecontroller im Hauptmenü | kein Controller angeschlossen |
| Drag-and-drop einer Datei | nur im Code geprüft (gleicher Weg wie die anderen Auswahlarten) |
| Memory Card mit echtem Spielstand: speichern, zurück ins Menü, Spiel neu starten, Spielstand laden | kein automatisierter Ablauf bis zu einem Spielstand |
| „Return without saving“ nach einem Speicherfehler im laufenden Spiel | Fehler nur synthetisch erzeugt |
| Vollbild beim Neustart, HiDPI, mehrere Monitore | ein Monitor, 100 % |
| Linux mit Desktop: Menü im Fenster, Portal-Dialog, Neustart per `execv` | WSL ohne Desktop-Portal; gebaut und mit Unit-Tests geprüft |
| macOS, Web-Build | keine Hardware bzw. kein Emscripten; die Runtime-Änderungen sind portabel geschrieben, aber dort nicht kompiliert |
| Vulkan mit Khronos-Validierungsschichten | Vulkan SDK nicht installiert |

---

## 11. Performance

| Messung | Wert |
|---|---|
| CPU im Hauptmenü (Leerlauf) | 4,3 % eines Kerns (Ziel unter 5 %) |
| Arbeitsspeicher im Hauptmenü | 217 MB |
| Programmstart bis zum gezeichneten Menü und Beenden | 1,4–2,1 s (inkl. Disc-Prüfung mit SHA-256 des Startprogramms) |
| Spielfortschritt 30 s nach Start | Menüstart 1 766 und 1 708 Frames, Kommandozeilenstart 1 768 und 1 753 Frames (mit Boot) |
| Rückkehr-Zyklus | etwa 4 s zusätzlich zu Menü- und Spielzeit (20 Zyklen mit 1 s Menü und 5 s Spiel: 201 s): Threads beenden, Neustart, Geräteinitialisierung, Disc-Prüfung, Boot bis zum ersten Frame |
| Kommandozeile, headless | unverändert (Zykluszahl identisch, Abschnitt 10.1) |

Das Spiel läuft nach dem Menüstart genauso schnell wie nach dem Kommandozeilenstart. Die Unterschiede liegen im Rahmen der Schwankung zwischen Läufen.

---

## 12. Einschränkungen und offene Probleme

### 12.1 Bekannte offene Probleme aus M2 (unverändert, nicht Teil von M3)

| Nr. | Problem | Stand |
|---|---|---|
| P1 | Gelegentliche Audio-Unterläufe im Intro und in den Menüs, auch mit der Original-Exe | offen, wird separat untersucht |
| P2 | Sporadische Performance-Einbrüche unbekannter Ursache | offen, wird separat untersucht |

### 12.2 Einschränkungen von M3

1. **Nur ISO-Images mit 2048-Byte-Sektoren.** Das emulierte Laufwerk liest nichts anderes; BIN/IMG wird erkannt und mit Meldung abgewiesen. CHD und CSO werden nicht unterstützt.
2. **Neustart unter Windows mit kurzer Überlappung.** Der neue Prozess startet, bevor der alte endet. Beide teilen keine Ressourcen; Fenster, Audio und Device sind zu diesem Zeitpunkt freigegeben.
3. **Die Menü-Einstellungen wirken weiterhin nicht** (Lautstärke, Abdunklung). Einstellungen mit Wirkung gehören zu späteren Meilensteinen.
4. **Ports mit externem Startprogramm** (Patches, Ersatz-Kern) starten nur über die Kommandozeile.
5. **Ein Memory-Card-Slot.** Slot 2 und die Auswahl einer Karte im Menü folgen mit der vollständigen Konfigurationsverwaltung.
6. **Kommandozeile und Menü haben getrennte Memory Cards** (E15). Übernahme nur von Hand.
7. **Unter Linux braucht der Dateidialog ein Desktop-Portal** (`xdg-desktop-portal`). Fehlt es, meldet das Menü das und öffnet die Pfadeingabe.
8. **Ohne WebGPU** (kein Vulkan, DX12 oder Metal) gibt es kein Hauptmenü. Eine Meldung verweist auf die Kommandozeile.
9. **Ohne Manifest** (alte Builds) werden Images nur nach dem Programmnamen geprüft; Revisionen sind dann nicht unterscheidbar.

---

## 13. Während M3 gefundene und behobene Fehler

| Fehler | Behebung |
|---|---|
| Doppelte Manifest-Ressource beim Linken (CMake erzeugt selbst ein Manifest) | `.manifest` als Quelle an CMake übergeben, der Linker führt beide zusammen |
| Zwei defekte Konfigurationen in derselben Sekunde hätten die erste beiseitegelegte Kopie überschrieben | eindeutiger Name mit Zähler (im Test abgedeckt) |
| Größenangabe „0 MB of 0 MB“ bei kleinen abgeschnittenen Images | KB unter 1 MB, eine Nachkommastelle unter 10 MB |
| Hinweis auf eine fremde Konfiguration stand nur im Menü, nicht im Log | alle Hinweise auch im Log |
| Doppelter Punkt in der Meldung zum portablen Ordner | Satzzeichen am Ende der Systemmeldung entfernt |
| NFD-Wayland-Teil verlangt ein verschachteltes Submodule | Wayland-Teil aus; das Portal braucht ihn nicht |
| Laufwerk schloss beim erneuten Öffnen die vorige Datei nicht; Verzeichnisbaum ohne Grenzen gelesen | behoben in `disc.cpp` (Abschnitt 5) |

---

## 14. Offene Fragen

1. **Memory Card mit echtem Spielstand:** Bitte einmal persönlich prüfen (Spielstand anlegen, „Return to launcher“, erneut starten, laden). Die Speicherlogik ist synthetisch vollständig getestet.
2. **Dateidialog unter Linux ohne Portal:** Reicht die Pfadeingabe als Rückfall, oder soll später zusätzlich GTK unterstützt werden (größere Abhängigkeit)?
3. **Branding:** Soll ein Logo aus dem Manifest im nächsten Meilenstein angezeigt werden? Die Felder sind vorbereitet.
4. **Aus M2 weiter offen:** Pause bei Fokusverlust (`pause_host`) und das Verhalten der RTC während der Pause.

---

## 15. Abgrenzung

Nicht umgesetzt und nicht begonnen: M4 und spätere Meilensteine (Einstellungen mit Wirkung, vollständige Konfigurationsverwaltung, Mods, Savestate-Bedienung), das Steam Deck, SDL3, zusätzliche Grafik-APIs sowie Arbeit an P1 und P2. Es gibt keine Änderung an anderen Projekten oder an der Teilkopie von recomp-ui, keine spielspezifische Sonderlösung, keinen Push und keinen Pull Request. `feature/native-windows-support` ist unverändert.
