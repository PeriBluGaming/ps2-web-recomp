# recomp-ui-Integration – Implementierungsplan M3: natives Hauptmenü

Stand: 2026-12-11 · Branch `feature/recomp-ui-integration` · Grundlage: `FEASIBILITY_REPORT.md` (Variante C), `M0_M1_REPORT.md`, `M2_REPORT.md`

Dieser Plan beschreibt M3, ein natives Hauptmenü vor dem Start der Spielsimulation. **Mit der Implementierung wurde noch nicht begonnen.** Die Entscheidungen E2, E3, E4 und E6 sind getroffen und in Abschnitt 4.6–4.8 eingearbeitet (Abschnitt 9.1). Die übrigen Entscheidungen stehen mit Empfehlung in Abschnitt 9.2.

---

## 1. Ziel

Das Programm startet ohne Kommandozeile in ein Hauptmenü mit den Einträgen **Play, Settings, Mods, About, Exit**. Das Menü:

- nutzt dasselbe SDL-Fenster, dasselbe wgpu-Device, dieselbe Queue und dieselbe Surface wie danach das Spiel;
- wird über die bestehende ImGui/recomp-ui-Integration (`ui/`, ps2ui) gezeichnet, ohne OpenGL und ohne zweiten Grafikstack;
- ist allgemein auf Framework-Ebene gebaut: Nichts darin kennt Wild Wild Racing. Titel und Kennung des Spiels kommen aus Build-Metadaten;
- bleibt optional: ohne `PS2_UI`, im Headless-Betrieb und im Web-Build ändert sich nichts.

„Play“ startet die Emulation im selben Prozess und im selben Fenster. Das Pause-Menü aus M2 bekommt den Eintrag „Zurück zum Hauptmenü“.

## 2. Einordnung in den Meilensteinplan

Der Machbarkeitsbericht hatte eine andere Nummerierung:

| Machbarkeitsbericht | Inhalt | Stand |
|---|---|---|
| M0–M2 | Seams, Overlay, Pause | erledigt (M2 enthält das Pause-Menü bereits teilweise) |
| M3 | Pause-Menü (Savestates, Hauptmenü-Rückkehr) | teilweise in M2 enthalten |
| M4 | Konfiguration (Datei, Laden/Speichern) | offen |
| M5–M7 | Einstellungen mit Wirkung (Grafik, Audio, Eingabe) | offen |
| **M8** | **Hauptmenü und Lebenszyklus** | **wird jetzt M3** |
| M9 | Mods | offen |

Nach der Freigabe ist **das neue M3 der frühere M8**. Laut Bericht setzte M8 die Konfiguration (M4) voraus. Dieser Plan zieht daraus das Fundament vor: eine versionierte JSON-Konfiguration pro Spiel mit eigenen Memory Cards (E4). Die vollständige Konfigurationsverwaltung mit allen Einstellungen baut später darauf auf. Settings und Mods bleiben in M3 klar gekennzeichnete Platzhalter.

## 3. Ausgangslage (geprüft im Code)

| Befund | Folge für M3 |
|---|---|
| `host/main.cpp` verlangt `argv[1]` (Boot-ELF als Datei) und `--disc`; ohne Argumente gibt es nur die Usage-Meldung | Neuer Startpfad ohne Argumente. Der bisherige Direktstart bleibt unverändert |
| `open_window()` öffnet SDL, Fenster und Audio; `run_window(emulate)` initialisiert Grafik und UI und startet die Emulation in einem Zug | `run_window` wird geteilt: Grafik/UI starten, Hauptmenü, Spiel |
| `run_window` endet mit `std::_Exit` | Rückkehr ins Menü innerhalb des Prozesses ist heute nicht vorgesehen (siehe E2) |
| `boot()` setzt nur einen Teil der Subsysteme zurück, `hw::reset()` löscht den EE-RAM nicht; es gibt keine Abbau-API | Ein zweiter `boot()` im selben Prozess ist nicht sicher (siehe E2) |
| `disc::open/find/read` lesen Dateien direkt aus dem Image; `load_exec` lädt so schon Programme von der Disc; `register_program`/`select_program` kennen die übersetzten Programme des Builds | „Play“ kann allein mit dem Disc-Image starten: `SYSTEM.CNF` lesen, `BOOT2` finden, prüfen, ob der Build dieses Programm enthält, ELF aus dem Image laden. Das ist allgemein, nicht spielspezifisch |
| `gpu::present_again()` (M2) zeichnet ohne vorhandenes Spielbild nur Löschfarbe plus Overlay | Die im Bericht geforderte Darstellung „nur UI“ existiert praktisch schon und wird vor dem Boot nutzbar |
| Der recomp-ui-Launcher verlangt OpenGL | Nicht verwendbar (Variante A/B ausgeschlossen). Wiederverwendbar sind das Laufzeitmenü-Modell (`RecompRuntimeUiConfig`, Items, Bestätigungsdialog, `RETURN_TO_LAUNCHER`, `QUIT`) und das `ps2`-Theme |
| Das Pause-Menü (M2) läuft über `recomp_runtime_ui_*` mit Halter `pause_menu` | Wird um „Zurück zum Hauptmenü“ und „Beenden“ erweitert |

