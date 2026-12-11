@echo off
rem Starts a diagnostics build (PS2_DIAGNOSTICS=ON) of ps2run with recording on.
rem Everything is written into the folder "diagnostics" next to this file, one subfolder per run.
rem Arguments are passed on to ps2run; without any, the main menu (UI builds) opens.
setlocal
set "HERE=%~dp0"
set "PS2_DIAG=%HERE%diagnostics"
if not exist "%HERE%ps2run.exe" (
    echo ps2run.exe was not found next to this script.
    pause
    exit /b 1
)
echo Diagnostics are recorded into: %PS2_DIAG%
echo Press F9 in the game window when you notice a stutter or a sound fault.
echo Close the game normally; the data is saved when it ends.
echo.
"%HERE%ps2run.exe" %*
echo.
echo The game has ended. The newest subfolder of
echo   %PS2_DIAG%
echo holds summary.txt (overview), events.csv, frames.csv and seconds.csv.
echo These files stay on this computer; nothing is sent anywhere.
pause
