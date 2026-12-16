# Machbarkeitsbericht: Driver über RecompLauncher, gebaut aus der eigenen Spielkopie

Stand: 16.12.2026 · Prototyp lokal unter Windows gebaut und getestet · nichts veröffentlicht

## Kurzfassung

Ein schlanker Erststart ist machbar und im Prototyp nachgewiesen. Ausgeliefert wird ein Paket ohne
Spielinhalte: 35 MB als 7z, 78 MB als ZIP, 203 MB entpackt. Es enthält das fertige Programm mit dem
ganzen Framework, die beiden Übersetzer, einen Compiler (clang) und einen Linker (lld-link).
Beim ersten Start liest das Paket das Spielprogramm von der Disc des Spielers, übersetzt es und baut
daraus eine Bibliothek `game.dll`. Das dauert **49 bis 51 Sekunden** (16 Threads, Ryzen 7 5800X)
und braucht höchstens **2,3 GB RAM**; mit weniger Threads sinkt der RAM-Bedarf bis auf 0,4 GB.

Auf dem Rechner des Spielers muss **nichts installiert** werden: kein Visual Studio, kein Windows
SDK, kein Python, kein CMake. Das Spiel läuft danach **bitgenau wie der heutige Build**: gleiche
Zykluszahl, alle Vergleichsbilder identisch, gleiche Geschwindigkeit.

Ein vollständiger Build beim Spieler (Variante A) bräuchte dagegen rund 9 GB Werkzeuge, darunter
Microsoft-Komponenten mit Administratorrechten, die wir nicht mitliefern dürfen.

**Empfehlung:** Variante B (vorbereitetes, spielfreies Paket mit kleinem Übersetzungsschritt beim
Spieler) weiterverfolgen. Auf einem frischen Windows (Windows Sandbox, offline) lief der
Erststart in 55 s durch, und das Spiel lief bitgenau gleich. Ein Linux-Paket nach demselben Prinzip läuft ebenfalls (Abschnitt 7): Erststart 47 s, gleiche
Zykluszahl. Vor einer Einreichung fehlen noch: ein Linux-Build für ältere glibc-Versionen und ein
Test auf dem Steam Deck, eine vollständige Lizenzliste für wgpu-native, eine eigene Lizenz für das
Driver-Repository und eine rechtliche Einschätzung (siehe Abschnitt 8).

## 1. Was RecompLauncher verlangt (Spezifikation, kurz)

Quellen: Entwicklerleitfaden auf recomplauncher.com (`sdk-files/guide.md`) und `docs/DEVELOPERS.md`
im RecompLauncher-Repository.