## 4. Architektur

### 4.1 Lebenszyklus als Zustandsautomat im Host

```
            ┌──────────────┐
 Start ───► │  Init        │  SDL, Fenster, Audio (still), init_graphics, attach_window, ps2ui
            └──────┬───────┘
                   │ Direktstart (ELF/--disc auf der Kommandozeile)? ──────────────┐
                   ▼                                                               │
            ┌──────────────┐  Settings/Mods/About: Unterseiten, kein Boot          │
            │  MainMenu    │◄────────────────────────────┐                         │
            └──┬───────┬───┘                             │                         │
          Play │       │ Exit                            │ Rückkehr (E2)           │
               ▼       ▼                                 │                         │
     ┌──────────────┐ ┌──────────┐                       │                         │
     │  Starting    │ │ Shutdown │◄──────────┐           │                         │
     │ Disc prüfen  │ └──────────┘           │           │                         │
     └──┬────────┬──┘                        │           │                         │
  Fehler│        │ ok: boot, Emulationsthread│           │                         │
  (Meldung,      ▼                           │           │                         │
  zurück)  ┌──────────────┐  Menü auf/zu  ┌──┴─────────┐ │                         │
     ▲     │  Running     │◄────────────► │  Paused    │─┘ „Zurück zum Hauptmenü“  │
     │     └──────┬───────┘   (M2)        └──┬─────────┘                           │
     │            │ Spiel endet / Fenster zu │ Beenden                             │
     │            └────────► Shutdown ◄──────┘                                     │
     └─────────────────────────────────────────────────────────────────────────────┘
                                         (Direktstart geht von Init sofort zu Starting)
```

- Der Automat gehört in den **Host** (`host/`), nicht in die Runtime: Die Runtime kennt weiterhin nur `boot`/`run`/`halt`/Pause.
- **Nur der Hauptthread** wechselt Zustände. Der Emulationsthread meldet nur „beendet“ (wie heute über `done`).
- In **MainMenu** und **Starting** gibt es keinen Emulationsthread, keinen VU-Thread und keine Render-Queue-Arbeit. Der Hauptthread läuft mit `poll` → ImGui-Frame → `present_ui_frame()` im festen 60-Hz-Raster aus M2.

### 4.2 Komponenten und Schnittstellen

**Runtime (`runtime/`) – klein und allgemein**

| Neu | Zweck |
|---|---|
| `struct DiscInfo { std::string boot_program; std::string serial; bool translated; }` und `bool inspect_disc(const std::string &image, DiscInfo &out, std::string &error)` | Öffnet das Image, liest `SYSTEM.CNF`, ermittelt `BOOT2` und die Seriennummer, prüft gegen die registrierten Programme. Keine Emulation, kein Boot |
| `bool load_boot_program(std::uint32_t &entry, std::vector<std::string> &args)` | Lädt das in `SYSTEM.CNF` genannte Programm aus dem geöffneten Image (wie `load_exec`, aber für den Boot) |
| `present_ui_frame()` | Gleichbedeutend mit `present_paused_frame()`, aber auch vor dem ersten Spielbild ausdrücklich erlaubt. Wahrscheinlich nur ein zweiter Name plus ein Test, dass ohne `g_have_previous` sauber gelöscht wird |

Die Headless- und Web-Pfade rufen nichts davon auf. Ihr Verhalten bleibt bitgenau, das wird wie in M2 per Zyklenvergleich geprüft.

**Host (`host/`)**

| Änderung | Zweck |
|---|---|
| `run_window` wird geteilt in `start_window()` (Grafik, UI), `run_main_menu()` (Menüschleife, liefert die Auswahl) und `run_game(emulate)` (heutiger Rest) | Menü vor dem Boot auf demselben Device |
| `main.cpp`: ohne `argv[1]` und in UI-Builds → Hauptmenü. Mit Argumenten → Direktstart wie heute | `tools/run-wildwildracing.*`, Tests und Headless bleiben unverändert |
| Eingabe-Sperre beim Übergang Menü → Spiel | Tasten, die beim Bestätigen von „Play“ gedrückt sind (Enter = Start!), erreichen das Spiel erst nach dem Loslassen. Dasselbe beim Schließen des Pause-Menüs; M2 hat das bisher über die Halter-Logik gelöst, M3 macht es zu einer allgemeinen Regel |
| Rückkehr zum Hauptmenü (E2) | geordneter Abbau, dann Neustart des Menüs |

