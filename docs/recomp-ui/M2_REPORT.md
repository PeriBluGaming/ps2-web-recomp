# recomp-ui-Integration – Ergebnisbericht M2

Stand: 2026-12-11 · Branch `feature/recomp-ui-integration` · Referenzspiel: Wild Wild Racing (USA)

Meilenstein M2: Das Spiel lässt sich sicher anhalten und fortsetzen, und das letzte Spielbild bleibt sichtbar. Dieser Bericht beschreibt Vorarbeiten, Architektur, Implementierung, Tests, Performance und offene Punkte. M3 und spätere Meilensteine wurden nicht begonnen.

---

## 1. Ergebnis in Kürze

- **M0 und M1 sind gesichert.** Es gibt vier lokale Commits auf `feature/recomp-ui-integration`. Der Pre-Push-Guard findet darin nichts. `feature/native-windows-support` ist unverändert. Es wurde nichts gepusht.
- **ImGui ist ein Git-Submodule** mit festem Commit (Tag `v1.91.9b`). Die beiden Kompatibilitätspatches werden getrennt verwaltet und beim Konfigurieren angewendet. Der Pre-Push-Guard braucht keine Ausnahme und ist unverändert.
- **Der Pause-Mechanismus gehört zur Runtime, nicht zur UI.** Die Emulation hält an derselben Sicherungsstelle an, die auch die Savestates benutzen. Das Spiel ist nach jeder Pause exakt im selben Zustand: Frame und Zyklus vor und nach jeder Pause sind identisch. Viele Pausen ändern auch den weiteren Verlauf nicht (gleiche Zykluszahl wie ohne Pause).
- **Während der Pause** zeigt das Fenster das letzte vollständige Spielbild. Es wird mit 60 Hz über denselben wgpu-Renderer, dasselbe Device und dieselbe Queue neu dargestellt. Menü, Tastatur, Resize, Vollbild und Schließen funktionieren weiter.
- **Audio** wird in 5 ms aus- und nach der Pause wieder eingeblendet. In den Dauertests im Rennen waren 120 von 120 Übergängen in beiden Richtungen frei von Sprüngen. Es gibt keine beschleunigte Wiedergabe.
- **Getestet** wurde mit über 500 Pause/Resume-Zyklen im Endstand (über 1500 während der Entwicklung) auf Vulkan und DirectX 12, mit GPU-Validierung. Dabei gab es keine Validierungsfehler, keine Speicherlecks und keinen Performanceverlust. Headless-Builds verhalten sich bitgenau wie vorher.
- **Zwei bekannte offene Probleme** werden später separat untersucht (Abschnitt 13.1): gelegentliche Audio-Unterläufe, die es schon vor M2 gab, und sporadische Performance-Einbrüche mit unbekannter Ursache. Weitere Einschränkungen stehen in Abschnitt 13.2.
- **M2 ist gesichert** in vier lokalen Commits (Abschnitt 2.3), ohne Push.

---

## 2. Sicherung von M0 und M1

### 2.1 Commits

| Commit | Inhalt |
|---|---|
| `0b3245f` | Runtime-Schnittstellen: `gpu_handles()`, `set_present_overlay()`, `PS2_GPU_VALIDATION` |
| `03ee8d9` | ImGui als Submodule (`third_party/imgui` @ `v1.91.9b`) und die Teilkopie von recomp-ui (`third_party/recomp-ui`, Commit `0e41fc2`) |
| `02f5810` | Das optionale Modul `ui/` (ps2ui), die CMake-Option `PS2_UI` und die Eingabeführung im Host |
| `2daffee` | Machbarkeitsstudie und M0/M1-Bericht |

### 2.2 Prüfungen

| Prüfung | Ergebnis |
|---|---|
| Git-Identität | repo-lokal auf die für den Fork vorgesehene PeriBluGaming-Identität gesetzt; alle vier Commits tragen sie |
| Pre-Push-Guard, `--audit 25712de..HEAD` | 4 Commits, 29 Blobs, **keine Funde** |
| Private Pfade, Adressen, Spieldaten in den committeten Dateien | keine (gezielte Suche nach Laufwerkspfaden, Benutzerordnern, Mailadressen und Projektnamen anderer lokaler Projekte) |
| Dateien in den Commits | nur Quelltext und Dokumentation, keine Binärdateien, größte Datei 67 KB |
| `feature/native-windows-support` | unverändert auf `25712de` |
| Push / Pull Request | keine |

### 2.3 Sicherung von M2

