#!/usr/bin/env python3
"""tt-nx (2026-11-29): "localized" copies of chosen recompiled functions for app/src/tt_native_vmx.cpp.

A copy is made mechanically from the generated C++ (app/generated/default, after every other post-codegen step, the
store cards included), so it runs exactly the same operations as the recompiled function, with three differences:
  - the guest registers it uses (ctx.rN, ctx.vN) live in C++ locals, loaded from ctx at entry; the copy writes them
    back at its return only when it runs on guest memory directly (a verify run leaves ctx as the original needs it);
  - the callees named with --inline are copied into it (their own locals in a block of their own, their labels
    renamed, their return a jump to the block's end), so the registers they share stay in locals across the call;
  - every guest memory access goes through a Memory object (the template parameter): DirectMemory in
    tt_native_vmx.cpp does what the generated macros do, OverlayMemory keeps the writes private for the verify mode.
The output is generated code (never committed): app/generated/default/tt_localized_vmx.inc. It refuses any construct
it does not know (another call, an indirect call, a memory form it has no rule for), so a codegen change cannot slip
through unconverted.

  python tools/tt_localize_vmx.py --gen app/generated/default --func sub_82339240 --inline sub_82337008
"""
import argparse
import glob
import os
import re
import sys


def find_body(gen, name):
    for p in sorted(glob.glob(os.path.join(gen, '*_recomp.*.cpp'))):
        t = open(p, encoding='utf-8').read()
        i = t.find('DEFINE_REX_FUNC(%s) {' % name)
        if i < 0:
            continue
        j = t.find('\n}\n', i)
        return t[t.index('\n', i) + 1:j]
    sys.exit('tt_localize_vmx: %s not found in %s' % (name, gen))


def args_at(text, start):
    """The arguments of the call whose '(' is text[start]: (list of argument strings, index after ')')."""
    depth, i, cur, out = 0, start + 1, '', []
    while i < len(text):
        c = text[i]
        if c in '([':
            depth += 1
        elif c in ')]':
            if depth == 0:
                out.append(cur.strip())
                return out, i + 1
            depth -= 1
        elif c == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
            i += 1
            continue
        cur += c
        i += 1
    sys.exit('tt_localize_vmx: unbalanced call')


MACROS = {
    'REX_LOAD_D_U16': lambda a: 'mem.Load16((u32)(%s) + (%s))' % (a[0], a[1]),
    'REX_LOAD_D_U32': lambda a: 'mem.Load32((u32)(%s) + (%s))' % (a[0], a[1]),
    'REX_LOAD_U16': lambda a: 'mem.Load16(%s)' % a[0],
    'REX_LOAD_U32': lambda a: 'mem.Load32(%s)' % a[0],
    'REX_STORE_D_U16': lambda a: 'mem.Store16((u32)(%s) + (%s), %s)' % (a[0], a[1], a[2]),
    'REX_STORE_D_U32': lambda a: 'mem.Store32((u32)(%s) + (%s), %s)' % (a[0], a[1], a[2]),
    'REX_STORE_U16': lambda a: 'mem.Store16(%s, %s)' % (a[0], a[1]),
    'REX_STORE_U32': lambda a: 'mem.Store32(%s, %s)' % (a[0], a[1]),
    'REX_STORE_D_U16_C': lambda a: '(mem.Store16((u32)(%s) + (%s), %s), mem.Card((u32)(%s) + (%s)))' % (
        a[0], a[1], a[2], a[0], a[1]),
    'REX_STORE_D_U32_C': lambda a: '(mem.Store32((u32)(%s) + (%s), %s), mem.Card((u32)(%s) + (%s)))' % (
        a[0], a[1], a[2], a[0], a[1]),
    'REX_STORE_U16_C': lambda a: '(mem.Store16(%s, %s), mem.Card(%s))' % (a[0], a[1], a[0]),
    'REX_STORE_U32_C': lambda a: '(mem.Store32(%s, %s), mem.Card(%s))' % (a[0], a[1], a[0]),
    'REX_CARD': lambda a: 'mem.Card(%s)' % a[0],
}
RAW_LOAD = 'simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR('
RAW_STORE = 'simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR('