| Punkt | Vorgabe | Umsetzung im Prototyp |
|---|---|---|
| Ein Programm | Kein separates Setup- oder Installationsprogramm; das Hauptprogramm übernimmt `prepare` über einen eigenen Schalter | `ps2run.exe --prepare …` startet intern `ps2prepare.exe` |
| `prepare` | Läuft bei der Einrichtung, nach einem Wechsel der Eingabedatei und nach jedem neuen Release. Fortschritt als Zeilen `progress <0..1> <Text>`. Bei falscher Eingabe `wrong-input <id> <Grund>` und ein Exit-Code ungleich 0. Kein Zeitlimit, aber eine Stunde ohne Ausgabe gilt als hängend. Empfohlen: Versionsstempel und `progress 1 Already built` | Umgesetzt und geprüft: Fortschrittszeilen, `wrong-input game …` mit Exit-Code 2 (Nicht-ISO-Datei und falsches Spiel getestet), Stempel aus SHA-256 und Paketversion; zweiter Aufruf endet nach 0,1 s mit `Already built` |
| `done` | Dateien, deren Vorhandensein „fertig“ bedeutet | `{data}/game/game.dll` |
| `start` | Programmliste mit Platzhaltern `{install}`, `{data}`, `{input:<id>}`; Umgebung `RECOMPLAUNCHER=1`, `RECOMPLAUNCHER_VERSION`, `RECOMPLAUNCHER_MODE`, `RECOMPLAUNCHER_PAD`, `RECOMPLAUNCHER_DATA` (= `{install}/recompdata`) | `ps2run.exe --menu --disc {input:game}`; game.dll wird über `RECOMPLAUNCHER_DATA` gefunden |
| Schreiben | Nur unter `{install}` bzw. `{data}`; `{data}` bleibt bei Updates erhalten | Ist `RECOMPLAUNCHER_DATA` gesetzt, liegen Einstellungen, Speicherkarten und Protokolle unter `{data}/userdata/SLES-54027`, game.dll unter `{data}/game`. Geprüft: nichts landet in `%APPDATA%` |
| TEMP | `{install}/.recomplauncher-tmp`, mindestens 1 GB frei | Der Prototyp nutzt TEMP gar nicht; Zwischendateien (höchstens 93 MB) liegen unter `{data}/game/work` und werden danach gelöscht |
| Spielstände | Werden nach jeder Sitzung kopiert, höchstens 64 MB | Speicherkarte 8 MB |
| Eingaben | `inputs` mit Rolle, Formaten, Prüfung über ISO9660-Seriennummer, optional CRC32 bekannter Dumps | Seriennummer `SLES-54027`; zusätzlich prüft `prepare` den SHA-256 des Spielprogramms |
| Release | Archiv `Name-vX.Y.Z-Windows-x64.zip` oder `.7z` mit `recomplauncher.json` im Wurzelverzeichnis; Linux als `tar.xz` oder AppImage (Steam Runtime „sniper“, Ubuntu 22.04). Updates werden über den Ordner entpackt | Archiv im Prototyp gebaut, `recomplauncher.json` nur als Entwurf (unten) |
| Regeln | Keine Spieldateien, Schlüssel oder extrahierten Inhalte im Release. Bauen beim Spieler ist erlaubt (Vorbild LostOdysseyRecomp). Das Programm nicht „builder“ oder „compiler“ nennen | Paket enthält keine Spielbytes (siehe Abschnitt 3) |
| Einreichung | Über recomplauncher.com/submit, mit Entwicklerkonto des Repo-Eigentümers | Nicht erfolgt (keine Freigabe) |

Ein Größenlimit für Releases haben wir nicht gefunden.

Entwurf `recomplauncher.json`. Die Feldnamen folgen unserer Zusammenfassung der Spezifikation und
müssen vor einer Einreichung gegen das aktuelle Schema geprüft werden:

```json
{
  "inputs": [
    { "id": "game", "role": "disc", "formats": ["iso"],
      "check": { "iso9660": { "ids": ["SLES-54027"] } } }
  ],
  "prepare": {
    "program": "DriverPL.exe",
    "args": ["--prepare", "--disc", "{input:game}", "--data", "{data}"],
    "label": "Spiel aus der eigenen Disc übersetzen",
    "done": ["{data}/game/game.dll"]
  },
  "start": [
    { "program": "DriverPL.exe", "args": ["--menu", "--disc", "{input:game}"] }
  ],
  "saves": ["{data}/userdata/SLES-54027/memcards"],
  "config": { "format": "json", "path": "{data}/userdata/SLES-54027/config.json" }
}
```

## 2. Architektur

```
Release-Archiv (spielfrei, für alle gleich)          beim Spieler erzeugt (nur lokal)
───────────────────────────────────────────          ─────────────────────────────────
ps2run.exe        Framework: CPU-/VU-/GS-Laufzeit,    {data}/game/game.dll   übersetzter
                  GPU, Ton, Menü, Cheats, Mods                               Spielcode (33 MB)
ps2prepare.exe    führt den Erststart aus             {data}/game/stamp.txt  Versionsstempel
SDL2.dll, wgpu_native.dll                             {data}/userdata/…      Einstellungen,
tools/eerecomp.exe, tools/vurecomp.exe                                       Speicherkarten
tools/bin/clang.exe, tools/bin/lld-link.exe
include/          Header für den übersetzten Code
lib/              Import-Bibliotheken, Hilfsobjekt
game/             Port-Daten: Manifest mit Seriennummer und SHA-256, Einsprungadressen,
                  VU1-Rezept (Offsets, Längen, Prüfsummen)
cheats/, effects/, theme/, licenses/
```

Ablauf von `prepare` (Prototyp `recomp/prepare.cpp`):

