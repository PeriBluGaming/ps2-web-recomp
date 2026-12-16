# First start of a release folder on a fresh Windows (Windows Sandbox: no development tools, no
# Visual C++ runtime, offline). erststart.wsb.template maps the folders; results go to
# C:\Test\out\ergebnis.txt. C:\Test\in holds this script, measure.ps1, and for the comparison run
# mc.ps2 and end.state (a memory card and a snapshot of your own; nothing of them is in the repository).
$ErrorActionPreference = 'Continue'
$O = 'C:\Test\out'; $R = "$O\ergebnis.txt"
function Note($t) { $t | Out-File -Append -Encoding utf8 $R; $t }
"" | Out-File -Encoding utf8 $R
Note "Windows: $((Get-CimInstance Win32_OperatingSystem).Caption) $((Get-CimInstance Win32_OperatingSystem).Version)"
Note "CPU: $((Get-CimInstance Win32_Processor).Name) Threads: $([Environment]::ProcessorCount) RAM MB: $([int]((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1MB))"
Note "VC-Laufzeit vorhanden: $(Test-Path C:\Windows\System32\vcruntime140.dll) / MSVCP140: $(Test-Path C:\Windows\System32\msvcp140.dll)"
Note "clang im PATH: $([bool](Get-Command clang -ErrorAction SilentlyContinue)) cl im PATH: $([bool](Get-Command cl -ErrorAction SilentlyContinue)) python: $([bool](Get-Command python -ErrorAction SilentlyContinue))"
$base = Join-Path $env:USERPROFILE 'Desktop\Mein Spiele-Ordner ü'
New-Item -ItemType Directory -Force $base | Out-Null
$sw = [Diagnostics.Stopwatch]::StartNew()
$zip = Get-ChildItem 'C:\Test\pkg\*.zip' | Select-Object -First 1
Expand-Archive -Path $zip.FullName -DestinationPath $base -Force
Note "Entpacken: $([math]::Round($sw.Elapsed.TotalSeconds,1)) s"
$I = (Get-ChildItem $base -Directory | Select-Object -First 1).FullName
New-Item -ItemType Directory -Force "$I\.recomplauncher-tmp" | Out-Null
$env:TEMP = "$I\.recomplauncher-tmp"; $env:TMP = $env:TEMP
$env:RECOMPLAUNCHER = '1'; $env:RECOMPLAUNCHER_MODE = 'prepare'; $env:RECOMPLAUNCHER_DATA = "$I\recompdata"
$iso = 'C:\Test\game\disc.iso'
$elf = (Get-ChildItem 'C:\Test\game\disc' -File | Where-Object Name -ne 'SYSTEM.CNF' | Select-Object -First 1).FullName
$m = & 'C:\Test\in\measure.ps1' -Exe "$I\ps2run.exe" -CmdArgs "--prepare --disc $iso --data `"$I\recompdata`"" -Log "$O\prepare.log" -WorkDir $I -Names @('clang','lld-link','eerecomp','vurecomp','ps2prepare','ps2run','cmd')
Note "prepare: $m"
Note "prepare letzte Zeile: $(Get-Content "$O\prepare.log" -Tail 1)"
Note "game.dll: $((Get-Item "$I\recompdata\game\game.dll" -ErrorAction SilentlyContinue).Length) Bytes"
$sw = [Diagnostics.Stopwatch]::StartNew()
$again = & "$I\ps2run.exe" --prepare --disc $iso --data "$I\recompdata" | Select-Object -Last 1
Note "zweiter Aufruf: $again ($($sw.ElapsedMilliseconds) ms)"
# Vergleichslauf ohne Fenster
New-Item -ItemType Directory -Force "$O\f" | Out-Null
Copy-Item C:\Test\in\mc.ps2 "$O\mc.ps2" -Force
$env:RECOMPLAUNCHER_MODE = 'play'; $env:SDL_VIDEODRIVER = 'dummy'; $env:SDL_AUDIODRIVER = 'dummy'
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath "$I\ps2run.exe" -ArgumentList @($elf,'--disc',$iso,'--memcard',"$O\mc.ps2",'--load-state','C:\Test\in\end.state','--frames','1200','--press','20:r1:600','--frames-dir',"$O\f",'--frame-every','100') -WorkingDirectory $I -RedirectStandardError "$O\headless.log" -RedirectStandardOutput "$O\headless.out" -PassThru -NoNewWindow
$p.WaitForExit()
Note "ohne Fenster: exit=$($p.ExitCode) $([int]$sw.Elapsed.TotalSeconds) s"
Get-Content "$O\headless.log" | Select-String '\[gpu\]|\[game\]|stopped|cannot|error' | ForEach-Object { Note "  $_" }
# Start mit Fenster wie durch RecompLauncher, 40 s
Remove-Item env:SDL_VIDEODRIVER; Remove-Item env:SDL_AUDIODRIVER
$p = Start-Process -FilePath "$I\ps2run.exe" -ArgumentList @('--menu','--disc',$iso) -WorkingDirectory $I -RedirectStandardError "$O\fenster.log" -RedirectStandardOutput "$O\fenster.out" -PassThru
Start-Sleep 40
$ws = 0; try { $p.Refresh(); $ws = [int]($p.WorkingSet64/1MB) } catch {}
Note "mit Fenster nach 40 s: laeuft=$(-not $p.HasExited) exit=$($p.ExitCode) RAM MB=$ws"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [Windows.Forms.Screen]::PrimaryScreen.Bounds; $bmp = New-Object Drawing.Bitmap $b.Width, $b.Height
[Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [Drawing.Point]::Empty, $b.Size); $bmp.Save("$O\fenster.png")
if (-not $p.HasExited) { Stop-Process -Id $p.Id }
Get-Content "$O\fenster.log" | Select-String '\[gpu\]|\[game\]|\[app\]|\[window\]|cannot|error|fail' | ForEach-Object { Note "  $_" }
Get-ChildItem -Recurse "$I\recompdata" | ForEach-Object { Note "  $($_.FullName.Substring($I.Length)) $($_.Length)" }
Note "APPDATA ps2-recomp vorhanden: $(Test-Path "$env:APPDATA\ps2-recomp")"
Note "FERTIG"