**UI (`ui/`, ps2ui)**

| Änderung | Zweck |
|---|---|
| `ps2ui::AppInfo { title, subtitle, version, build, theme }`, vom Host übergeben | Das Menü zeigt Titel und Version, ohne den Spielnamen zu kennen |
| `ps2ui::MainMenuCallbacks { play, exit, … }` und `ps2ui::show_main_menu()` / `hide_main_menu()` | Hauptmenü als eigener Bildschirm. Der Host entscheidet, was „Play“ bedeutet |
| Hauptmenü-Bildschirm nach E3 | Play · Settings · Mods · About · Exit |
| Pause-Menü: `RETURN_TO_LAUNCHER` und `QUIT` aus dem Standardkatalog von recomp-ui | Bestätigung über den eingebauten Dialog, der Host führt nur aus |
| About-Seite | Programmname, Version/Commit, Backend (Vulkan/DX12/Metal), Lizenzen: ImGui (MIT), recomp-ui (MIT), SDL2 (zlib), wgpu-native (MIT/Apache-2.0); ausdrücklich kein Spielinhalt |

**Build (`CMakeLists.txt`, `scripts/port.py`)**

- Ein Build-Manifest nach E10 (Titel, Spielkennung, übersetzte Programme mit Seriennummer und SHA-256, Theme, optionales Branding). `port.py` erzeugt es beim Portieren in den ignorierten Bereich. CMake bettet es in den Host ein. Das ist die einzige Stelle, an der ein Spielname auftaucht, und zwar als Build-Daten, nicht als Code. Ohne Manifest gelten neutrale Vorgaben („PS2 Recomp“).

### 4.3 Threads und Synchronisation

| Zustand | Hauptthread | Emulationsthread | VU-Thread |
|---|---|---|---|
| MainMenu, Starting | Events, ImGui, `present_ui_frame` | existiert nicht | existiert nicht |
| Running/Paused | wie in M2 | wie in M2 | wie in M2 |
| Rückkehr | wartet auf `join` | `halt`, verlässt `run()` | wird gestoppt (E2) |

Es gibt keine neuen Locks. Der Übergang MainMenu → Running startet die Threads in derselben Reihenfolge wie heute `run_window`.

### 4.4 Audio

- Das Audiogerät wird in Init geöffnet (wie heute) und bleibt im Menü still: Der Ringpuffer aus M2 liefert ohne Daten Stille, ohne Knacken.
- Beim Spielstart greift der Vorlauf aus M2 (64 ms), es gibt also keinen harten Einsatz.
- Menü-Klänge sind nicht Teil von M3.

### 4.5 Fehlerfälle

| Fall | Verhalten |
|---|---|
| Kein Disc-Image bekannt | Hauptmenü zeigt einen Hinweis. „Play“ führt zur Auswahl nach E4 |
| Image nicht lesbar, kein `SYSTEM.CNF` | Meldung im Menü, kein Boot |
| `BOOT2` nicht im Build übersetzt (falsches Spiel) | Meldung mit gefundener und erwarteter Kennung, kein Boot |
| Boot schlägt fehl | Meldung, zurück ins Menü (nur vor dem ersten Emulationszyklus möglich; danach gilt E2) |
| Fenster schließen in jedem Zustand | sauberes Beenden, die Memory Card wird geschrieben wie heute |

### 4.6 Konfiguration (E4, freigegeben)

**Ablage, ohne fest codierte Pfade.** Die Basisordner kommen von der Plattform: unter Windows `SHGetKnownFolderPath(FOLDERID_RoamingAppData)`, unter Linux `$XDG_CONFIG_HOME` bzw. `$XDG_DATA_HOME` (Rückfall `~/.config`, `~/.local/share`), unter macOS `~/Library/Application Support`. Darunter liegt ein Ordner pro Spiel:

```
<Konfigurationsordner>/ps2-recomp/<spiel-id>/config.json
<Datenordner>/ps2-recomp/<spiel-id>/memcards/slot1.ps2
```

Die Spielkennung `<spiel-id>` stammt aus den Build-Metadaten (Abschnitt 4.7, E10), zum Beispiel `SLUS-20108`. Damit hat jedes Spiel automatisch eigene Konfiguration und eigene Memory Cards. Ein optionaler portabler Modus (E14) legt beides neben die Exe.

**Format (Version 1):**

```json
{
  "format_version": 1,
  "game_id": "SLUS-20108",
  "disc": { "path": "<vom Nutzer gewählter Pfad zum Disc-Image>" },
  "memcards": { "slot1": "memcards/slot1.ps2" },
  "window": { "width": 1280, "height": 720, "fullscreen": false }
}
```

