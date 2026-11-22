#!/usr/bin/env python3
"""Step 6: which functions write which GPU command packets (PM4 type 3), from the generated code.

Direct3D builds each packet header as a constant: 0xC0000000 | (dword count - 1) << 16 | opcode << 8 | predicate bit.
The PPC listing in the generated code's comments builds it with `lis` and then `ori` / `addi`, so following those two
instructions per register finds every header. The opcode names the function's job: DRAW_INDX is a draw
(2 dwords: DrawVertices, 4: DrawIndexedVertices), DRAW_INDX_2 a draw of inline data (DrawVerticesUP, and the
internal blits of Clear and Resolve), INDIRECT_BUFFER the ring's KickOff, EVENT_WRITE_SHD a fence or Swap, ME_INIT the
ring's start-up.

Table Tennis's Direct3D (2.0.2417) sets the predicate bit on its draws (0xC0012201, not 0xC0012200).

  python tools/tt_d3d_packets.py [--gen app/generated/default]

Prints addresses, packet names and counts only (no game code).
"""
import argparse
import collections
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF = re.compile(r'^DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\) \{')
CALL = re.compile(r'(?<![\w])(sub_[0-9A-F]{8}|__imp__\w+)\(ctx, base\);')
LIS = re.compile(r'lis (r\d+),(-?\d+)$')
ORI = re.compile(r'(ori|addi) (r\d+),(r\d+),(-?\d+)$')
NAMES = {0x10: 'NOP', 0x21: 'REG_RMW', 0x22: 'DRAW_INDX', 0x23: 'VIZ_QUERY', 0x26: 'WAIT_FOR_IDLE', 0x27: 'IM_LOAD',
         0x2B: 'IM_LOAD_IMMEDIATE', 0x2D: 'SET_CONSTANT', 0x2F: 'LOAD_ALU_CONSTANT', 0x36: 'DRAW_INDX_2',
         0x37: 'INDIRECT_BUFFER_PFD', 0x3B: 'INVALIDATE_STATE', 0x3C: 'WAIT_REG_MEM', 0x3D: 'MEM_WRITE',
         0x3E: 'REG_TO_MEM', 0x3F: 'INDIRECT_BUFFER', 0x45: 'COND_WRITE', 0x46: 'EVENT_WRITE', 0x48: 'ME_INIT',
         0x54: 'INTERRUPT', 0x55: 'SET_CONSTANT2', 0x58: 'EVENT_WRITE_SHD', 0x59: 'EVENT_WRITE_EXT',
         0x5A: 'EVENT_WRITE_CFL', 0x5B: 'EVENT_WRITE_ZPD'}


def parse(gen):
    funcs = {}
    for path in glob.glob(os.path.join(gen, '*_recomp.*.cpp')):
        cur = None
        for line in open(path, encoding='utf-8', errors='replace'):
            m = DEF.match(line)
            if m:
                cur = int(m.group(1), 16)
                funcs[cur] = {'asm': [], 'calls': []}
                continue
            if cur is None:
                continue
            if line.startswith('}'):
                cur = None
                continue
            if line.startswith('\t// '):
                funcs[cur]['asm'].append(line[4:].strip())
            funcs[cur]['calls'] += CALL.findall(line)
    return funcs


def packets(asm):
    reg, found = {}, set()
    for a in asm:
        value = None
        m = LIS.match(a)
        if m:
            value = (int(m.group(2)) << 16) & 0xFFFFFFFF
            reg[m.group(1)] = value
        else:
            m = ORI.match(a)
            if m and m.group(3) in reg:
                imm, high = int(m.group(4)), reg[m.group(3)]
                value = (high | (imm & 0xFFFF)) if m.group(1) == 'ori' else (high + imm) & 0xFFFFFFFF
        if value is not None and value >> 30 == 3 and value & 0xFE == 0:
            op, count = (value >> 8) & 0x7F, ((value >> 16) & 0x3FFF) + 1
            if op > 2 and count <= 64:
                found.add((op, count))
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated', 'default'))
    a = ap.parse_args()
    funcs = parse(a.gen)
    callers = collections.defaultdict(set)
    for f, d in funcs.items():
        for c in d['calls']:
            if c.startswith('sub_'):
                callers[int(c[4:], 16)].add(f)
    for f in sorted(funcs):
        p = packets(funcs[f]['asm'])
        if not p:
            continue
        imports = sorted({c[7:] for c in funcs[f]['calls'] if c.startswith('__imp__Vd')})
        print(f'sub_{f:08X}  callers {len(callers[f]):3d}  ins {len(funcs[f]["asm"]):4d}  '
              + ', '.join(f'{NAMES.get(o, hex(o))}/{n}' for o, n in sorted(p))
              + (f'  [{",".join(imports)}]' if imports else ''))


if __name__ == '__main__':
    main()
