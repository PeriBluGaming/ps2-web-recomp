#!/usr/bin/env python3
"""Turns a PS2 disc image you own into a native build, on Windows, Linux or macOS.

usage: python scripts/port.py <name> <game.iso | game.bin | game.cue | game.zip | game.7z> [options]

The same steps as scripts/port.sh, written in Python so that they run without
a Unix shell: it reads the boot program named in SYSTEM.CNF, translates its
machine code to C++, runs it headless to find code the static pass missed
(adding those entry points and translating again), compiles the vector unit
programs those runs recorded and builds the native runner in
build/native-<name>. The browser build stays with port.sh and build_web.sh.

Tools are taken from the environment when set (CXX, CMAKE, NINJA) and are
otherwise looked up; on Windows a clang++ unpacked under tools/llvm-*/bin or
installed in Program Files/LLVM is preferred, and SDL2 is taken from vcpkg
(VCPKG_ROOT or %USERPROFILE%/vcpkg) when SDL2_DIR is not set.

options:
  --frames N         frames per exploring run (default 3600)
  --press F:BUTTON   input for the exploring runs, repeatable; the default
                     presses start at frame 300 and cross every 300 frames
  --rounds N         exploring runs at most (default 8)
  --no-explore       translate and build without running the game
  --quick            compile the game code with -O1
  --pnach FILE       apply a PCSX2 patch file, repeatable
  --pnach-section S  also apply the patches under [S] in those files
  --state FILE       start the exploring runs from this snapshot (.gz is fine)
  --title TEXT       name the main menu of a UI build shows (default: the game id)
  --ui               also build build/native-<name>-ui, which opens a main menu
                     when started without arguments (needs the submodules
                     third_party/imgui, json and nfd)
"""
import argparse
import glob
import gzip
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.join(ROOT, 'scripts')
WINDOWS = os.name == 'nt'
EXE = '.exe' if WINDOWS else ''
WGPU_VERSION = 'v29.0.1.1'

sys.dont_write_bytecode = True
sys.path.insert(0, HERE)
import disc  # noqa: E402


def step(text):
    print('== ' + text, flush=True)


def fail(text):
    sys.exit(text)


def run(args, **kw):
    return subprocess.run([str(a) for a in args], **kw)


def helper(script, *args, capture=True):
    """Runs one of the Python helpers next to this script in isolated mode."""
    result = run([sys.executable, '-I', os.path.join(HERE, script), *args], capture_output=capture, text=True)
    if result.returncode != 0:
        if capture:
            sys.stderr.write(result.stdout + result.stderr)
        fail('%s %s failed' % (script, ' '.join(map(str, args))))
    return result.stdout if capture else ''


# ---------------------------------------------------------------- tools

def find_cmake():
    if os.environ.get('CMAKE'):
        return os.environ['CMAKE']
    if WINDOWS:
        # an MSYS or devkitPro cmake earlier in PATH would configure for another toolchain
        for base in (os.environ.get('ProgramFiles', r'C:\Program Files'), os.environ.get('ProgramFiles(x86)', '')):
            candidate = os.path.join(base, 'CMake', 'bin', 'cmake.exe')
            if base and os.path.isfile(candidate):
                return candidate
    return shutil.which('cmake') or fail('CMake is needed (set CMAKE to its path)')


def find_ninja():
    return os.environ.get('NINJA') or shutil.which('ninja') or fail('Ninja is needed (set NINJA to its path)')


def has_format(cxx, flags):
    with tempfile.TemporaryDirectory(prefix='ps2-cxx-probe-') as tmp:
        src = os.path.join(tmp, 't.cpp')
        with open(src, 'w') as f:
            f.write('#include <format>\nint main() { return std::format("{}", 1).size() != 1; }\n')
        try:
            return run([cxx, '-std=c++20', *flags, src, '-o', os.path.join(tmp, 't' + EXE)], capture_output=True).returncode == 0
        except OSError:
            return False