- `format_version` ist Pflicht. Ältere Versionen werden beim Laden schrittweise migriert. Eine neuere Version als die bekannte wird nur gelesen, nicht überschrieben, und das Menü zeigt einen Hinweis.
- Unbekannte Schlüssel bleiben beim Speichern erhalten. Damit kann die spätere vollständige Konfigurationsverwaltung (früheres M4) dieselbe Datei erweitern, ohne ältere Builds zu stören.
- Relative Pfade gelten relativ zum Ordner der Datei. Der Disc-Pfad ist der einzige absolute Pfad, er stammt vom Nutzer.
- Das Beispiel zeigt nur den Aufbau; Spielkennung und Werte sind Vorgaben bzw. Beispiele.

**Robustheit:**

| Fall | Verhalten |
|---|---|
| Datei fehlt | Vorgaben, keine Meldung (Erststart) |
| Datei nicht lesbar oder kein gültiges JSON | wird in `config.json.bad-<Zeitstempel>` umbenannt, Vorgaben werden geladen, das Hauptmenü zeigt einen Hinweis |
| Einzelner Wert falsch (Typ, Bereich) | dieser Wert fällt auf die Vorgabe zurück, alle anderen bleiben |
| `game_id` passt nicht zum Build | Datei wird nicht verwendet und nicht überschrieben, Hinweis |

**Atomares Schreiben:** in `config.json.tmp` schreiben, flushen und auf den Datenträger zwingen (`FlushFileBuffers` bzw. `fsync`), dann ersetzen (`MoveFileExW` mit `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` bzw. `rename`). Ein Absturz mitten im Schreiben hinterlässt so entweder die alte oder die neue Datei, nie eine halbe.

**Memory Card:** `iop::sio2::flush_cards()` schreibt heute direkt mit `trunc` in die Zieldatei. M3 stellt das auf dasselbe atomare Muster um. Das ist eine kleine, allgemeine Änderung in der Runtime und kommt auch dem Kommandozeilenstart zugute. Der Kommandozeilenstart behält seine eigene Memory Card (`--memcard`); nur der Menüpfad verwendet die Karte im Spielordner (E15).

**Gespeichert wird** beim Ändern des Disc-Images, beim Beenden und vor einem Neustart, nicht in jedem Frame.

### 4.7 Disc-Image prüfen und starten (E6, freigegeben)

Ein Recomp-Build ist an bestimmte ausführbare Dateien gebunden: Der übersetzte Code passt nur zu genau diesen Bytes. Region und Revision werden deshalb über den Inhalt geprüft, nicht über Namen allein.

**Build-Metadaten:** `port.py` schreibt beim Portieren für jede übersetzte ausführbare Datei Name, Seriennummer und SHA-256 in die Build-Metadaten (E10). Gespeichert werden nur diese Kennwerte, keine Spieldaten. Sie landen wie der generierte Code im ignorierten Build-Bereich.

**Prüfung in `inspect_disc` (Hauptthread, vor dem Boot):**

| Schritt | Fehlerfall | Meldung im Menü (sinngemäß) |
|---|---|---|
| 1. Datei öffnen, Größe plausibel, ISO-9660 lesbar | fehlt, kein Zugriff, kein ISO | „Das Disc-Image wurde nicht gefunden“ bzw. „… ist kein lesbares PS2-Disc-Image“ |
| 2. `SYSTEM.CNF` finden und `BOOT2` lesen | fehlt oder unlesbar | „Auf diesem Image wurde kein PS2-Startprogramm gefunden“ |
| 3. Seriennummer aus `BOOT2` mit dem Build vergleichen | andere Seriennummer | „Dieses Image ist <gefunden> (Region <x>), dieser Build gehört zu <erwartet>“ |
| 4. Startprogramm lesen und SHA-256 vergleichen | gleiche Seriennummer, anderer Inhalt | „Andere Revision dieses Spiels; dieser Build unterstützt Revision <y>“ |
| 5. Lesefehler beim Lesen der Sektoren | beschädigtes Image | „Das Image ist beschädigt oder unvollständig (Lesefehler bei Sektor <n>)“ |

- Jede Leseoperation prüft Grenzen und Rückgabewerte. Ungültige Daten führen zu einer Meldung, nie zu einem Absturz. Die ISO- und `SYSTEM.CNF`-Auswertung bekommt eigene Tests mit absichtlich defekten, synthetischen Images, die keine Spieldaten enthalten.
- Unterstützt ein Build mehrere Regionen oder Revisionen (mehrere übersetzte Programme), akzeptiert die Prüfung jede davon. Die Logik ist für jedes Spiel gleich.
- Nach jedem Fehler bleibt das Menü bedienbar. „Anderes Disc-Image wählen“ ist immer erreichbar (E5).
- `load_boot_program` lädt danach das geprüfte Programm aus dem Image. Eine separate ELF-Datei braucht der Nutzer nicht.
- Der **Kommandozeilenstart bleibt unverändert** (ELF-Datei plus `--disc`, keine Pflichtprüfung). Ob er die Prüfung als Warnung ausgibt, regelt E16.
- Lesefehler eines beschädigten Images **während** des Spiels sind nicht Teil von M3. Sie verhalten sich wie heute.