Nach der Freigabe wurden die M2-Änderungen in vier lokalen Commits gesichert, ebenfalls mit der PeriBluGaming-Identität:

| Commit | Inhalt |
|---|---|
| `11cbd6a` | Runtime: Pause-Halter, Anhalten an der Sicherungsstelle, `present_paused_frame()` |
| `4fe7eaa` | Host: Neudarstellung während der Pause, Audio-Ringpuffer mit Blenden, Eingabesperre, `PS2_PAUSE_TEST`, `PS2_AUDIO_RECORD` |
| `c464d2a` | ps2ui: Das Menü pausiert, F11 geht durch, README |
| (dieser Bericht) | `docs/recomp-ui/M2_REPORT.md` |

Jeder Zwischenstand wurde einzeln gebaut, unter Windows mit und ohne UI, jeweils ohne Warnungen. Der Pre-Push-Guard prüft auch diese Commits ohne Funde (`--audit 25712de..HEAD`). Er blieb unverändert. Fünf Dateien, die im Arbeitsverzeichnis nur durch CRLF-Zeilenenden abwichen (`.gitignore` und vier Berichte), wurden auf den LF-Stand des Repositories zurückgesetzt und sind nicht Teil der Commits.

---

## 3. ImGui-Abhängigkeit

| Frage | Ergebnis |
|---|---|
| Submodule mit festem Commit möglich? | Ja: `third_party/imgui` → `https://github.com/ocornut/imgui.git`, Commit `f5befd2` (Tag `v1.91.9b`) |
| Patches getrennt verwaltbar? | Ja: `ui/cmake/imgui_wgpu_patch.cmake` liest `backends/imgui_impl_wgpu.cpp` aus dem Submodule und ersetzt zwei Stellen. Jede muss genau einmal vorkommen, sonst bricht CMake mit einer Fehlermeldung ab. Das Ergebnis landet im Build-Ordner; das Submodule bleibt unverändert. |
| Ergebnis identisch mit M1? | Ja: Die gepatchte Datei ist bis auf Zeilenenden identisch mit der M1-Kopie |
| Pre-Push-Guard | **Keine Ausnahme nötig, Guard unverändert.** Er prüft die Objekte unseres Repositories (`rev-list --objects`). Ein Submodule ist dort nur ein Verweis auf einen Commit, die ImGui-Quellen selbst werden nicht übertragen. |

Entfernt wurden die frühere Kopie `third_party/imgui-wgpu/` und die mitkopierte ImGui-Version unter `third_party/recomp-ui/src/third_party/imgui/`. Nach dem Klonen braucht ein Build jetzt einmal `git submodule update --init third_party/imgui`. Fehlt das Submodule, bricht CMake mit einer klaren Meldung ab.

---

## 4. Architektur des Pause-Mechanismus

### 4.1 Grundidee

Die Pause ist eine Funktion der Runtime (`ps2/system.hpp`) und damit für jedes PS2-Recomp-Projekt nutzbar, mit und ohne UI:

```cpp
enum PauseHolder : std::uint32_t { pause_menu = 1u << 0, pause_host = 1u << 1, pause_test = 1u << 2 };
enum class PauseState { running, pausing, paused };
void request_pause(std::uint32_t holder);
void resume(std::uint32_t holder);
PauseState pause_state();
bool present_paused_frame();

struct Options {
    ...
    std::function<void(bool paused)> on_pause;   // Emulations-Thread: angehalten / geht weiter
    std::function<void()> while_paused;           // für Hosts ohne eigenen Präsentations-Thread
};
```

**Halter statt eines einzelnen Flags.** Jeder Aufrufer hält die Pause mit einem eigenen Bit. `resume()` löst nur dieses Bit; das Spiel läuft erst weiter, wenn niemand mehr hält. Ein Beispiel aus den Tests: Eine automatische Pause endet, während das Menü offen ist. Das Spiel bleibt dann angehalten, bis das Menü geschlossen wird. Mit nur einem Flag wäre es weitergelaufen.

### 4.2 Die Sicherungsstelle

Grundlage ist die vorhandene Synchronisation der Savestates:

1. `request_pause()` setzt das Bit. `preempt()` prüft es zusammen mit `g_halted`, `g_state_request` und `g_state_operation`. Der rekompilierte Code springt am nächsten Blockende zurück in die `run()`-Schleife, so wie bei einem Savestate.
2. Am Anfang der `run()`-Schleife – gleich nach der Savestate-Bearbeitung – ruft die Runtime `park()` auf:
   - `on_pause(true)`: Der Host blendet den Ton aus, denn EE und IOP erzeugen ab hier keine Samples mehr.
   - `sync_vu_thread()`: der vorhandene VU-Fence der Savestates. Der VU-Thread hat alles abgearbeitet und seine Ergebnisse an den Renderer weitergegeben.
   - Zustand `paused`; danach wartet der Emulations-Thread auf einer Condition Variable (alle 100 ms zusätzlich zur Sicherheit).