1. Disc prüfen: Seriennummer und SHA-256 des Spielprogramms `SLES_540.27`. Bei Abweichung
   `wrong-input` und Ende.
2. Stempel vergleichen. Passt er, folgt sofort `Already built`.
3. Das Spielprogramm in einen Arbeitsordner unter `{data}` schreiben und mit `eerecomp` nach C++
   übersetzen (1,4 s).
4. Die 101 VU1-Mikroprogramme nach dem Rezept aus dem Spielprogramm schneiden und mit `vurecomp`
   übersetzen. Ergebnis: 168 Programme, byte-gleich mit dem heutigen Build. Ein Lauf zum Erkunden
   (explore) ist für Driver damit nicht nötig.
5. Die Kopie des Spielprogramms löschen.
6. 194 Quelldateien parallel mit clang kompilieren, mit lld-link zu `game.dll` binden.
7. Stempel schreiben, Arbeitsordner löschen.

Technisch ist `game.dll` „freistehend“ gebaut: ohne Windows SDK, ohne Visual-C++-Laufzeit und ohne
Standardbibliothek. Die wenigen Standard-Header ersetzen kleine eigene Platzhalter (`include/std`).
Die DLL bezieht 47 Funktionen und 5 Datenobjekte aus `ps2run.exe` und einige Mathefunktionen aus
`ucrtbase.dll`, die seit Windows 10 Teil des Systems ist. `ps2run.exe` ist mit statischer
C-Laufzeit gebaut und braucht daher kein „Visual C++ Redistributable“. Alle mitgelieferten
Programme und DLLs hängen nur von Systembibliotheken und voneinander ab, mit `llvm-readobj`
geprüft.

## 3. Was vorab gebaut werden kann und was aus der Disc entstehen muss

| Bestandteil | Spielfrei, vorab gebaut | Muss aus der Disc des Spielers entstehen |
|---|---|---|
| Laufzeit (EE, VU, GS, IOP, SPU2), GPU, Ton, Menü, Cheats, Mods, Speicherstände | ja, in `ps2run.exe` | |
| Übersetzer, Compiler, Linker, Header, Import-Bibliotheken | ja | |
| Port-Daten: Seriennummer, SHA-256, Einsprungadressen, VU1-Rezept, Effekt-Signaturen, Cheat-Codes | ja; das sind Zahlen über das Spiel, keine Spielbytes | |
| Übersetzter Spielcode (C++ und `game.dll`) | | ja; wird nie verteilt |
| VU1-Mikroprogramme und ihre Übersetzung | | ja, aus dem Spielprogramm geschnitten |
| Grafik, Ton, Videos, Level | | werden zur Laufzeit direkt aus dem ISO gelesen und nie extrahiert |

Geprüft: Das Paket enthält keine Datei des Spiels, kein Spielprogramm und keinen übersetzten Code.
Das Hintergrundbild des Menüs wird aus Zufallszahlen erzeugt. Das VU1-Rezept enthält nur Offsets,
Längen und FNV-Prüfsummen (12,8 KB), keine Code-Bytes.

## 4. Messungen (Windows 11 Pro, Ryzen 7 5800X 8C/16T, 32 GB RAM, RTX 2060 Super)

### Variante B: vorbereitetes Paket

| Messgröße | Wert |
|---|---|
| Paket 7z (`-mx=9`) / ZIP / entpackt | 34,9 MB / 77,6 MB / 203 MB |
| davon clang / lld-link | 113 MB / 76 MB entpackt |
| Entpacken | 1 s |
| Erststart (`prepare`), 16 Jobs | 48–51 s (vier Läufe) |
| RAM-Spitze, alle Prozesse zusammen, 16 Jobs | 2,3 GB (einzelner Prozess höchstens 203 MB) |
| 8 Jobs | 63,5 s, 1,3 GB |
| 4 Jobs | 99,0 s, 0,73 GB |
| 2 Jobs | 154,8 s, 0,42 GB |
| Zweiter Aufruf (schon gebaut) | 0,1 s |
| Plattenplatz während `prepare` | höchstens etwa 130 MB (93 MB Arbeitsdateien, 33 MB game.dll) |
| Ergebnis | `game.dll` 33,4 MB; `ps2run.exe` 4,1 MB statt 36 MB mit eingebautem Spiel |
| RAM im Spiel (Menü und Fahrt, mit Fenster) | 518 MB |

