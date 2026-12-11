#!/bin/sh
# Starts a diagnostics build (PS2_DIAGNOSTICS=ON) of ps2run with recording on.
# Everything is written into the folder "diagnostics" next to this file, one subfolder per run.
# Arguments are passed on to ps2run; without any, the main menu (UI builds) opens.
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -x "$here/ps2run" ]; then
    echo "ps2run was not found next to this script." >&2
    exit 1
fi
export PS2_DIAG="$here/diagnostics"
echo "Diagnostics are recorded into: $PS2_DIAG"
echo "Press F9 in the game window when you notice a stutter or a sound fault."
"$here/ps2run" "$@"
status=$?
echo "The game has ended. The newest subfolder of $PS2_DIAG holds summary.txt, events.csv, frames.csv and seconds.csv."
exit $status