3. `resume()` löst das Bit und weckt den Thread. `on_pause(false)` lässt den Host den Ton wieder einblenden und den Frame-Takt neu starten, danach läuft die Schleife normal weiter.

### 4.3 Was die Pause garantiert

| Anforderung | Umsetzung |
|---|---|
| EE angehalten | Der Emulations-Thread wartet in `park()`; dort ist kein Block halb ausgeführt |
| IOP angehalten | Der IOP läuft synchron im Emulations-Thread und hält damit automatisch mit an |
| VU angehalten | `sync_vu_thread()` leert die VU-Warteschlange; danach kommt keine neue Arbeit mehr nach |
| Emulierte Timer und Spielzeit | Alle Timer, Vblank-, DMA- und Interrupt-Ereignisse hängen an der emulierten Zykluszahl. Sie steigt in der Pause nicht. Nachgewiesen: Frame und Zyklus sind vor und nach jeder Pause identisch. |
| DMA- und Interrupt-Zustände | Die Sicherungsstelle liegt zwischen zwei Blöcken. Laufende DMA-Transfers und anstehende Interrupts sind Ereignisse auf der Zyklus-Zeitachse und werden nach der Pause unverändert fortgesetzt. Nachgewiesen: Der Spielverlauf endet mit und ohne Pausen bei derselben Zykluszahl (Abschnitt 10.3). |
| Ausstehende GPU-Arbeit | Der Hauptthread arbeitet erst die Render-Warteschlange vollständig ab, einschließlich eines noch ausstehenden Bildes. Erst wenn sie leer ist, zeigt er das letzte Bild erneut. |
| Keine Deadlocks | Der Emulations-Thread hält beim Warten nur die Pause-Mutex. Hauptthread und VU-Thread brauchen sie nicht. `halt()` weckt einen pausierten Thread. |
| Beenden während der Pause | `SDL_QUIT` → `ps2::halt()` → Wecken → `run()` endet. Der Ton bleibt dabei ausgeblendet. |

`g_halted` ist jetzt `std::atomic<bool>`. Der Hauptthread setzt ihn beim Schließen des Fensters, und der pausierte Thread muss das zuverlässig sehen. Vorher war das ein einfaches `bool`, das schon vor M2 von zwei Threads benutzt wurde.

### 4.4 Wer pausiert

- **ps2ui**: Das recomp-ui-Menü pausiert beim Öffnen (`pause_menu`) und setzt beim Schließen fort, sei es über „Resume game“, Escape auf oberster Ebene oder F2. Dafür nutzt der Adapter das Callback `visibility_changed` von recomp-ui, das bei jedem Öffnen und Schließen aufgerufen wird. recomp-ui selbst pausiert nichts.
- **Testschalter** `PS2_PAUSE_TEST=<Lauf ms>,<Pause ms>,<Zyklen>[,<erste Pause nach ms>]` (`pause_test`): pausiert automatisch, auch in Builds ohne UI.
- `pause_host` ist für den Host reserviert und wird noch nicht genutzt.
- Das F1-Testpanel aus M1 pausiert nicht.

---

## 5. Implementierung

| Datei | Änderung |
|---|---|
| `runtime/include/ps2/system.hpp` | Pause-API, `on_pause`, `while_paused`, `present_paused_frame()` |
| `runtime/src/system.cpp` | Halter-Bits, Zustand, `park()`, Prüfung in `preempt()` und `run()`, `halt()` weckt, `g_halted` atomar |
| `runtime/src/gs/gpu/gpu.cpp` | `present_again()`, Speicherung der letzten Blit-Parameter, `submit()` optional ohne Blit |
| `runtime/src/gs/gs.cpp/.hpp`, `gpu.hpp` | Durchreichen von `present_again()` |
| `host/window.cpp` | Audio-Ringpuffer mit Ein- und Ausblendung, `on_pause`, Neudarstellung in der Pause, Eingabesperre, `PS2_PAUSE_TEST`, `PS2_AUDIO_RECORD`, Ein-Thread-Modus |
| `ui/src/ps2ui.cpp`, `recomp_adapter.*` | Menü ↔ Pause, F11 geht am offenen Menü vorbei an den Host |
| `ui/README.md` | Pause, neue Schalter |