### Variante A: vollständiger Build beim Spieler (heutiger Weg)

| Messgröße | Wert |
|---|---|
| Werkzeuge auf der Platte | Visual-Studio-Build-Tools mit MSVC-STL 2,5 GB, Windows SDK 2,3 GB, LLVM 4,0 GB, dazu CMake, Ninja, Python, vcpkg mit SDL2 und wgpu-native: zusammen rund 9 GB |
| Rechte | VS Build Tools und Windows SDK: Installation mit Administratorrechten und Annahme der Microsoft-Lizenz. Beide dürfen wir nicht selbst mitliefern |
| Installationsdauer der Werkzeuge | nicht gemessen (bräuchte Administratorrechte und Systemänderungen); erfahrungsgemäß deutlich über 15 Minuten, je nach Leitung |
| CMake-Konfiguration | 10,4 s |
| Build (sauber, 16 Threads) | 64,1 s; RAM-Spitze 2,9 GB zusammen, 305 MB je Prozess |
| Erkunden im allgemeinen Fall | eine Runde von 12.000 Bildern mit VU-Interpreter etwa 14 Minuten (geschätzt aus 85 s je 1.200 Bilder); für Driver dank Rezept nicht nötig |
| Ergebnis | gleich wie B, aber ein 36-MB-Programm mit eingebautem Spiel |

### Gleichheit und Leistung

| Prüfung | Ergebnis |
|---|---|
| Übersetzter Quelltext B gegen heutigen Build | 194 Dateien, 0 Unterschiede |
| VU1-Übersetzung aus dem Rezept | byte-gleich |
| Lauf ohne Fenster, 1.200 Bilder ab Speicherstand, heutiger Build gegen B | gleiche Zykluszahl 89.654.641.495, 12 von 12 Bildern identisch, beide 29 s |
| Gleicher Lauf mit statischer C-Laufzeit und offiziellen SDL2- (2.32.10) und wgpu-native-DLLs (v29.0.1.1) | identisch, 29 s |
| Gleicher Lauf aus einem frisch entpackten Archiv in einem Ordner mit Leerzeichen und Umlaut | identisch |
| Start mit Fenster über `--menu --disc` wie durch RecompLauncher | Disc geprüft, Spiel gestartet, 50 fps (1.255 Bilder in 25 s), Neustart behält die Disc |

## 5. Erststart in einer frischen Umgebung

### Windows Sandbox (frisches Windows 11, 16.12.2026)

Windows Sandbox ist ein frisches Windows 11 Enterprise 26100 ohne jede Nachinstallation. Für den
Test war die Sandbox offline und hatte 8 GB RAM. Eingebunden waren nur das ZIP-Archiv und der
Disc-Ordner, beide schreibgeschützt.

Ausgangslage: Visual-C++-Laufzeit (`vcruntime140.dll`, `msvcp140.dll`) nicht vorhanden, ebenso
wenig clang, cl und Python.

Das Testskript entpackt das Archiv in einen Ordner mit Leerzeichen und Umlaut auf dem Desktop und
setzt die Umgebung so, wie RecompLauncher sie setzt.

| Schritt | Ergebnis |
|---|---|
| Entpacken (Windows-eigenes `Expand-Archive`) | 3,8 s |
| `prepare` | 55 s, RAM-Spitze 2,5 GB (je Prozess höchstens 204 MB), Ergebnis `Ready` |
| zweiter Aufruf | `Already built` nach 0,14 s |
| Lauf ohne Fenster, 1.200 Bilder ab Speicherstand | 89.654.641.495 Zyklen, 12 von 12 Bildern identisch mit dem heutigen Build; GPU über Vulkan (vGPU der Sandbox) |
| Start mit Fenster `--menu --disc` | Hauptmenü erscheint, Disc als SLES-54027 (PAL) geprüft, Ton über WASAPI |
| Wo geschrieben wird | nur unter `recompdata` im Spielordner; kein Ordner in `%APPDATA%` |

Damit ist gezeigt: Auf einem frischen Windows ohne Entwicklungswerkzeuge und ohne Internet reicht
das Archiv allein.