def find_cxx():
    """A C++20 compiler with <format>: CXX when set, else clang++ (preferred), else g++."""
    candidates = []
    if os.environ.get('CXX'):
        candidates.append(os.environ['CXX'])
    if WINDOWS:
        candidates += sorted(glob.glob(os.path.join(ROOT, 'tools', 'llvm-*', 'bin', 'clang++.exe')), reverse=True)
        candidates.append(os.path.join(os.environ.get('ProgramFiles', r'C:\Program Files'), 'LLVM', 'bin', 'clang++.exe'))
    else:
        versioned = set()
        for folder in os.environ.get('PATH', '').split(os.pathsep):
            versioned.update(n for n in (os.listdir(folder) if os.path.isdir(folder) else []) if re.fullmatch(r'clang\+\+-\d+', n))
        candidates += sorted(versioned, key=lambda n: -int(n.split('-')[1]))
    candidates += ['clang++', 'g++']
    for cxx in candidates:
        path = cxx if os.path.isfile(cxx) else shutil.which(cxx)
        if not path:
            continue
        for flags in ([], ['-stdlib=libc++']):
            if WINDOWS and flags:
                continue
            if has_format(path, flags):
                return path, flags
    fail('no C++ compiler here has <format>: install clang 17+ (on Windows the LLVM release for x86_64-pc-windows-msvc), or point CXX at one')


def cmake_path(path):
    """CMake reads a backslash in a -D value as an escape."""
    return path.replace('\\', '/')


def cmake_args():
    cxx, flags = find_cxx()
    args = ['-DCMAKE_CXX_COMPILER=' + cmake_path(cxx), '-DCMAKE_MAKE_PROGRAM=' + cmake_path(find_ninja())]
    if flags:
        args.append('-DCMAKE_CXX_FLAGS=' + ' '.join(flags))
    if WINDOWS:
        rc = os.path.join(os.path.dirname(cxx), 'llvm-rc.exe')
        if os.path.isfile(rc):
            args.append('-DCMAKE_RC_COMPILER=' + cmake_path(rc))
        if not os.environ.get('SDL2_DIR'):
            vcpkg = os.environ.get('VCPKG_ROOT') or os.path.join(os.path.expanduser('~'), 'vcpkg')
            installed = os.path.join(vcpkg, 'installed', 'x64-windows')
            if os.path.isdir(os.path.join(installed, 'share', 'sdl2')):
                args.append('-DCMAKE_PREFIX_PATH=' + cmake_path(installed))
    return args


def wgpu_asset():
    system = platform.system()
    machine = platform.machine().lower()
    arch = {'amd64': 'x86_64', 'x86_64': 'x86_64', 'arm64': 'aarch64', 'aarch64': 'aarch64'}.get(machine, machine)
    if system == 'Windows':
        return 'wgpu-windows-%s-msvc-release.zip' % arch
    return 'wgpu-%s-%s-release.zip' % ({'Darwin': 'macos', 'Linux': 'linux'}[system], arch)


def fetch_wgpu():
    target = os.path.join(ROOT, 'third_party', 'wgpu-native')
    lib = os.path.join(target, 'lib', 'wgpu_native.dll.lib' if WINDOWS else 'libwgpu_native.a')
    if os.path.isfile(lib):
        return
    step('fetching wgpu-native %s for the native runner' % WGPU_VERSION)
    os.makedirs(target, exist_ok=True)
    archive = os.path.join(target, 'wgpu.zip')
    url = 'https://github.com/gfx-rs/wgpu-native/releases/download/%s/%s' % (WGPU_VERSION, wgpu_asset())
    curl = shutil.which('curl') or fail('curl is needed to fetch wgpu-native')
    if run([curl, '-fL', '-o', archive, url]).returncode != 0:
        fail('cannot download ' + url)
    import zipfile
    with zipfile.ZipFile(archive) as z:
        z.extractall(target)
    os.remove(archive)