def convert_memory(line):
    out = line
    # Vector loads and stores of guest memory.
    while RAW_STORE in out:
        i = out.index(RAW_STORE)
        a, j = args_at(out, out.index('(', i))
        # a[0] is '(simde__m128i*)REX_RAW_ADDR(X)', a[1] the value.
        m = re.fullmatch(r'\(simde__m128i\*\)REX_RAW_ADDR\((.*)\)', a[0])
        if not m:
            sys.exit('tt_localize_vmx: vector store form: ' + line.strip())
        out = out[:i] + 'mem.StoreRaw(%s, %s)' % (m.group(1), a[1]) + out[j:]
    while RAW_LOAD in out:
        i = out.index(RAW_LOAD)
        a, j = args_at(out, out.index('(', i))
        m = re.fullmatch(r'\(simde__m128i\*\)REX_RAW_ADDR\((.*)\)', a[0])
        if not m or len(a) != 1:
            sys.exit('tt_localize_vmx: vector load form: ' + line.strip())
        out = out[:i] + 'mem.LoadRaw(%s)' % m.group(1) + out[j:]
    # Scalar macros, longest names first.
    for name in sorted(MACROS, key=len, reverse=True):
        pat = re.compile(r'\b%s\(' % name)
        while True:
            m = pat.search(out)
            if not m:
                break
            a, j = args_at(out, m.end() - 1)
            out = out[:m.start()] + MACROS[name](a) + out[j:]
    if 'REX_RAW_ADDR' in out or re.search(r'\bREX_(LOAD|STORE)_', out):
        sys.exit('tt_localize_vmx: memory form without a rule: ' + line.strip())
    return out


REG = re.compile(r'\bctx\.((?:r|v)\d+)\b')


def convert(body, name, inline, regs, counter):
    lines = []
    for line in body.split('\n'):
        s = line.strip()
        if s.startswith('//') or not s:
            continue
        if s == 'REX_FUNC_PROLOGUE();':
            continue
        if 'REX_LEAF_LOCAL' in s or 'REX_LEAF_STORE' in s:
            sys.exit('tt_localize_vmx: %s uses leaf locals (not supported)' % name)
        m = re.fullmatch(r'(__imp__)?(sub_[0-9A-F]{8})\(ctx, base\);', s)
        if m:
            callee = m.group(2)
            if callee not in inline:
                sys.exit('tt_localize_vmx: %s calls %s, which is not inlined' % (name, callee))
            counter[0] += 1
            tag = 'i%d' % counter[0]
            sub = convert(inline[callee], callee, {}, regs, counter)
            sub = [re.sub(r'\bloc_(\w+)', r'%s_\1' % tag, l) for l in sub]
            sub = [l.replace('return;', 'goto %s_end;' % tag) for l in sub]
            lines.append('{  // %s, inlined' % callee)
            lines.extend('  ' + l for l in sub)
            lines.append('%s_end:;' % tag)
            lines.append('}')
            continue
        if re.search(r'\(ctx, base\)', s) or 'REX_CALL_INDIRECT' in s or 'ppc_trap' in s:
            sys.exit('tt_localize_vmx: %s: a call it cannot copy: %s' % (name, s))
        for r in REG.findall(s):
            regs.add(r)
        s = REG.sub(lambda m: 'c_' + m.group(1), s)
        s = convert_memory(s)
        lines.append(s)
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--gen', default='app/generated/default')
    ap.add_argument('--func', required=True)
    ap.add_argument('--inline', action='append', default=[])
    ap.add_argument('--out', default=None)
    a = ap.parse_args()
    out = a.out or os.path.join(a.gen, 'tt_localized_vmx.inc')
    inline = {n: find_body(a.gen, n) for n in a.inline}
    regs = set()
    body = convert(find_body(a.gen, a.func), a.func, inline, regs, [0])
    if body[-1] != 'return;':
        sys.exit('tt_localize_vmx: %s does not end with its return' % a.func)
    # Every return of the copy writes the registers back first (DirectMemory only).
    order = sorted(regs, key=lambda r: (r[0], int(r[1:])))
    wb = ' '.join('ctx.%s = c_%s;' % (r, r) for r in order)
    fixed = []
    for l in body:
        if l == 'return;' or l.endswith(' return;'):
            l = l.replace('return;', 'goto localized_return;')
        fixed.append(l)
    name = 'Localized_' + a.func[4:]
    text = ['// Generated by tools/tt_localize_vmx.py from %s (inlined: %s). Never committed.' % (
        a.func, ', '.join(a.inline) or 'none'),
        'template <typename Memory>',
        'void %s(PPCContext& ctx, uint8_t* base, Memory& mem) {' % name]
    for r in order:
        text.append('  %s c_%s = ctx.%s;' % ('PPCVRegister' if r[0] == 'v' else 'PPCRegister', r, r))
    text += ['  ' + l for l in fixed]
    text += ['localized_return:',
             '  if constexpr (Memory::kWritesBack) { %s }' % wb,
             '}', '']
    open(out, 'w', encoding='utf-8', newline='\n').write('\n'.join(text))
    print('tt_localize_vmx: %s -> %s (%d lines, %d registers, %s inlined)' % (
        a.func, out, len(text), len(order), len(a.inline)))


if __name__ == '__main__':
    main()
