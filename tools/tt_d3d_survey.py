#!/usr/bin/env python3
"""Step 6, first pass: where Table Tennis keeps its Direct3D, and which functions are the anchors to name first.

The game links its own copy of the XDK's Direct3D as one block of functions. sa2-nx found SA2's block by matching it
against a game whose functions were already named (tools/d3d_match.py, which needs that game's files). tt-nx has no
such reference, so this starts from what Direct3D cannot hide:

  1. the library versions in default.xex's header: the exact Direct3D (D3D9) and XDK build the game was made with;
  2. the kernel's video functions (Vd*): only Direct3D calls them. VdSwap is called by D3DDevice_Swap,
     VdInitializeRingBuffer and VdEnableRingBufferRPtrWriteBack by device creation / SetRingBufferParameters, and so on;
  3. the functions that read or write GPU registers directly (MMIO): the ring's KickOff writes the write pointer;
  4. the block's range from those, and the block's API surface (functions inside it called from outside it), as
     tools/d3d_surface.py prints it for SA2.

The report holds addresses, counts and import names only, no game code, so it can be shared.

  python tools/tt_d3d_survey.py [--xex assets/game_root/default.xex] [--out out/tt_d3d_survey.txt]
                                [--lo 0x8.. --hi 0x8..]     (override the guessed range)
"""
import argparse
import collections
import io
import os
import struct
import sys
from contextlib import redirect_stdout

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import d3d_surface  # noqa: E402  (its parse() reads app/generated/default, the same tree tt-nx writes)


def xex_static_libraries(path):
    """XEX2 optional header 0x000200FF: (name, major, minor, build, qfe) of each library the game was linked with."""
    data = open(path, 'rb').read(0x10000)
    if data[:4] != b'XEX2':
        sys.exit(f'{path} is not an XEX2 file')
    count = struct.unpack_from('>I', data, 0x14)[0]
    for i in range(count):
        key, value = struct.unpack_from('>II', data, 0x18 + 8 * i)
        if key == 0x000200FF:
            size = struct.unpack_from('>I', data, value)[0]
            libs = []
            for off in range(value + 4, value + size - 15, 16):
                name = data[off:off + 8].split(b'\0')[0].decode('ascii', 'replace')
                major, minor, build = struct.unpack_from('>HHH', data, off + 8)
                qfe = data[off + 15]
                libs.append((name, major, minor, build, qfe))
            return libs
    return []


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--xex', default=os.path.join(ROOT, 'assets', 'game_root', 'default.xex'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'tt_d3d_survey.txt'))
    ap.add_argument('--lo')
    ap.add_argument('--hi')
    a = ap.parse_args()
    if not os.path.isdir(d3d_surface.GEN):
        sys.exit(f'{d3d_surface.GEN} not found: run tools\\win\\tt_codegen.ps1 first')

    buf = io.StringIO()
    with redirect_stdout(buf):
        print('== 1. Libraries the game was linked with (default.xex header) ==')
        libs = xex_static_libraries(a.xex)
        for name, major, minor, build, qfe in libs:
            note = '   <- Direct3D (SA2: 2.0.21076, N&B: 2.0.7645)' if name.upper().startswith('D3D') else ''
            print(f'  {name:8} {major}.{minor}.{build}.{qfe}{note}')
        if not libs:
            print('  (no static library list in the header)')

        funcs = d3d_surface.parse()
        addrs = sorted(funcs)
        callers = collections.defaultdict(list)
        for f, d in funcs.items():
            for c in d['calls']:
                if c.startswith('sub_'):
                    callers[int(c[4:], 16)].append(f)
        print(f'\n{len(addrs)} functions in the generated code')

        print('\n== 2. Functions that call the kernel\'s video functions (Vd*): only Direct3D does ==')
        vd = collections.defaultdict(set)  # function -> Vd imports
        for f, d in funcs.items():
            for c in d['calls']:
                if c.startswith('__imp__Vd'):
                    vd[f].add(c[7:])
        for f in sorted(vd):
            print(f'  sub_{f:08X}  callers {len(callers.get(f, [])):3d}  lines {funcs[f]["lines"]:5d}  '
                  f'{", ".join(sorted(vd[f]))}')
        if not vd:
            print('  (none found)')

        print('\n== 3. Functions that read or write GPU registers directly (MMIO) ==')
        mmio = [f for f in addrs if funcs[f]['mmio']]
        for f in mmio:
            print(f'  sub_{f:08X}  mmio {funcs[f]["mmio"]:2d}  callers {len(callers.get(f, [])):3d}  '
                  f'lines {funcs[f]["lines"]:5d}')
        if not mmio:
            print('  (none found)')

        # Only the Vd* callers place the range: other hardware code (audio, XMA) touches registers too.
        anchors = sorted(vd)
        if a.lo and a.hi:
            lo, hi = int(a.lo, 16), int(a.hi, 16)
            how = 'given on the command line'
        elif anchors:
            lo, hi = anchors[0] & ~0xFFFF, (anchors[-1] + 0x10000) & ~0xFFFF
            how = 'from the Vd* functions, rounded out to 64 KB: a first guess, --lo/--hi to change it'
        else:
            lo = hi = 0
            how = 'no anchors found'
        print(f'\n== 4. Direct3D range [{lo:08X}, {hi:08X}) ({how}) ==')
        if hi > lo:
            spread = [f for f in anchors if not lo <= f < hi]
            inside = [x for x in addrs if lo <= x < hi]
            print(f'  {len(inside)} functions in the range; anchors outside it: '
                  f'{", ".join(f"sub_{f:08X}" for f in spread) or "none"}')
            entries = []
            for x in inside:
                outside = [c for c in callers.get(x, []) if not lo <= c < hi]
                if outside:
                    entries.append((x, outside))
            print('  Around each end of the range (a library block has its callers inside, game code outside):')
            for edge in (lo, hi):
                i = next((k for k, x in enumerate(addrs) if x >= edge), len(addrs))
                for x in addrs[max(0, i - 15):i + 15]:
                    cs = callers.get(x, [])
                    n_in = sum(1 for c in cs if lo <= c < hi)
                    imports = sorted({c[7:] for c in funcs[x]['calls'] if c.startswith('__imp__')})
                    print(f'    sub_{x:08X} {"IN " if lo <= x < hi else "out"}  callers in {n_in:3d} out '
                          f'{len(cs) - n_in:3d}  lines {funcs[x]["lines"]:5d}  {",".join(imports)[:60]}')
                print('    ---')
            print(f'  {len(entries)} of them are called from outside the range (the API surface the game uses),'
                  f' most called first:')
            for x, outside in sorted(entries, key=lambda e: -len(e[1])):
                d = funcs[x]
                imports = sorted({c[7:] for c in d['calls'] if c.startswith('__imp__')})
                print(f'  sub_{x:08X}  sites {len(outside):4d} from {len(set(outside)):3d} fns  lines {d["lines"]:5d}'
                      f'  mmio {d["mmio"]:2d}  ind {d["indirect"]:2d}  {",".join(imports)[:70]}')

    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    open(a.out, 'w', encoding='utf-8').write(buf.getvalue())
    lines = buf.getvalue().splitlines()
    print('\n'.join(lines[:60]))
    if len(lines) > 60:
        print(f'... {len(lines) - 60} more lines')
    print(f'\nfull report: {a.out}')


if __name__ == '__main__':
    main()