Umfang: 10 Dateien, +323 / −25 Zeilen. Es wurde kein Code aus fremden Projekten übernommen, auch nicht aus nichtkommerziell lizenzierten.

---

## 6. Rendering während der Pause

- `present()` speichert bei jedem Bild seine acht Blit-Parameter: Feldgröße, aktuelles und vorheriges Halbbild, Deinterlace-Mischung, Viewport, Videooptionen.
- `present_again()` schreibt diese Parameter erneut. Dabei rechnet es den Viewport für die aktuelle Fenstergröße neu, holt sich eine Surface-Textur und führt denselben Render-Pass aus: Blit, dann Overlay.
  - Es gibt keinen neuen Display-Compute, und der Halbbildzähler `g_field` bleibt unverändert. Das nächste echte Bild nach der Pause geht also genau so weiter, als hätte es die Pause nicht gegeben.
  - Liegt noch kein Bild vor (Pause sofort nach dem Start), wird nur gelöscht und das Overlay gezeichnet.
- Gezeigt wird immer das letzte *vollständige* Bild. Zeichenbefehle für das nächste, noch unfertige Bild verändern den GS-Speicher, aber nicht die angezeigten Halbbilder. Erst ein Display-Schritt (`kDisplay`) holt neue Inhalte, und den gibt es in der Pause nicht.
- Der Takt beträgt 60 Hz mit festem Raster. Gemessen wurden 600 bzw. 601 Bilder pro 10 s.
- Alles läuft im Hauptthread, wie bisher die Präsentation, mit demselben Fenster, Device, derselben Queue und Surface. Resize und Vollbild konfigurieren die Surface im selben Thread neu.
- Ohne GPU-Präsentation (SDL-Renderer) wird die letzte SDL-Textur erneut gezeigt.
- Im Ein-Thread-Modus (`PS2_ONE_THREAD`) übernimmt `while_paused` diese Aufgabe im Emulations-Thread: Ereignisse verarbeiten, neu darstellen, warten.

---

## 7. Audio

Der Host gab den Ton bisher mit `SDL_QueueAudio` aus. Eine solche Queue lässt sich nicht ausblenden. Deshalb gibt es jetzt einen eigenen Ringpuffer mit Audio-Callback (`host/window.cpp`). Er hat dieselben Grenzen wie vorher: Verwerfen über 500 ms, Pacing auf 80 ms.

| Situation | Verhalten |
|---|---|
| Pause beginnt | Der Callback blendet über 5 ms aus. Ist weniger als 5 ms gepuffert, blendet er über den Rest aus. Danach gibt er Stille aus und behält den übrigen Puffer. |
| Pause endet | Der Callback wartet still, bis wieder 64 ms gepuffert sind (höchstens 150 ms), und blendet dann über 5 ms ein. Der Puffer wird so nicht leer, während die Emulation wieder anläuft. |
| Sehr kurze Pause | Läuft die Ausblendung noch, wird sofort wieder eingeblendet, ohne Lücke. |
| Beenden während der Pause | Der Ton wird nicht wieder eingeblendet, und das Programm endet still. |
| Beschleunigte Wiedergabe | Ausgeschlossen: Das Tempo folgt dem Audiogerät (Pacing auf 80 ms Puffer), nicht der Uhr. Ohne Audiogerät setzt `on_pause(false)` den 60-Hz-Takt zurück, statt die Pause aufzuholen. |

Zur Messung schreibt `PS2_AUDIO_RECORD` das tatsächlich ausgegebene Signal mit (Abschnitt 10.4).

---

## 8. Eingaben

- **Menü offen**: Wie in M1 gehen Tastatur und Controller ans Menü und nicht ans Spiel. F11 wird jetzt an den Host durchgereicht (Vollbild).
- **Pause**: Der Host liest keine Pads mehr aus (`poll_port` wird übersprungen). Jede Taste und jeder Controller-Knopf, der während der Pause gedrückt wird, gilt als „UI-eigen“ und erreicht das Spiel erst nach dem Loslassen. Das gilt auch dann, wenn das Spiel inzwischen weiterläuft, also etwa für Enter auf „Resume game“.
- Tasten, die schon vor der Pause gedrückt waren und danach weiter gehalten werden, sind gewollte Spielereingaben und kommen nach dem Fortsetzen an.
- Mausklicks waren nie Spielereingaben.

---

## 9. Beenden