### Weitere Prüfungen auf dem Entwicklungsrechner

- Abhängigkeiten aller ausgelieferten Programme und DLLs: nur Systembibliotheken (mit
  `llvm-readobj` geprüft).
- Gefundener und behobener Fehler: Bei einem Umlaut im Pfad scheiterte `prepare`, weil die
  Werkzeuge Pfade in der ANSI-Codepage lasen. Jetzt bekommen `ps2prepare`, `eerecomp` und
  `vurecomp` wie `ps2run` ein Manifest mit UTF-8 als Codepage.

### Noch nicht geprüft

- Windows 10.
- Rechner ohne Vulkan-fähigen Treiber, z. B. eine VM ohne GPU. wgpu kann dann auf DirectX 12
  ausweichen.
- SmartScreen beim Start einer aus dem Internet geladenen, unsignierten Datei. Die Sandbox war
  offline, und die Datei trug keine Herkunftsmarkierung aus dem Internet („Mark of the Web“).
- Reaktion verschiedener Virenscanner.

## 6. Vor- und Nachteile

**Variante B (vorbereitetes Paket)**

Vorteile:

- Keine Installation, keine Administratorrechte, keine Microsoft-Lizenzfragen beim Spieler.
- Gut eine Minute bis spielbar, ein Download von 35 MB.
- Ergebnis bitgenau wie unser getesteter Build, gleiche Leistung.
- Passt direkt auf `prepare`/`start`/`RECOMPLAUNCHER_DATA`.
- Updates des Frameworks brauchen nur ein neues Paket; `prepare` baut nach dem Update automatisch
  neu (Stempel enthält die Paketversion).

Nachteile:

- Das Paket bindet clang und lld-link mit ein (189 MB entpackt). Antivirenprogramme könnten ein
  Programm, das zur Laufzeit eine DLL erzeugt und lädt, misstrauisch betrachten.
- Programm, Header und Import-Bibliotheken müssen genau zusammenpassen. Das ist sichergestellt,
  weil sie immer gemeinsam ausgeliefert werden.
- Die DLL importiert aus einem festen Programmnamen. Benennt jemand die exe um, startet das Spiel
  nicht; der Name wird beim Bau festgelegt (z. B. `DriverPL.exe`).
- Funktioniert nur für genau das Spielprogramm, für das die Port-Daten erstellt wurden. Andere
  Versionen werden mit einer klaren Meldung abgelehnt; US-Spielstände lassen sich mit dem
  vorhandenen Konverter weiter nutzen.
- Im allgemeinen Fall (neue Spiele ohne fertiges Rezept) braucht es einmalig unsere Erkundungsläufe;
  beim Spieler bleibt es bei der Übersetzung.

**Variante A (Vollbuild beim Spieler)**

Vorteile:

- Kein Compiler im Paket, nur Quelltext und Skripte.
- Spieler können am Code selbst ändern.

Nachteile:

- Etwa 9 GB Werkzeuge, darunter Microsoft-Komponenten, die nur der Spieler selbst mit
  Administratorrechten installieren darf.
- Fehleranfällig: Versionen von SDK, vcpkg und Treibern, Pfade, Python.
- RecompLauncher erlaubt kein separates Installationsprogramm. Die Werkzeug-Installation müsste der
  Spieler vorher selbst erledigen; das widerspricht dem Ziel „herunterladen und spielen“.

## 7. Linux und Steam Deck

### Linux-Paket (Prototyp, 16.12.2026)

Unter Linux funktioniert dasselbe Prinzip. Beim Spieler entsteht `game.so` statt `game.dll`. Gebaut
und getestet wurde in WSL mit Ubuntu 24.04.

Aufbau des Pakets:

- `ps2run`, `ps2prepare`;
- `tools/eerecomp`, `tools/vurecomp`;
- `tools/bin/clang` und `tools/bin/ld.lld` aus dem offiziellen LLVM-Release 23.1.7, also dieselbe
  Version wie unter Windows;
- Header, ein Hilfsobjekt, Port-Daten, Lizenzen;
- das Startskript `start.sh` für den Start ohne Launcher (`./start.sh /pfad/zur/disc.iso`).