### 4.8 Rückkehr zum Hauptmenü per Neustart (E2, freigegeben)

Ablauf nach „Zurück zum Hauptmenü“ und Bestätigung im Pause-Menü:

1. Die Emulation ist durch das offene Pause-Menü bereits an der sicheren Stelle angehalten. Dort schreibt `flush_cards()` die Memory Card atomar (Abschnitt 4.6); ihr Zustand ist in diesem Moment vollständig.
2. Erst danach beendet `halt("return to main menu")` Pause und Emulation. Der Emulationsthread verlässt `run()` und wird gejoint, der VU-Thread wird gestoppt.
3. Die Konfiguration wird atomar gespeichert, mit der aktuellen Fenstergröße und dem Vollbildzustand.
4. ps2ui, die wgpu-Objekte, das Audiogerät und das Fenster werden in umgekehrter Reihenfolge freigegeben, danach `SDL_Quit`.
5. Neustart mit dem Pfad der eigenen Exe (`GetModuleFileNameW` bzw. `/proc/self/exe`, macOS `_NSGetExecutablePath`, kein fest codierter Pfad) und dem Argument `--menu`:
   - **POSIX:** `execv` ersetzt das Prozessabbild. PID, Terminal und Elternprozess bleiben, es entsteht kein zweiter Prozess.
   - **Windows:** `CreateProcessW` mit denselben Umgebungsvariablen, danach beendet sich der alte Prozess sofort. Er wartet nicht auf den neuen, es bleibt also kein wartender Prozess zurück. Handles werden nicht vererbt.
6. Der neue Prozess startet direkt ins Hauptmenü. Fenstergröße und Vollbild kommen aus der Konfiguration.

**Fehlerbehandlung:**

| Fall | Verhalten |
|---|---|
| Speichern der Memory Card schlägt fehl (Schritt 1) | kein Halt, kein Neustart. Das Spiel bleibt pausiert, das Pause-Menü zeigt die Meldung mit „Erneut versuchen“, „Trotzdem zurück“ und „Abbrechen“ |
| Konfiguration nicht speicherbar | Warnung im Log, Neustart trotzdem (die Memory Card ist wichtiger, die Konfiguration hat Vorgaben) |
| Exe-Pfad nicht ermittelbar oder Start schlägt fehl | `SDL_ShowSimpleMessageBox` mit Fehlertext (funktioniert ohne eigenes Fenster), Log-Eintrag, sauberes Beenden mit Fehlercode. Das ist der einzige Fall, in dem der Nutzer selbst neu starten muss |
| Neustart-Schleife | `--menu` startet nie automatisch ein Spiel, eine Schleife ist damit ausgeschlossen |

Die vollständige Rücksetzung der Runtime im laufenden Prozess ist zurückgestellt.

## 5. Arbeitspakete

| Nr. | Paket | Inhalt | Abnahme |
|---|---|---|---|
| A1 | Host-Lebenszyklus | `run_window` teilen, Zustandsautomat, `main.cpp`-Weiche; Direktstart unverändert | Direktstart bitgenau wie M2 (Zyklen), alle Skripte laufen |
| A2 | Darstellung vor dem Boot | `present_ui_frame`, 60-Hz-Menüschleife, Resize/F11/Schließen im Menü | Menü auf Vulkan und DX12; 0 Validierungsfehler |
| A3 | Boot von der Disc | `inspect_disc`, `load_boot_program`, Prüfung von Seriennummer und SHA-256, Fehlermeldungen (Abschnitt 4.7) | Start nur mit Image; falsches, fehlendes und defektes Image werden mit Meldung abgewiesen, ohne Absturz |
| A4 | Hauptmenü-UI | zweite recomp-ui-Menüinstanz (E3), AppInfo, About, Platzhalter für Settings und Mods, Exit | Tastatur, Maus und Controller bedienen alles |
| A5 | Konfiguration und Ablage | JSON-Konfiguration pro Spiel, Plattformordner, atomares Schreiben, Umgang mit defekten Dateien, atomares `flush_cards` (Abschnitt 4.6) | Zweiter Start ohne erneute Auswahl; defekte Datei → Hinweis und Vorgaben; Abbruch beim Schreiben hinterlässt eine gültige Datei |
| A6 | Disc-Auswahl | nach E5, „Anderes Disc-Image wählen“ | Wechsel des Images ohne Neustart des Programms |
| A7 | Rückkehr zum Hauptmenü | Neustart nach Abschnitt 4.8, Einträge im Pause-Menü, Eingabe-Sperre | 20 Rückkehr-Zyklen ohne Leck und ohne verbleibende Prozesse, Memory Card erhalten |
| A8 | Build-Metadaten und Branding | Manifest nach E10, `port.py`, `AppInfo` | Titel, Kennung und Theme ohne Codeänderung austauschbar |
| A9 | Tests und Bericht | Abschnitt 6, `docs/recomp-ui/M3_REPORT.md` | – |