Fenster schließen während der Pause: `SDL_QUIT` → `halt()` → Pause endet → `run()` endet → UI-Shutdown → `SDL_Quit`. Gemessen vergehen 0,35–0,64 s vom Schließen bis zum Prozessende, auf Vulkan wie DX12. Danach sind die wgpu-Objekte wieder auf dem Stand vor der UI.

---

## 10. Tests

Testumgebung: Windows 11 Pro, AMD Ryzen 7 5800X, Energieplan „Höchstleistung“. Gespielt wurde Wild Wild Racing (USA), gesteuert über die vorhandenen `--press`-Eingaben (Start, dann Cross bis ins Rennen). Fenstertests liefen über Tastennachrichten an das Fenster ohne Mausbewegung, Screenshots über `PrintWindow`. Die Logs liegen unter `logs/recomp-ui/m2-*` und werden nicht committet.

### 10.1 Übersicht

| Test | Ergebnis |
|---|---|
| Pause im Hauptmenü des Spiels | ✅ Titelbild (Frame 3005), Hauptmenü (3257), Fahrzeugwahl (3506, 3762); jeweils Frame und Zyklus unverändert |
| Pause im Intro-Video (IPU/MPEG) | ✅ Frame 1448 und 2628 |
| Pause während eines Rennens | ✅ 20-s-Pause und 10 Kurzpausen, Vulkan und DX12 |
| Stillstand des Rundentimers | ✅ Vulkan: 00:58.299 kurz vor, 00:58.665 kurz nach der 20-s-Pause, 01:00.482 zwei Sekunden später. DX12: 00:55.149 → 00:55.499. Die Differenz entspricht der Laufzeit außerhalb der Pause (0,2 s vor und 0,15 s nach der Pause). |
| Stillstand der Spielsimulation | ✅ Bei allen Pausen sind Frame und Zyklus vor und nach der Pause gleich. Zwei Screenshots aus derselben Pause (2 s und 18 s nach Beginn) sind pixelgleich, auf Vulkan und DX12. |
| Fortsetzen nach kurzen und längeren Pausen | ✅ 1 ms, 300 ms, 700 ms, 2 s, 4 s, 6 s, 15 s, 20 s |
| ≥ 100 automatisierte Zyklen | ✅ im Endstand 4 × 120 Zyklen (Vulkan im Rennen, Vulkan ab Boot, DX12 im Rennen, ohne UI im Rennen), dazu 20 Zyklen im Ein-Thread-Modus; während der Entwicklung über zehn weitere Läufe mit 120 Zyklen |
| Pause während aktiver Audioausgabe | ✅ messtechnisch (Abschnitt 10.4); ⚠️ Anhören **ungetestet** |
| Keine unerwünschten Eingaben nach dem Fortsetzen | ✅ Mit `PS2_UI_TRACE` erreichte nach keinem Fortsetzen eine Taste das Pad, auch nicht Enter auf „Resume game“ |
| Resize während der Pause | ✅ 960×720 → 1584×961 → 944×681, Bild und Menü korrekt skaliert |
| Vollbildwechsel während der Pause | ✅ nach einer Korrektur (Abschnitt 14): 1920×1080 und zurück |
| Sauberes Beenden während der Pause | ✅ 0,35–0,64 s, Ton bleibt aus, Ressourcen freigegeben |
| Menü-Navigation während der Pause | ✅ Abschnitte wechseln, Enter, Escape, F2 |
| Mehrere Pause-Halter | ✅ Menü offen, automatische Pause endet → Spiel bleibt angehalten, bis das Menü geschlossen wird |
| Ein-Thread-Modus (`PS2_ONE_THREAD`) | ✅ 20 Zyklen, UI wird in der Pause mit 60 Hz weiter gezeichnet |
| Vulkan | ✅ |
| DirectX 12 | ✅ |
| GPU-Validierungsfehler | ✅ 0 (DX12 mit D3D12-Debug-Layer). Vulkan: wgpu-Validierung ohne Fehler; die Khronos-Validierungsschichten sind nicht installiert, die vollständige Vulkan-Validierung ist daher **ungetestet**. Einzige Meldung: eine bekannte Loader-Warnung zu einer fremden Overlay-Schicht |
| Ressourcen, Speicherlecks | ✅ wgpu-Objekte nach dem Shutdown wie vor der UI; Arbeitsspeicher während 120 Zyklen flach (609 → 610 MB, 778 → 779 MB) und während einer 20-s-Pause konstant |
| Performance vor/nach | ✅ unverändert (Abschnitt 11) |
| Windows-Build mit/ohne UI | ✅ 0 Warnungen |
| Linux-Regressionsbuild mit/ohne UI | ✅ WSL Ubuntu 24.04, clang 18, 0 Warnungen |
| Headless unverändert | ✅ bitgenau (Abschnitt 10.3) |
| `ctest` Windows | 4 von 6, wie vor M2 (`gt3_state` scheitert schon im Upstream, `gt3_core` braucht eine Bash-Umgebung) |
| `ctest` Linux | 5 von 6, wie vor M2 (`gt3_state`) |