Schnittstelle: `ps2run` exportiert genau die 49 Symbole, die auch die Windows-Fassung über
`ps2host.def` bereitstellt (`gamedll/ps2host.dynlist`). Das Linker-Skript `gamedll/ps2host.ld`
zieht sie aus der Laufzeitbibliothek, auch wo das Programm sie selbst nicht aufruft. `game.so`
selbst exportiert nur die beiden Einstiegsfunktionen.

| Messgröße | Wert |
|---|---|
| Paket `tar.xz` / entpackt | 99,2 MB / 393 MB (clang 246 MB, ld.lld 145 MB) |
| Entpacken | 5,5–6,3 s |
| Erststart (`prepare`), 16 Threads | 46–49 s, RAM-Spitze 1,9–2,0 GB (je Prozess höchstens 164 MB) |
| Zweiter Aufruf | `Already built` nach 35 ms |
| Ergebnis | `game.so` 34,4 MB |
| Falsche Disc / keine ISO-Datei | `wrong-input game …`, Exit-Code 2 |
| Vergleichslauf ohne Fenster, 1.200 Bilder ab Speicherstand | 89.654.641.495 Zyklen wie unter Windows; 12 von 12 Bildern identisch mit dem Linux-Build mit eingebautem Spiel |
| Start mit Fenster (WSLg) über `--menu --disc` mit `RECOMPLAUNCHER_DATA` | Menü erscheint, Disc geprüft, alles Geschriebene unter `recompdata` |
| Ordner mit Leerzeichen und Umlaut | funktioniert, nach einer Korrektur (unten) |

Die Bilder unter Linux unterscheiden sich von denen unter Windows, weil WSL in Software rendert
(llvmpipe) statt auf der NVIDIA-Karte. Die Zykluszahl ist gleich; die Spiellogik läuft also
identisch.

Dabei gefunden und behoben:

- Ein Leerzeichen im Pfad brach den Linker-Aufruf. `prepare` setzt die Pfade aus den Flag-Dateien
  des Pakets jetzt selbst in Anführungszeichen, unter Windows und Linux gleich.
- Die Platzhalter-Header legten 64-Bit-Typen fest auf `long long`. Unter Linux heißen sie in der
  Laufzeit `long`, die Funktionsnamen hätten also nicht gepasst. Die Header nehmen jetzt die
  Typen, die der Compiler für das Zielsystem vorgibt. Windows bleibt dabei unverändert; der
  Vergleichslauf ist erneut identisch.

Abhängigkeiten des Pakets vom System:

- Die C++-Laufzeit ist in `ps2run`, `ps2prepare` und den Übersetzern fest eingebaut.
- Aus dem System kommen nur glibc, libm, libz (für clang und lld) sowie für das Spiel SDL2 und die
  üblichen Grafik- und Tonbibliotheken. Auf SteamOS sind sie vorhanden.
- `wgpu-native` ist fest eingebaut.

### Offene Punkte für Linux

1. **glibc-Version.** Unsere Programme verlangen glibc 2.39, weil sie unter Ubuntu 24.04 gebaut
   sind; clang und lld aus dem LLVM-Release verlangen 2.34.
   - SteamOS (glibc 2.41) und aktuelle Distributionen reichen.
   - Ubuntu 22.04 (2.35) und die Steam Runtime „sniper“ (2.31) reichen nicht.

   Abhilfe: das Paket in einer älteren Umgebung bauen, z. B. Ubuntu 22.04 oder das SDK von
   „sniper“. Für „sniper“ selbst bräuchte auch clang einen eigenen Build gegen glibc 2.31.
2. **Test auf dem Steam Deck.** Noch nicht durchgeführt.
3. **Größe.** Das LLVM-Release ist für alle Zielarchitekturen gebaut. Ein clang/lld nur für x86-64
   wäre deutlich kleiner.
4. **SDL2** kommt aus dem System, wie beim bisherigen Deck-Paket. Für Distributionen ohne SDL2
   müsste es mitgeliefert werden (zlib-Lizenz, unproblematisch).
5. **Alternative Proton.** Das Windows-Paket über Proton bleibt eine Rückfallebene. Es ist nicht
   getestet.