def setup_tools(tools):
    fetch_wgpu()
    if os.path.isfile(os.path.join(tools, 'build.ninja')):
        # an existing build of the recompiler follows the sources (a no-op when they are unchanged)
        if run([find_ninja(), '-C', tools, 'eerecomp', 'vurecomp'], capture_output=True).returncode == 0:
            return
    step('building the recompiler')
    configure = [find_cmake(), '-S', ROOT, '-B', tools, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', *cmake_args()]
    if run(configure).returncode != 0 or run([find_ninja(), '-C', tools, 'eerecomp', 'vurecomp']).returncode != 0:
        fail('the recompiler did not build')


def cache_value(build, key):
    try:
        with open(os.path.join(build, 'CMakeCache.txt'), errors='replace') as f:
            for line in f:
                if line.startswith(key + ':'):
                    return line.split('=', 1)[1].rstrip('\n')
    except OSError:
        pass
    return None


def ui_args():
    """What a UI build needs besides cmake_args(): the C compiler next to clang++ for recomp-ui's C files."""
    missing = [m for m in ('imgui', 'json', 'nfd') if not os.path.isdir(os.path.join(ROOT, 'third_party', m)) or not os.listdir(os.path.join(ROOT, 'third_party', m))]
    if missing and run(['git', '-C', ROOT, 'submodule', 'update', '--init', *['third_party/' + m for m in missing]]).returncode != 0:
        fail('the UI needs the submodules ' + ', '.join('third_party/' + m for m in missing))
    args = ['-DPS2_UI=ON']
    cc = os.path.join(os.path.dirname(find_cxx()[0]), 'clang' + EXE)
    if os.path.isfile(cc):
        args.append('-DCMAKE_C_COMPILER=' + cmake_path(cc))
    return args


def build_native(native, generated, game_flags, ui=False):
    cmake = find_cmake()
    if not os.path.isfile(os.path.join(native, 'build.ninja')):
        configure = [cmake, '-S', ROOT, '-B', native, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', *cmake_args(),
                     '-DPS2_GENERATED=' + cmake_path(generated), '-DPS2_GAME_FLAGS=' + game_flags, *(ui_args() if ui else [])]
        if run(configure, stdout=subprocess.DEVNULL).returncode != 0:
            fail('cmake could not configure ' + native)
    elif cache_value(native, 'PS2_GAME_FLAGS') != game_flags:
        run([cmake, '-S', ROOT, '-B', native, '-DPS2_GAME_FLAGS=' + game_flags], stdout=subprocess.DEVNULL)
    with open(os.path.join(native, 'ninja.log'), 'w') as log:
        result = run([find_ninja(), '-C', native, 'ps2run'], stdout=log, stderr=subprocess.STDOUT)
    if result.returncode != 0:
        with open(os.path.join(native, 'ninja.log'), errors='replace') as log:
            sys.stderr.write(''.join(log.readlines()[-30:]))
        fail('the native runner did not build')


# ---------------------------------------------------------------- disc

def link_or_copy(source, target):
    """An ISO is linked, not copied, where the file system allows it."""
    source = os.path.abspath(source)
    for make in (os.symlink, os.link):
        try:
            make(source, target)
            return
        except (OSError, NotImplementedError):
            pass
    print('cannot link %s here, copying it' % source)
    shutil.copyfile(source, target)


def prepare_disc(source, iso):
    if os.path.exists(iso):
        print('already in place')
        return
    lower = source.lower()
    if lower.endswith(('.zip', '.bin', '.cue', '.img')):
        helper('disc.py', 'iso', source, iso, capture=False)
    elif lower.endswith('.7z'):
        seven = shutil.which('7z') or shutil.which('7za') or fail('7-Zip (7z) is needed for .7z images')
        with open(iso, 'wb') as out:
            if run([seven, 'e', '-so', '-r', source, '*.iso'], stdout=out).returncode != 0:
                fail('cannot unpack ' + source)
    else:
        link_or_copy(source, iso)


def disc_listing(iso):
    """The path of every file on the disc, as disc.py list prints them."""
    files = []
    for line in helper('disc.py', 'list', iso).splitlines():
        parts = line.split(None, 3)
        if len(parts) == 4:
            files.append(parts[3])
    return files


def add_new_entries(entries_path, misses_path):
    def token(t):
        name, _, at = t.rpartition(':')
        return (name + ':' if name else '') + '%x' % int(at, 16)
    with open(entries_path) as f:
        known = {token(t) for t in f.read().split()}
    found = []
    if os.path.exists(misses_path):
        with open(misses_path) as f:
            found = [token(t) for t in f.read().split()]
    new = sorted({t for t in found if t not in known})
    with open(entries_path, 'a') as out:
        for t in new:
            out.write(t + '\n')
    return len(new)


# ---------------------------------------------------------------- main

def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip().split('\n')[0][7:])
    parser.add_argument('name')
    parser.add_argument('source')
    parser.add_argument('--frames', type=int, default=3600)
    parser.add_argument('--press', action='append', default=[])
    parser.add_argument('--rounds', type=int, default=8)
    parser.add_argument('--no-explore', action='store_true')
    parser.add_argument('--native-only', action='store_true', help='accepted for port.sh compatibility; port.py builds only the native runner')
    parser.add_argument('--quick', action='store_true')
    parser.add_argument('--pnach', action='append', default=[])
    parser.add_argument('--pnach-section', action='append', default=[])
    parser.add_argument('--state')
    parser.add_argument('--title', default='', help='name the main menu of a UI build shows (default: the game id)')
    parser.add_argument('--ui', action='store_true', help='also build build/native-<name>-ui with the main menu')
    args = parser.parse_args()

    presses = args.press or ['300:start'] + ['%d:cross' % f for f in range(600, args.frames, 300)]
    game_flags = '-O1' if args.quick else ''
    name = args.name
    game = os.path.join(ROOT, 'games', name)
    generated = os.path.join(ROOT, 'generated', name)
    native = os.path.join(ROOT, 'build', 'native-' + name)
    tools = os.path.join(ROOT, 'build', 'tools')
    eerecomp = os.path.join(tools, 'eerecomp' + EXE)
    vurecomp = os.path.join(tools, 'vurecomp' + EXE)
    setup_tools(tools)
    for sub in ('disc', 'vu1', 'shots'):
        os.makedirs(os.path.join(game, sub), exist_ok=True)
    os.makedirs(generated, exist_ok=True)

    step('[1/6] disc')
    iso = os.path.join(game, 'disc.iso')
    prepare_disc(args.source, iso)
    disc_dir = os.path.join(game, 'disc')
    helper('disc.py', 'extract', iso, disc_dir, 'SYSTEM.CNF')
    boot = helper('disc.py', 'boot', os.path.join(disc_dir, 'SYSTEM.CNF')).strip()
    program = disc.boot_program(boot)
    if not program:
        fail('SYSTEM.CNF names no BOOT2 program')
    helper('disc.py', 'extract', iso, disc_dir, program)
    print('boots ' + boot)
    print('PCSX2 patch files for it end in _%s.pnach' % helper('pnach.py', 'crc', os.path.join(disc_dir, program)).strip())

    step('[2/6] executable')
    elf = os.path.join(disc_dir, program)
    listing = disc_listing(iso)
    if os.path.isfile(os.path.join(game, 'core.elf')):
        elf = os.path.join(game, 'core.elf')
    else:
        core = next((p for p in listing if p in ('CORE.GT3', 'CORE.GT4')), None)
        if core:
            helper('disc.py', 'extract', iso, disc_dir, core)
            helper('gt4_core.py', os.path.join(disc_dir, core), os.path.join(game, 'core.elf'))
            elf = os.path.join(game, 'core.elf')
    patched = os.path.join(game, 'patched')
    shutil.rmtree(patched, ignore_errors=True)
    if os.path.exists(os.path.join(game, 'patches.txt')):
        os.remove(os.path.join(game, 'patches.txt'))
    if args.pnach:
        os.makedirs(patched)
        sections = [a for s in args.pnach_section for a in ('--section', s)]
        out = os.path.join(patched, os.path.basename(elf))
        helper('pnach.py', 'apply', elf, out, os.path.join(game, 'patches.txt'), *sections,
               *map(os.path.abspath, args.pnach), capture=False)
        elf = out
    print(os.path.relpath(elf, ROOT))
    with open(elf, 'rb') as f:
        elf_bytes = f.read()
    modules = []
    if b'SNR2' in elf_bytes or b'xff2' in elf_bytes:
        helper('disc.py', 'modules', iso, os.path.join(game, 'modules'), capture=False)
        modules = ['--modules', os.path.join(game, 'modules')]
    extra = ['--extra', os.path.join(game, 'windows.txt')] if os.path.isfile(os.path.join(game, 'windows.txt')) else []
    overlays = []
    windows = helper('windows.py', 'list', elf, *extra).strip()
    if windows:
        os.makedirs(os.path.join(game, 'overlays'), exist_ok=True)
        overlays = ['--overlays', os.path.join(game, 'overlays')]
        print('code windows the game rewrites: ' + ' '.join(windows.split('\n')))
        helper('windows.py', 'disc', elf, iso, os.path.join(game, 'overlays'), capture=False)
    templates = ['--templates', os.path.join(game, 'templates')] if os.path.isdir(os.path.join(game, 'templates')) else []
    executables = []
    lowered = elf_bytes.lower()
    for other in listing:
        if not other.upper().endswith('.ELF') or other == program:
            continue
        if os.path.basename(other).lower().encode() not in lowered:
            continue
        helper('disc.py', 'extract', iso, disc_dir, other)
        executables += ['--program', os.path.join(disc_dir, other)]
        print('another executable it can start: ' + other)

    # what the main menu of a UI build shows and checks a disc image against (no game data, only
    # names and checksums); a patched or unpacked executable cannot be started from the disc alone
    others = [os.path.relpath(executables[i + 1], disc_dir).replace(os.sep, '/') for i in range(0, len(executables), 2)]
    external = elf != os.path.join(disc_dir, program)
    helper('manifest.py', iso, os.path.join(generated, 'manifest.json'), '--title', args.title,
           *[a for o in others for a in ('--program', o)], *(['--external-boot'] if external else []), capture=False)

    entries = os.path.join(game, 'entries.txt')

    dynamic = os.path.join(game, 'dynamic.txt')

    def translate():
        rewritten = ['--dynamic', dynamic] if os.path.isfile(dynamic) else []
        result = run([eerecomp, elf, '--entries', entries, *modules, *overlays, *templates, *executables, *rewritten, '--out', generated],
                     capture_output=True, text=True)
        if result.returncode != 0:
            sys.stderr.write(result.stdout + result.stderr)
            fail('eerecomp failed')
        print((result.stdout.strip().splitlines() or [''])[-1])

    step('[3/6] machine code to C++')
    open(entries, 'a').close()
    open(dynamic, 'a').close()
    translate()

    step('[4/6] exploring')
    if not args.no_explore:
        start = []
        state = os.path.abspath(args.state) if args.state else ''
        if state:
            start_file = os.path.join(game, 'explore-start.state')
            opener = gzip.open if state.endswith('.gz') else open
            with opener(state, 'rb') as src, open(start_file, 'wb') as dst:
                shutil.copyfileobj(src, dst)
            start = ['--load-state', start_file]
        card = re.sub(r'\.state$', '', re.sub(r'\.gz$', '', state)) + '.ps2' if state else ''
        runner = os.path.join(native, 'ps2run' + EXE)
        for round_number in range(1, args.rounds + 1):
            build_native(native, generated, game_flags)
            for leftover in ('misses.txt', 'code_patches.txt', 'explore.ps2', 'explore_ram.bin'):
                path = os.path.join(game, leftover)
                if os.path.exists(path):
                    os.remove(path)
            if card and os.path.isfile(card):
                shutil.copyfile(card, os.path.join(game, 'explore.ps2'))
            env = dict(os.environ, PS2_DUMP=os.path.join(game, 'explore_ram.bin'), PS2_GPU_LOW_POWER='1',
                       PS2_VU_RECORD=os.path.join(game, 'vu1'))
            command = [runner, elf, '--disc', iso, '--misses', os.path.join(game, 'misses.txt'),
                       '--code-patches', os.path.join(game, 'code_patches.txt'),
                       '--memcard', os.path.join(game, 'explore.ps2'), *start, '--frames', str(args.frames),
                       *[a for p in presses for a in ('--press', p)], '--frames-dir', os.path.join(game, 'shots'), '--frame-every', '300']
            with open(os.path.join(game, 'explore.log'), 'w') as log:
                run(command, env=env, stdout=log, stderr=subprocess.STDOUT)
            with open(os.path.join(game, 'explore.log'), errors='replace') as log:
                log_text = log.read()
            captured = 0
            if overlays and os.path.isfile(os.path.join(game, 'explore_ram.bin')):
                if os.path.isfile(os.path.join(game, 'seed_pointers')) and os.path.isfile(os.path.join(game, 'windows.txt')) and 'missing code' in log_text:
                    helper('seed_pointers.py', os.path.join(game, 'explore_ram.bin'), os.path.join(game, 'windows.txt'),
                           os.path.join(game, 'misses.txt'), '--extra', os.path.join(game, 'seed_pointers'))
                out = helper('windows.py', 'capture', elf, os.path.join(game, 'explore_ram.bin'), *extra,
                             os.path.join(game, 'overlays'), os.path.join(game, 'misses.txt'))
                captured = sum(1 for line in out.splitlines() if line.startswith('captured'))
                if captured:
                    helper('seed_windows.py', os.path.join(game, 'overlays'), entries)
            halted = re.search(r'^\[ee\] halted: (.*)$', log_text, re.M)
            added = add_new_entries(entries, os.path.join(game, 'misses.txt'))
            rewritten = add_new_entries(dynamic, os.path.join(game, 'code_patches.txt'))
            print('round %d: %s, %d new entry points, %d new window images, %d calls the game rewrites' % (
                round_number, halted.group(1) if halted else 'ran to the end', added, captured, rewritten), flush=True)
            if not added and not captured and not rewritten:
                break
            translate()
        print('frames of the last run are in games/%s/shots, its log in games/%s/explore.log' % (name, name))
    else:
        print('skipped')

    step('[5/6] vector unit programs')
    if glob.glob(os.path.join(game, 'vu1', '*.bin')):
        result = run([vurecomp, os.path.join(game, 'vu1'), generated], capture_output=True, text=True)
        if result.returncode != 0:
            sys.stderr.write(result.stdout + result.stderr)
            fail('vurecomp failed')
        print((result.stdout.strip().splitlines() or [''])[-1])
    else:
        print('none recorded, the native runner interprets them')

    step('[6/6] builds')
    build_native(native, generated, game_flags)
    play = [os.path.relpath(os.path.join(native, 'ps2run' + EXE), ROOT), os.path.relpath(elf, ROOT),
            '--disc', os.path.relpath(iso, ROOT), '--window']
    if os.path.isfile(os.path.join(game, 'patches.txt')):
        play += ['--patches', os.path.relpath(os.path.join(game, 'patches.txt'), ROOT)]
    print()
    print('Play it natively:  ' + (subprocess.list2cmdline(play) if WINDOWS else shlex.join(play)))
    if args.ui:
        step('building the runner with the main menu')
        build_native(native + '-ui', generated, game_flags, ui=True)
        menu = os.path.relpath(os.path.join(native + '-ui', 'ps2run' + EXE), ROOT)
        print('With the main menu: ' + menu + ' (choose the disc image there)')


if __name__ == '__main__':
    main()