Reihenfolge: A1 → A2 → A8 → A3 → A5 → A4 → A6 → A7 → A9. A1–A3 sind ohne sichtbares Menü testbar und senken das Risiko früh. A8 kommt vor A3, weil die Disc-Prüfung die Metadaten braucht.

**Aufwand (Schätzung):** etwa 9–13 Arbeitstage. Der Machbarkeitsbericht nannte für M8 5–8 Tage. Dazu kommen der Boot von der Disc mit Revisionsprüfung, die JSON-Konfiguration mit atomarem Schreiben und der automatische Neustart.

## 6. Testplan

| Bereich | Prüfung |
|---|---|
| Regression | Direktstart (`tools/run-wildwildracing.*`) unverändert; Headless 10 000 Frames mit identischer Zykluszahl zu M2; Windows/Linux, jeweils mit und ohne UI; ctest wie bisher |
| Hauptmenü | Start ohne Argumente → Menü; alle fünf Einträge; Tastatur, Maus, Controller; Resize, F11, Schließen im Menü |
| Spielstart | Play → Spiel läuft im selben Fenster; derselbe wgpu-Adapter, dieselben Device- und Surface-Handles (Log); kein Fensterwechsel, kein schwarzes Flackern über ein Bild hinaus |
| Eingaben | Enter auf „Play“ erreicht das Spiel nicht als Start; Escape im Hauptmenü beendet nicht versehentlich |
| Fehlerfälle | fehlendes, unlesbares und falsches Image; Meldung, kein Absturz |
| Rückkehr | 20× Spiel → Pause → Hauptmenü → Spiel: Memory Card erhalten (Spielstand wird nach der Rückkehr geladen), keine verbleibenden Prozesse (Prozessliste), Fenstergröße und Vollbild bleiben erhalten; Fehlerfall „Exe nicht startbar“ simuliert |
| Konfiguration | fehlende, leere, abgeschnittene und syntaktisch falsche `config.json`; falsche `game_id`; neuere `format_version`; unbekannte Schlüssel bleiben erhalten; Abbruch während des Schreibens (simuliert) |
| Disc-Prüfung | synthetische Test-Images ohne Spieldaten: kein ISO, kein `SYSTEM.CNF`, falsche Seriennummer, falscher Hash, abgeschnittenes Image; dazu das echte Image lokal (nicht im Repository) |
| Ressourcen | CPU im Menü (Ziel wie Pause in M2: unter 5 % eines Kerns); wgpu-Objekte nach dem Abbau auf Ausgangswert |
| Backends | Vulkan und DX12, GPU-Validierung (`PS2_GPU_VALIDATION`) |
| Persönlich zu prüfen | Optik und Lesbarkeit, Controller-Bedienung, HiDPI/Multi-Monitor, Gefühl beim Übergang Menü → Spiel |

Automatisierung: Eine Testvariable nach dem Muster `PS2_PAUSE_TEST`, zum Beispiel `PS2_MENU_TEST=play,return,cycles`, steuert Menüauswahl und Rückkehr ohne Tastatur. Die Testskripte aus M2 werden erweitert.

## 7. Risiken

| Risiko | Bewertung | Gegenmaßnahme |
|---|---|---|
| Ein zweiter `boot()` im Prozess hinterlässt Reste (RAM, HLE, VU, GPU-Caches) | sicher, wenn E2 = In-Prozess-Reset ohne vollständige Reset-API | E2-Empfehlung: Neustart des Prozesses |
| Ein Spiel erwartet Argumente aus der Kommandozeile (`--arg`) | gering | Direktstart bleibt; Menüstart nutzt die Vorgaben von `SYSTEM.CNF` |
| Präsentieren ohne Spielbild auf manchen Treibern (Surface vor dem ersten Present) | gering | in M2 bereits mit Löschfarbe getestet; in A2 auf beiden Backends prüfen |
| `port.py` setzt die Metadaten nicht für alte Builds | gering | Vorgabewerte, Menü funktioniert trotzdem |
| ImGui-Dateiauswahl ist aufwendig | mittel | E5: zuerst Textfeld oder Drag-and-drop |

## 8. Abgrenzung