### 10.2 Ungetestet – bitte persönlich prüfen

| Prüfung | Warum ungetestet |
|---|---|
| Audio mit dem Ohr: Knacksen, Aussetzer, Tempo nach dem Fortsetzen | nur messtechnisch geprüft |
| Gamecontroller: Menü steuern, gehaltene Knöpfe nach dem Fortsetzen | kein Controller angeschlossen |
| Echte Mausbedienung im Menü während der Pause | Tests ohne Mausbewegung, um den Cursor nicht zu verstellen |
| Vollbild auf einem anderen Monitor, HiDPI-Skalierung | ein Monitor, 100 % |
| Vulkan mit Khronos-Validierungsschichten | Vulkan SDK nicht installiert |
| Web-Build (`ps2web`) | kein Emscripten vorhanden; der Web-Host ruft die Pause nicht auf, die Runtime-Änderungen kompilieren dort ungeprüft |
| macOS | keine Hardware |
| Pause, während ein Savestate gespeichert oder geladen wird | der native Host bietet keine Savestate-Bedienung |
| Sehr lange Pausen (Minuten, Ruhezustand des Rechners) | längste getestete Pause: 22 s |

### 10.3 Determinismus

Wenn die Pause wirklich sauber ist, ändert sie den Spielverlauf nicht. So sieht der Zustand bei gleicher Framezahl in verschiedenen Läufen aus:

| Frames | Läufe | Zyklen |
|---|---|---|
| 7 500 (headless) | Original, M2 ohne UI, M2 mit UI | 36 883 600 033 in allen drei; Logs bis auf Zeitmesszeilen identisch |
| 9 000 | Original, M2 ohne UI, M2 mit UI (Vulkan und DX12) sowie M2 mit 120 Pausen ab Boot | 44 256 405 441 in allen sechs |
| 10 000 | Original, M2 ohne Pause, M2 mit 120 × 1 ms und 3 × 120 × 300 ms Pausen (Zwischenstände von M2 mit derselben Pause-Logik, nur die Audio-Blende war noch anders) | 49 171 606 966 in allen sieben |
| 14 000 | M2 mit 120 Pausen im Rennen: Vulkan, DX12, ohne UI | 68 835 522 740 in allen dreien |

Headless (`PS2_TIME`, Frames 6000–7500): Original 11,37 ms, M2 ohne UI 11,36 ms, M2 mit UI 11,33 ms pro Frame.

### 10.4 Audio-Messung

Mit `PS2_AUDIO_RECORD` wird aufgezeichnet, was das Audiogerät tatsächlich bekommt. Ausgewertet wird jede Stille ab 100 ms. Eine Kante gilt als **sauber**, wenn der letzte Wert vor der Stille und der erste danach höchstens 400 betragen (1,2 % des Vollausschlags). Ein harter Schnitt bei Rennlautstärke liegt bei 15 000 bis 32 768.

| Lauf | Pausen | Ausblendung sauber | Einblendung sauber | Unterläufe direkt nach dem Fortsetzen |
|---|---|---|---|---|
| Vulkan, 120 Zyklen im Rennen | 120 | 120 | 120 | 0 |
| DX12, 120 Zyklen im Rennen | 120 | 120 | 120 | 0 |
| ohne UI, 120 Zyklen im Rennen | 120 | 120 | 120 | 2 |
| Vulkan, 120 Zyklen ab Boot (Intro und Menüs) | 111 | 109 | 111 | 2 |
| Vulkan, gescriptet mit Menü | 12 | 12 | 11 + Ende | 0 |
| DX12, gescriptet mit Menü | 12 | 12 | 11 + Ende | 0 |

„11 + Ende“: Die letzte Pause wird durch das Beenden abgeschlossen und deshalb nicht wieder eingeblendet.

Hüllkurve einer Pause im Rennen, Spitzenwert pro Millisekunde: 32 768 → 26 214 → 18 022 → 9 780 → 6 553 → Stille, danach 6 553 → 11 059 → 19 524 → 26 214 → 32 767. Das ist eine lineare Blende über 5 ms.