## 8. Lizenzen und rechtliche Unsicherheiten

| Komponente | Lizenz | Pflichten im Paket |
|---|---|---|
| PS2-Recomp-Framework | MIT | Lizenztext beilegen (im Prototyp unter `licenses/`) |
| recomp-ui | MIT | Lizenztext |
| Dear ImGui | MIT | Lizenztext |
| nlohmann/json | MIT | Lizenztext |
| nativefiledialog | zlib | Lizenztext |
| stb | Public Domain / MIT | Lizenztext |
| Schrift Inter | SIL OFL 1.1 | Lizenztext; die Schrift darf nicht allein verkauft werden |
| SDL2 2.32.10 (offizielle DLL) | zlib | Lizenztext |
| wgpu-native v29.0.1.1 (offizielle DLL) | MIT oder Apache-2.0 (Header BSD-3) | Lizenztexte; **offen:** die DLL enthält viele Rust-Bibliotheken; deren vollständige Liste (z. B. mit cargo-about) fehlt noch |
| LLVM clang 23.1.7, lld-link | Apache-2.0 mit LLVM-Ausnahme | Lizenztext (im Prototyp beigelegt) |
| `ucrtbase.dll` | Teil von Windows | wird nicht mitgeliefert |
| Driver-Port-Repository (Port-Daten, Skripte, Cheats, Effekte, Theme) | **noch keine Lizenz** | Vor einer Veröffentlichung eine Lizenz wählen, z. B. MIT |

Nicht ausgeliefert werden Visual-Studio-Bibliotheken, das Windows SDK und vcpkg-Builds. Durch die
statische C-Laufzeit steckt allerdings Code aus der Microsoft-Laufzeit in `ps2run.exe`.

Verbleibende Unsicherheiten (keine Rechtsberatung):

1. **Statische Microsoft-C-Laufzeit.** Die Lizenz von Visual Studio Community erlaubt das
   Verteilen von Programmen, die damit gebaut wurden, unter Bedingungen; Community ist für
   Organisationen eingeschränkt. Alternativ ließe sich die Laufzeit-DLL über das offizielle
   „Redistributable“ voraussetzen (verlangt dann eine Installation beim Spieler) oder ganz auf
   MinGW/LLVM-libc++ umstellen. Vor einem Release prüfen.
2. **Übersetzung beim Spieler.** Der Spieler erzeugt aus seiner eigenen Kopie eine Übersetzung für
   den privaten Gebrauch. In Deutschland betreffen das §69c UrhG (Umarbeitung, an sich
   zustimmungspflichtig) und §69d (Handlungen, die für die bestimmungsgemäße Benutzung durch den
   Berechtigten nötig sind). Ob ein Recompiler darunter fällt, ist nicht abschließend geklärt. Das
   Modell entspricht aber dem, was Emulatoren und RecompLauncher-Projekte wie LostOdysseyRecomp tun.
   Wir verteilen weder Spielbytes noch Übersetzungen.
3. **Port-Daten.** Adressen, Prüfsummen, Offsets, Effekt-Signaturen und Cheat-Codes sind Fakten
   über das Spiel, keine schöpferische Ausdrucksform; das Risiko schätze ich als gering ein.
4. **Marke.** „Driver“ ist eine Marke des Rechteinhabers. Name und Logo im Programm und im
   Launcher nur beschreibend verwenden („für Driver: Parallel Lines“), kein Original-Logo
   mitliefern.
5. **Signatur und Antivirus.** Kein rechtliches, aber ein praktisches Risiko: unsignierte Programme
   lösen SmartScreen-Warnungen aus; eine Code-Signatur kostet Geld.

## 9. Empfehlung und nächste Schritte

Variante B weiterverfolgen. Sie erfüllt alle Anforderungen: keine Spieldaten oder Übersetzungen im
Release, keine Werkzeuge beim Spieler, rund eine Minute bis spielbar, bitgenau gleiches Ergebnis.

Vorschlag für die nächsten Schritte, jeweils nach Freigabe:

1. Erledigt: Test auf frischem Windows in Windows Sandbox (Abschnitt 5). Offen bleiben Windows 10
   und SmartScreen mit einer aus dem Internet geladenen Datei.