Nicht Teil von M3: Einstellungen mit Wirkung (frühere M5–M7), vollständige Konfigurationsverwaltung (früheres M4, außer dem in E4 genannten Minimum), Mod-Liste und Mod-Laden (früheres M9), Savestate-Bedienung im Menü, SDL3, zusätzliche Grafik-APIs, Steam Deck, Web- und macOS-spezifische Arbeiten, spielspezifische Sonderlösungen. Die beiden offenen Probleme aus M2 (P1 Audio-Unterläufe, P2 Performance-Einbrüche) werden separat untersucht und sind ebenfalls nicht Teil von M3.

---

## 9. Architekturentscheidungen

### 9.1 Getroffen (2026-12-11)

| Nr. | Entscheidung | Umsetzung |
|---|---|---|
| **E2** | Rückkehr zum Hauptmenü durch **automatischen Prozessneustart**: Memory Card zuverlässig speichern, Konfiguration speichern, Ressourcen freigeben, keine verwaisten Prozesse, Fehler beim Neustart behandeln, kein manueller Neustart nötig. Die vollständige Rücksetzung der Runtime im laufenden Prozess ist zurückgestellt | Abschnitt 4.8, Paket A7 |
| **E3** | **Zweite Instanz der bestehenden recomp-ui-Menükomponenten**, mit dem Ziel einer einheitlichen Oberfläche für PS1- und PS2-Recomps | Paket A4; keine Änderung an der Teilkopie, nur `ui/src/recomp_adapter.cpp` wächst |
| **E4** | **JSON** als Konfigurationsformat: spielbezogen, eindeutige Spielkennung, eigene Memory Cards pro Spiel, versioniert, robust bei fehlenden oder defekten Dateien, möglichst atomar geschrieben, keine fest codierten lokalen Pfade, vorbereitet für die spätere vollständige Konfigurationsverwaltung | Abschnitt 4.6, Paket A5 |
| **E6** | **Start direkt über das Disc-Image** ohne separate ELF-Datei, mit Prüfung gegen den Build, Berücksichtigung von Regionen und Revisionen, verständlichen Fehlermeldungen, ohne Absturz bei ungültigen Daten, mit Auswahl eines anderen Images; der Kommandozeilenstart bleibt | Abschnitt 4.7, Pakete A3 und A6 |

Weitere Vorgaben: Das Hauptmenü funktioniert ohne laufende Simulation. Menü und Spiel teilen beim ersten Spielstart Fenster, Device und Surface. Es gibt keine OpenGL-Abhängigkeit und keine spielspezifischen Sonderlösungen. Settings und Mods sind klar gekennzeichnete Platzhalter. Metadaten und Branding werden architektonisch vorbereitet. P1 und P2 werden separat untersucht, das Steam Deck ist zurückgestellt.

### 9.2 Noch offen: die übrigen acht Entscheidungen

| Nr. | Frage | Optionen | Empfehlung und Begründung |
|---|---|---|---|
| **E1** | **Nummerierung der Meilensteine** | (a) Hauptmenü = M3, die späteren Meilensteine werden neu durchnummeriert; (b) die Nummern des Machbarkeitsberichts bleiben, M3 wird als „früheres M8“ geführt | **(a).** Die Berichte zählen dann fortlaufend. Der Machbarkeitsbericht bekommt eine kurze Zuordnungstabelle (wie Abschnitt 2), sein Text bleibt unverändert |
| **E5** | **Auswahl des Disc-Images** | (a) Drag-and-drop einer Datei aufs Fenster plus Texteingabe des Pfads im Menü (`RECOMP_RUNTIME_UI_TEXT`); (b) eigene Dateiauswahl in ImGui; (c) nativer Dialog pro Plattform (Windows `IFileOpenDialog`, Linux über das XDG-Portal, macOS `NSOpenPanel`) | **(a) für M3.** Plattformneutral, keine neue Abhängigkeit, auch per Controller über die Texteingabe erreichbar. Eine eigene ImGui-Dateiauswahl (b) folgt als Verbesserung, sobald Controller-Bedienung ohne Tastatur wichtig wird. (c) bringt pro Plattform eigenen Code und unter Linux eine D-Bus-Abhängigkeit |
| **E7** | **Wann erscheint das Hauptmenü?** | (a) in UI-Builds immer, wenn weder ELF noch `--disc` übergeben werden; (b) zusätzlich `--menu` (erzwingt das Menü, auch für den Neustart nach E2) und `--no-menu`; (c) per Build-Option standardmäßig aus | **(a) und (b).** Der bisherige Kommandozeilenstart, Skripte und Tests bleiben bitgenau. Builds ohne `PS2_UI` verhalten sich wie heute (Usage-Meldung) |
| **E8** | **Darstellung der Platzhalter Settings und Mods** | (a) beide Einträge sichtbar; sie öffnen je eine Seite „Folgt in einem späteren Meilenstein“; (b) Settings zeigt die vorhandenen Optionen aus dem Pause-Menü als Vorschau „noch ohne Wirkung“; (c) ausblenden, bis Inhalt vorhanden ist | **(a).** Am klarsten gekennzeichnet und ohne Optionen, die etwas versprechen, das sie nicht halten. Die Struktur des Menüs steht damit bereits wie langfristig vorgesehen |
| **E9** | **Escape bzw. „Zurück“ auf oberster Ebene des Hauptmenüs** | (a) wirkungslos; (b) öffnet die Beenden-Bestätigung | **(b),** über den eingebauten Bestätigungsdialog von recomp-ui (wie `QUIT` im Pause-Menü). So beendet ein versehentlicher Tastendruck das Programm nicht sofort, und es gibt trotzdem einen erwartbaren Ausgang |
| **E10** | **Spielmetadaten und Branding** | (a) einzelne CMake-Variablen (Titel, Kennung); (b) ein **Build-Manifest** als JSON (Titel, Spielkennung, übersetzte Programme mit Seriennummer und SHA-256, Theme, optional Akzentfarben und Logo), von `port.py` erzeugt, von CMake eingebettet; (c) eine Metadatendatei neben der Exe zur Laufzeit | **(b).** Ein Format für Prüfung (E6), Konfigurationsordner (E4) und Branding. Es wird beim Bauen eingebettet, ist also nicht manipulierbar oder verlierbar. Logos und andere Bilder liefert der jeweilige Port selbst; sie kommen nicht aus Spieldaten und nicht ins Repository dieses Frameworks |
| **E11** | **F1-Testpanel aus M1** | (a) entfernen; (b) hinter die Umgebungsvariable `PS2_UI_DEBUG=1` legen | **(b).** Es bleibt für Messungen nützlich, ist für Nutzer aber unsichtbar |
| **E12** | **Testschalter** (`PS2_PAUSE_TEST`, `PS2_AUDIO_RECORD`, neu `PS2_MENU_TEST`) | (a) in allen Builds lassen, nur per Umgebungsvariable aktiv; (b) hinter eine Build-Option `PS2_TEST_HOOKS` | **(a) während der Entwicklung, (b) vor einer ersten Veröffentlichung.** Die automatisierten Tests in M3 brauchen sie |