Die wenigen übrigen nicht sauberen Kanten und Lücken stammen von **Pufferunterläufen, die es schon vor M2 gab**. Die Original-Exe zeigt im Intro einen Audiopuffer von 0–23 ms und läuft dort regelmäßig leer. Trifft eine Pause einen Moment, in dem der Puffer gerade leer ist, gibt es nichts mehr auszublenden.

---

## 11. Performance

Gemessen wurde wie in M1: 9000 Frames, Rennen ab etwa 65 s, Resize und F11 bei 70–100 s. Ausgewertet ist der Abschnitt „Rennen ohne Fensterereignisse“, ohne Pausen. Alle Läufe stammen aus derselben Sitzung.

| Backend | Build | fps | CPU % | GPU % |
|---|---|---|---|---|
| Vulkan | Original (vor M0) | 60,0 | 75,0 | 35,5 |
| Vulkan | M2 ohne UI | 60,1 | 74,6 | 33,3 |
| Vulkan | M2 mit UI (verborgen) | 60,0 | 75,5 | 37,6 |
| DX12 | Original (vor M0) | 60,0 | 75,5 | 37,4 |
| DX12 | M2 mit UI (verborgen) | 60,0 | 76,1 | 38,4 |

Zum Vergleich M1 (Vulkan, Original/ohne UI/verborgen/sichtbar): 60,0/60,1/60,1/60,1 fps. Die CPU- und GPU-Werte schwanken von Lauf zu Lauf um einige Prozentpunkte, eine systematische Änderung ist nicht erkennbar. Eine zusätzliche Atomic-Abfrage in `preempt()` ist im Headless-Lauf nicht messbar (Abschnitt 10.3).

| Während einer Pause | Wert |
|---|---|
| CPU, UI verborgen | 2,5 % eines Kerns |
| CPU, Menü offen | 3,3 % eines Kerns |
| Neudarstellung | 600 Bilder / 10 s |
| Overlay mit Menü | Vulkan 55–66 µs, DX12 142–158 µs pro Bild |
| Arbeitsspeicher | konstant |

**Sporadische Einbrüche:** In einigen Testläufen sank die Emulation für einige Sekunden auf 20–27 Frames pro halbe Sekunde. Das passierte auch in einem Kontrolllauf **ganz ohne Pausen** (bis 40 fps). Direkt danach liefen Original und M2 hintereinander ohne jeden Einbruch (59,97 bzw. 60,03 fps). Die Ursache ist nicht bestimmt; vermutet wird eine Störung auf dem Testrechner. Ein Zusammenhang mit dem Pause-Mechanismus ließ sich nicht nachweisen. Der Spielverlauf blieb in allen Fällen deterministisch.

---

## 12. Ressourcen und Speicher

- **wgpu-Objekte**: Nach dem UI-Shutdown in jedem Lauf exakt wie vor der UI: 12 Buffer, 0 Texturen, 2 Bind Groups, 1 Layout, 1 Render-Pipeline. Die erneute Darstellung legt pro Bild nur eine Texture-View an und gibt sie sofort wieder frei.
- **Arbeitsspeicher**: flach über 120 Zyklen und über eine 20-s-Pause. Das absolute Niveau schwankt zwischen Läufen um bis zu 150 MB, auch beim Original (schon in M1 beobachtet).
- **Threads**: keine neuen Threads. Der SDL-Audio-Callback-Thread ersetzt den internen Thread der SDL-Queue.

---

## 13. Bekannte offene Probleme und Einschränkungen

### 13.1 Bekannte offene Probleme (werden später separat untersucht)

| Nr. | Problem | Beobachtung | Stand |
|---|---|---|---|
| P1 | **Gelegentliche Audio-Unterläufe** | Im Intro und in den Menüs ist der Audiopuffer fast leer (0–23 ms) und läuft gelegentlich leer. Das kann knacken. Es passiert mit der Original-Exe genauso wie mit M2. Im Rennen tritt es in den Messungen nicht auf. | offen; nicht durch M2 verursacht. M2 blendet nur an Pausengrenzen. Ein Ansatz wäre das Ein- und Ausblenden auch bei Unterläufen oder ein größerer Grundpuffer (Abschnitt 10.4). |
| P2 | **Sporadische Performance-Einbrüche** | In einigen Testläufen fiel die Emulation für einige Sekunden auf etwa 40–54 fps. Das trat auch in einem Kontrolllauf ganz ohne Pausen auf, Original und M2 liefen direkt danach ohne Einbruch. | offen; Ursache unbestimmt, ein Zusammenhang mit der Pause ist nicht nachgewiesen. Der Spielverlauf blieb deterministisch (Abschnitt 11). |

