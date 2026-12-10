#!/usr/bin/env python3
"""SYSTEM.CNF: the boot program is found whatever whitespace surrounds BOOT2's '='.

Some discs separate BOOT2 and '=' with tabs instead of spaces, which a parser
that accepts only spaces misses. This checks scripts/disc.py and, where a sed
is available, the expression the shell scripts use. No game data is used.
"""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / 'scripts'))
import disc  # noqa: E402

cases = {
    'BOOT2 = cdrom0:\\SLUS_123.45;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n': 'cdrom0:\\SLUS_123.45;1',
    'BOOT2\t=\tcdrom0:\\SLUS_200.54;1\r\nVER\t=\t1.00\r\n': 'cdrom0:\\SLUS_200.54;1',
    'BOOT2\t\t= cdrom0:\\SLES_500.01;1\n': 'cdrom0:\\SLES_500.01;1',
    'VER=1.00\nBOOT2=cdrom0:\\SCUS_971.01;1\n': 'cdrom0:\\SCUS_971.01;1',
    '  boot2 =  cdrom0:\\GAME\\MAIN.ELF;1  \n': 'cdrom0:\\GAME\\MAIN.ELF;1',
}
for text, boot in cases.items():
    assert disc.boot_line(text) == boot, (text, disc.boot_line(text))
assert disc.boot_line('BOOT = cdrom0:\\PSX.EXE;1\n') is None
assert disc.boot_program('cdrom0:\\SLUS_200.54;1') == 'SLUS_200.54'
assert disc.boot_program('cdrom0:\\GAME\\MAIN.ELF;1') == 'GAME\\MAIN.ELF'

with tempfile.TemporaryDirectory(prefix='ps2-systemcnf-test-') as temp:
    cnf = Path(temp) / 'SYSTEM.CNF'
    cnf.write_bytes(b'BOOT2\t=\tcdrom0:\\SLUS_200.54;1\r\nVER\t=\t1.00\r\n')
    for command, expected in (('boot', 'cdrom0:\\SLUS_200.54;1'), ('program', 'SLUS_200.54')):
        out = subprocess.run([sys.executable, '-I', str(root / 'scripts/disc.py'), command, str(cnf)],
                             check=True, capture_output=True, text=True).stdout.strip()
        assert out == expected, (command, out)

    # The shell scripts read SYSTEM.CNF with sed; check the expression they use.
    sed = shutil.which('sed')
    if sed:
        expression = re.search(r"sed -n '(s/\^BOOT2[^']*)'", (root / 'scripts/port.sh').read_text()).group(1)
        for text, boot in cases.items():
            if text.lstrip().startswith('boot2'):
                continue  # discs write the key in capitals; the shell scripts match it exactly
            cnf.write_bytes(text.encode())
            out = subprocess.run([sed, '-n', expression, str(cnf)], check=True, capture_output=True).stdout
            assert out.decode().replace('\r', '').strip() == boot, (text, out)
    else:
        print('no sed in PATH: the shell expression was not checked')
print('SYSTEM.CNF boot line regression passed')