### 9.3 Folgefragen aus E2, E4 und E6

Diese vier Punkte ergeben sich erst aus den getroffenen Entscheidungen. Für jede gibt es eine Empfehlung, mit der M3 beginnen kann, falls nichts anderes gewünscht ist.

| Nr. | Frage | Optionen | Empfehlung |
|---|---|---|---|
| **E13** | **JSON-Bibliothek** (im Repository gibt es noch keine) | (a) nlohmann/json (MIT) als Submodule mit festem Tag, wie ImGui; (b) eigener kleiner JSON-Leser und -Schreiber (etwa 400 Zeilen); (c) eine kleinere C-Bibliothek wie yyjson (MIT) | **(a).** Weit verbreitet und gut getestet, damit robust gegen defekte Dateien (Parsen ohne Ausnahmen möglich). Als Submodule ist die große Header-Datei kein Problem für den Pre-Push-Guard, denn er prüft nur unsere eigenen Objekte. Die Lizenz ist mit den Lizenzregeln vereinbar |
| **E14** | **Portabler Modus** | (a) nur Benutzerordner; (b) zusätzlich portabel: liegt eine Datei `portable.txt` neben der Exe, kommen Konfiguration und Memory Cards in einen Ordner `user/` daneben | **(b).** Praktisch für Tests und USB-Sticks; die Vorgabe bleibt der Benutzerordner |
| **E15** | **Bestehende Memory Card** des Kommandozeilenstarts (zum Beispiel im Spielordner unter `games/`) | (a) keine Übernahme, beide Wege haben getrennte Karten; (b) beim ersten Menüstart einmalig anbieten, eine vorhandene Karte zu kopieren (nie verschieben); (c) im Menü eine Karte per Pfad wählbar machen | **(a) für M3,** in der Dokumentation beschrieben (Kopieren in den Spielordner). (b) oder (c) folgen mit der vollständigen Konfigurationsverwaltung. Automatisches Anfassen bestehender Spielstände wird vermieden |
| **E16** | **Prüfung beim Kommandozeilenstart** | (a) keine Prüfung (wie heute); (b) Prüfung als Warnung im Log, Start trotzdem; (c) Prüfung als Pflicht | **(b).** Hilfreich bei der Fehlersuche, ändert aber nichts am bisherigen Verhalten. Der Menüpfad prüft immer verbindlich |

Noch offen aus M2 und unabhängig von M3: Pause bei Fokusverlust (`pause_host`) und das Verhalten der RTC während der Pause.

---

## 10. Nächster Schritt

Nach den Entscheidungen zu E1, E5 und E7–E16 und der Freigabe von M3 beginnt die Umsetzung mit Paket A1. Bis dahin wird nichts implementiert.