Beide Probleme gehören nicht zu M2 und werden später gesondert untersucht. Dazu gehört die Frage, ob sie vom Testrechner, vom Pacing oder vom Audiopfad kommen.

### 13.2 Weitere Einschränkungen

1. **Pufferunterläufe:** siehe P1.
2. **Die PS2-Echtzeituhr (RTC) läuft weiter.** `cdvd` liest die Host-Uhr, so wie eine echte Konsole ihre Uhr weiterlaufen lässt. Die Spielzeit hängt nicht daran. Ein Spiel, das die RTC für Abläufe nutzt, sähe nach einer Pause einen Sprung.
3. **Kurze Stille nach dem Fortsetzen.** Der Vorlauf wartet auf 64 ms Puffer, höchstens 150 ms, bevor der Ton zurückkommt.
4. **Die Menü-Einstellungen wirken noch nicht** (Lautstärke, Abdunklung). Das ist für M3 vorgesehen.
5. **Das F1-Testpanel aus M1 pausiert nicht** und ist weiter vorhanden.
6. `pause_host` ist reserviert und wird nicht genutzt (zum Beispiel für Pause bei Fokusverlust).
7. **Web-Build und macOS** sind nicht geprüft (Abschnitt 10.2).
8. Der Einstieg in die Pause dauert bis zum nächsten Blockende des rekompilierten Codes, in den Messungen nicht spürbar. Ein Spiel, das sehr lange ohne Blockende rechnet, würde entsprechend später anhalten. Für Savestates gilt dasselbe.

---

## 14. Während M2 gefundene und behobene Fehler

| Fehler | Ursache | Behebung |
|---|---|---|
| F11 ohne Wirkung bei offenem Menü | Das Menü nahm jede Taste an | F11 wird an den Host durchgereicht |
| Ton lief nach dem Anhalten noch bis zu 40 ms mit voller Lautstärke und brach dann ab (25 von 121 Pausen auf DX12) | `on_pause(true)` kam erst nach der VU-Synchronisation, die bei voller Render-Queue dauern kann | `on_pause(true)` sofort an der Sicherungsstelle |
| Unterläufe direkt nach dem Fortsetzen (bis 9 von 120) | Nach dem Fortsetzen war oft wenig Ton gepuffert | Vorlauf auf 64 ms vor dem Einblenden |
| Harter Schnitt, wenn weniger als 5 ms gepuffert waren | Die Blende brauchte 240 Samples | Die Blende passt sich dem vorhandenen Puffer an |
| Ton beim Beenden während der Pause kurz eingeblendet und dann abgeschnitten | `on_pause(false)` auch bei Halt | Bei Halt kein Fortsetzen-Callback |
| Ende einer Test-Pause setzte das Spiel trotz offenem Menü fort | ein einziges Pause-Flag | Pause-Halter (Bits) |
| Neudarstellung mit 56 statt 60 Hz | Der nächste Zeitpunkt wurde ab „jetzt“ berechnet | festes Raster |

---

## 15. Offene Fragen

1. **M2-Commits:** erledigt (Abschnitt 2.3).
2. **Unterläufe und Einbrüche:** Als offene Probleme P1 und P2 erfasst (Abschnitt 13.1). Sie werden später separat untersucht.
3. **Pause bei Fokusverlust** (`pause_host`): gewünscht, und wenn ja, ab M3?
4. **RTC während der Pause:** wie bisher mit der Host-Uhr (verhält sich wie eine Konsole) oder in der Pause einfrieren?
5. **F1-Testpanel:** in M3 entfernen oder hinter einen Debug-Schalter legen?
6. **Vulkan-Validierung:** Soll das Vulkan SDK installiert werden, damit die Khronos-Validierungsschichten geprüft werden können? Das wäre eine Systeminstallation.
7. **Testschalter** `PS2_PAUSE_TEST` und `PS2_AUDIO_RECORD`: im Produkt-Build lassen (nur über Umgebungsvariablen aktiv) oder hinter eine Build-Option legen?

---

## 16. Abgrenzung

Nicht Teil von M2 und nicht umgesetzt: M3 und spätere Meilensteine (Einstellungen mit Wirkung, Savestate-Bedienung im Menü und Ähnliches), die SDL3-Migration, eine zusätzliche Grafik-API, Steam-Deck-Arbeiten, grundlegende Änderungen an der Emulationsarchitektur und spielspezifische Sonderlösungen. Es gab keine Änderungen an Spieldaten, keine Veröffentlichung von Spieldaten oder generiertem Code und keine Pushes oder Pull Requests.
