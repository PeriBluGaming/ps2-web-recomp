#!/usr/bin/env python3
"""Writes a build manifest: what the native runner's main menu shows and checks.

usage: manifest.py <disc.iso> <manifest.json> [--title text] [--theme name] [--program name]... [--external-boot]

The manifest names the game (title, an id for its configuration folder) and lists each executable
the build translated with its serial and SHA-256, so the runner can tell whether a disc image the
player picks is the one the build belongs to, including region and revision. It holds no game data:
only names and checksums. port.py writes it into generated/<name>/, where CMake embeds it.

--external-boot marks a build whose boot program is not the disc's own (a patched or unpacked
executable): such a build cannot start from the disc image alone, only from the command line.
"""
import argparse
import hashlib
import json
import os
import re
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import disc  # noqa: E402

FORMAT_VERSION = 1


def serial_of(program):
    name = program.replace('\\', '/').split('/')[-1].upper()
    m = re.fullmatch(r'([A-Z]{4})_(\d{3})\.(\d{2})', name)
    return '%s-%s%s' % m.groups() if m else ''


def program_hash(image, program):
    entry = image.find(program)
    if not entry:
        sys.exit('%s is not on the disc' % program)
    _, _, sector, size = entry
    image.file.seek(sector * disc.SECTOR)
    digest = hashlib.sha256()
    left = size
    while left:
        chunk = image.file.read(min(left, 1 << 22))
        if not chunk:
            sys.exit('the image ends inside %s' % program)
        digest.update(chunk)
        left -= len(chunk)
    return digest.hexdigest()


def build(iso, title, theme, extra_programs, external_boot):
    image = disc.Image(iso)
    entry = image.find('SYSTEM.CNF')
    if not entry:
        sys.exit('no SYSTEM.CNF on the disc')
    boot = disc.boot_line(disc.read_at(image, entry[2], 0, entry[3]).decode('ascii', 'replace'))
    if not boot:
        sys.exit('SYSTEM.CNF names no BOOT2 program')
    boot_program = disc.boot_program(boot).replace('\\', '/')
    programs = []
    for name in [boot_program] + [p.replace('\\', '/') for p in extra_programs if p.replace('\\', '/').upper() != boot_program.upper()]:
        programs.append({'program': name, 'serial': serial_of(name), 'sha256': program_hash(image, name),
                         'role': 'boot' if name == boot_program else 'program'})
    game_id = programs[0]['serial'] or re.sub(r'[^A-Za-z0-9._-]', '_', boot_program)
    return {
        'format_version': FORMAT_VERSION,
        'title': title or game_id,
        'game_id': game_id,
        'boot': 'external' if external_boot else 'disc',
        'programs': programs,
        'theme': theme,
        # optional branding a port may fill in by hand; the runner shows what it supports
        'branding': {'subtitle': '', 'accent_color': '', 'logo': ''},
    }


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip()[7:])
    parser.add_argument('iso')
    parser.add_argument('out')
    parser.add_argument('--title', default='')
    parser.add_argument('--theme', default='ps2')
    parser.add_argument('--program', action='append', default=[])
    parser.add_argument('--external-boot', action='store_true')
    args = parser.parse_args()
    manifest = build(args.iso, args.title, args.theme, args.program, args.external_boot)
    # keep a hand-edited branding block when the manifest is written again
    if os.path.isfile(args.out):
        try:
            with open(args.out, encoding='utf-8') as f:
                old = json.load(f)
            if isinstance(old.get('branding'), dict):
                manifest['branding'].update(old['branding'])
            if not args.title and old.get('title'):
                manifest['title'] = old['title']
        except (OSError, ValueError):
            pass
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out + '.tmp', 'w', encoding='utf-8', newline='\n') as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write('\n')
    os.replace(args.out + '.tmp', args.out)
    print('manifest for %s (%s): %s' % (manifest['title'], manifest['game_id'], args.out))


if __name__ == '__main__':
    main()
