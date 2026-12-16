"""Prototype: describe recorded VU1 programs as pieces of the game's own executable.

recipe <vu1 dir> <elf> <recipe.txt>   write a recipe (addresses, lengths, keys only; no code bytes)
build  <recipe.txt> <elf> <out dir>   rebuild the 16 KiB images from the player's executable
"""
import os
import struct
import sys

MASK = 16383


def major(lo): return lo >> 25
def is_branch(lo):
    op = major(lo)
    return op in (0x20, 0x21, 0x24, 0x25) or (0x28 <= op <= 0x2F and op not in (0x2A, 0x2B))
def is_jr(lo): return major(lo) in (0x24, 0x25)
def uncond(lo): return major(lo) in (0x20, 0x21)
def links(lo): return major(lo) in (0x21, 0x25)
def target(lo, pc):
    imm = ((lo << 21) & 0xFFFFFFFF)
    imm = (imm - (1 << 32) if imm & 0x80000000 else imm) >> 21
    return (pc + 8 + imm * 8) & MASK


def words(code, pc): return struct.unpack_from('<II', code, pc)


def reachable(code, entry):
    seen = bytearray((MASK + 1) // 8)
    work, out = [entry & MASK], []
    while work:
        pc = work.pop()
        stop_after = -1
        for _ in range(4096):
            if seen[pc >> 3]: break
            seen[pc >> 3] = 1
            out.append(pc)
            if stop_after == 0: break
            if stop_after > 0: stop_after -= 1
            lo, hi = words(code, pc)
            if hi & 0x40000000: stop_after = 0
            if not (hi & 0x80000000) and is_branch(lo):
                if not is_jr(lo): work.append(target(lo, pc))
                if links(lo): work.append((pc + 16) & MASK)
                if uncond(lo) or is_jr(lo): stop_after = 0
            pc = (pc + 8) & MASK
    return sorted(out)


def key_of(code, pcs, entry):
    h = 0xCBF29CE484222325 ^ entry
    for pc in pcs:
        lo, hi = words(code, pc)
        for v in (pc, lo, hi):
            for i in range(4):
                h ^= (v >> (i * 8)) & 0xFF
                h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def covered(code, entry):
    """pcs vurecomp reads: reachable from the entry and from the call targets it adds."""
    pcs = set(reachable(code, entry))
    for pc in list(pcs):
        lo, hi = words(code, pc)
        if hi & 0x80000000: continue
        op = lo >> 25
        if op in (0x21, 0x25): pcs |= set(reachable(code, (pc + 16) & MASK))
        if op == 0x08 and ((lo >> 11) & 15) == 0: pcs |= set(reachable(code, ((((lo >> 10) & 0x7800) | (lo & 0x7FF)) * 8) & MASK))
    # one instruction past each, read by the delay-slot checks
    # neighbours: the delay-slot checks read one ahead, the stall model looks back along fall-through paths
    return sorted(pcs | {(p + d) & MASK for p in pcs for d in range(-64, 16, 8)})


def runs(pcs):
    out = []
    for pc in pcs:
        if out and out[-1][0] + out[-1][1] == pc: out[-1][1] += 8
        else: out.append([pc, 8])
    return out


def recipe(vu_dir, elf_path, out_path):
    elf = open(elf_path, 'rb').read()
    lines, missing, pieces = [], 0, 0
    for name in sorted(os.listdir(vu_dir)):
        if not name.endswith('.bin'): continue
        key, entry = name[:-4].split('_')
        entry = int(entry, 16)
        code = open(os.path.join(vu_dir, name), 'rb').read()
        parts = []
        for start, length in runs(covered(code, entry)):
            at = start
            while at < start + length:
                rest = start + length - at
                lo, hi = 0, rest // 8  # longest found prefix, in instructions
                while lo < hi:
                    mid = (lo + hi + 1) // 2
                    if elf.find(code[at:at + mid * 8]) >= 0: lo = mid
                    else: hi = mid - 1
                if lo == 0:
                    missing += 1
                    parts.append('%x:-:8' % at)  # not in the executable
                    at += 8
                    continue
                n = lo * 8
                parts.append('%x:%x:%x' % (at, elf.find(code[at:at + n]), n))
                pieces += 1
                at += n
        lines.append('%s %x %s' % (key, entry, ' '.join(parts)))
    open(out_path, 'w').write('\n'.join(lines) + '\n')
    print('programs %d, pieces %d, instructions not in the executable %d' % (len(lines), pieces, missing))


def build(recipe_path, elf_path, out_dir):
    elf = open(elf_path, 'rb').read()
    os.makedirs(out_dir, exist_ok=True)
    ok = bad = 0
    for line in open(recipe_path):
        key, entry, *parts = line.split()
        code = bytearray(MASK + 1)
        complete = True
        for p in parts:
            vu, off, n = p.split(':')
            if off == '-': complete = False; continue
            vu, off, n = int(vu, 16), int(off, 16), int(n, 16)
            code[vu:vu + n] = elf[off:off + n]
        entry = int(entry, 16)
        if complete and '%016X' % key_of(code, reachable(code, entry), entry) == key.upper():
            open(os.path.join(out_dir, '%s_%04X.bin' % (key, entry)), 'wb').write(code)
            ok += 1
        else:
            bad += 1
    print('rebuilt %d, not rebuilt %d' % (ok, bad))


if __name__ == '__main__':
    {'recipe': recipe, 'build': build}[sys.argv[1]](*sys.argv[2:])