2. Kurzer Versuch auf dem Steam Deck: Windows-Paket über Proton (prepare und Start).
3. Prototyp zur festen Funktion ausbauen:
   - Paket-Skript ins Repository;
   - Programmname `DriverPL.exe`;
   - `--jobs` automatisch nach freiem RAM wählen;
   - Fortschrittstexte auf Deutsch und Englisch;
   - Größe senken: clang nur mit x86-Ziel, geschätzt −40 %.
4. Linux-Paket: Prototyp fertig (Abschnitt 7). Offen sind ein Build gegen eine ältere glibc und
   ein Test auf dem Deck.
5. Lizenzliste für wgpu-native vervollständigen, Lizenz für das Driver-Repository festlegen, Frage
   der C-Laufzeit klären.
6. Erst danach: `recomplauncher.json` gegen das Schema prüfen, Release und Einreichung, alles nur
   mit ausdrücklicher Freigabe.

## Anhang: Prototyp im Framework

Alle Änderungen sind hinter Schaltern versteckt, die standardmäßig aus sind
(`PS2_GAME_DLL_HOST` in CMake, `PS2_GAME_DLL` beim Übersetzen). Ausnahme sind zwei kleine
Startoptionen für Launcher, die nur wirken, wenn man sie benutzt: `--disc` nach `--menu` und die
Umgebungsvariable `RECOMPLAUNCHER_DATA`.

Die bestehenden Builds sind unverändert. Alle fünf vorhandenen Windows-Builds wurden neu gebaut
und geprüft:

| Test | Ergebnis |
|---|---|
| Wild Wild Racing, Bildvergleich | 55 von 55 Bildern gleich, 54.087.275.172 Zyklen |
| Driver, Bildvergleich | 60 von 60 Bildern gleich, 70.780.523.037 Zyklen |
| ctest unter Windows | 8 von 10; `gt3_state` und `gt3_core` schlagen wie bisher fehl |
| Linux (WSL), ctest | 9 von 10; `gt3_state` schlägt wie bisher fehl |
| Linux, Zyklen nach 1.500 Bildern | 7.390.676.414 (WWR) und 8.847.417.699 (Driver mit Diagnose), wie bisher |

| Datei | Zweck |
|---|---|
| `host/game_dll.cpp`, `host/game_dll.hpp` | Spielcode aus `game.dll` laden; `--prepare` an `ps2prepare` weitergeben |
| `recomp/prepare.cpp` | der Erststart (`ps2prepare`) |
| `gamedll/` | Platzhalter-Header, Exportliste `ps2host.def`, Importlisten für ucrtbase und ntdll, kleines Hilfsobjekt |
| `runtime/include/ps2/memory.hpp` | Datenobjekte als `dllimport` im DLL-Build |
| `runtime/include/ps2/vu_ops.hpp` | Analysefunktionen im DLL-Build ausgeblendet |
| `host/app/paths.cpp` | Speicherort unter `RECOMPLAUNCHER_DATA` |
| `host/app/app.cpp`, `app.hpp`, `host/main.cpp` | `--menu --disc <image>` |
| `CMakeLists.txt` | Schalter `PS2_GAME_DLL_HOST`, Ziel `ps2prepare`, UTF-8-Manifest für die Werkzeuge (Windows), Exportliste und fest eingebaute C++-Laufzeit (Linux) |
| `gamedll/ps2host.dynlist`, `gamedll/ps2host.ld` | Schnittstelle von `ps2run` zu `game.so` unter Linux |
| `scripts/recomplauncher/make-kit-windows.sh`, `make-kit-linux.sh` | stellen den spielfreien Release-Ordner aus einem Host-Build und dem Port-Repository zusammen |
| `scripts/recomplauncher/vurecipe.py` | schreibt aus aufgezeichneten VU1-Programmen das Rezept (nur Offsets, Längen, Prüfsummen) |
| `scripts/recomplauncher/sandbox/` | Erststart-Test in Windows Sandbox (Vorlage) und `measure.ps1` für Zeit und RAM |

Die Port-Daten von Driver (`port/manifest.json`, `port/vu1.recipe`, `port/dynamic.txt`) liegen im
Driver-Repository.
