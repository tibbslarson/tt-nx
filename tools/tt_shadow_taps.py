#!/usr/bin/env python3
"""tt-nx (2026-11-30, tt_renut_shadow_taps): half the shadow-map taps of Renut's pixel shaders, behind a switch.

Table Tennis's shadow receivers sample each shadow map 8 times per pixel (a Poisson pattern), in two groups of four
depth fetches into the lanes of one register each:

    r5.x = tfetch2D(ShadowDepthTextureSampler_..., r12.xy, ...).x;   ... r5.w  (group 1)
    r9.x = tfetch2D(ShadowDepthTextureSampler_..., r11.xy, ...).x;   ... r9.w  (group 2)

then compare every tap with the pixel's depth and average them. This pass rewrites each tap of a second group as

    r9.x = (g_ttShadowTaps != 0u) ? r5.x : tfetch2D(...).x;

so with specialization constant 910 at 1 (tt_renut_shadow_taps, render/pipeline.cpp) the second group repeats the first
group's depths: four taps, each counted twice, so the average keeps its scale; the driver drops the unused fetches.
At 0 (the default) the shader is the game's own. The pair is rewritten only when it is safe: the same sampler, both
groups complete (x, y, z and w), and nothing writes the first group's register between its first fetch and the second
group's last one. Everything else is left alone.

Runs between the translator's two runs (app/src/renut_engine/gpu/gpu.cmake), after tools/renut_early_alpha.py, on the
dumped pixel shaders' HLSL, in place. The shaders are game data (build tree only). Writes <dir>/../tt_shadow_taps.txt.

  python tools/tt_shadow_taps.py <folder of dumped ps_*.hlsl>
"""
import glob
import os
import re
import sys

FETCH = re.compile(r'^(\s*)(r\d+)\.([xyzw]) = (tfetch2D\((\w*Shadow\w*)_Texture2DDescriptorIndex,[^;]*\)\.x);\s*$')
MARK = 'g_ttShadowTaps'
# A shader rewritten before (shader_common.h, pasted into every shader, declares the constant itself).
DONE = '(g_ttShadowTaps != 0u) ?'


def write_to(line, reg):
    """Whether the line assigns to register reg (any lanes)."""
    return re.match(r'^\s*%s(\.[xyzw]+)?\s*=' % re.escape(reg), line) is not None


def rewrite(text):
    if DONE in text:
        return text, 0
    lines = text.split('\n')
    fetches = []  # (line index, indent, reg, lane, call, sampler)
    for i, line in enumerate(lines):
        m = FETCH.match(line)
        if m:
            fetches.append((i, m.group(1), m.group(2), m.group(3), m.group(4), m.group(5)))
    # Groups: four consecutive fetches of one sampler into the four lanes of one register.
    groups = []
    k = 0
    while k + 4 <= len(fetches):
        quad = fetches[k:k + 4]
        if len({f[2] for f in quad}) == 1 and len({f[5] for f in quad}) == 1 and sorted(f[3] for f in quad) == list('wxyz'):
            groups.append(quad)
            k += 4
        else:
            k += 1
    done = 0
    g = 0
    while g + 1 < len(groups):
        a, b = groups[g], groups[g + 1]
        reg_a, reg_b = a[0][2], b[0][2]
        ok = a[0][5] == b[0][5] and reg_a != reg_b
        if ok:
            first, last = a[0][0], b[-1][0]
            fetch_lines = {f[0] for f in a}
            for i in range(first, last + 1):
                if i not in fetch_lines and write_to(lines[i], reg_a):
                    ok = False
                    break
        if not ok:
            g += 1
            continue
        for (i, indent, reg, lane, call, sampler) in b:
            lines[i] = '%s%s.%s = (%s != 0u) ? %s.%s : %s;' % (indent, reg, lane, MARK, reg_a, lane, call)
        done += 1
        g += 2
    return '\n'.join(lines), done


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    shaders = pairs = 0
    report = []
    for path in sorted(glob.glob(os.path.join(folder, 'ps_*.hlsl'))):
        text = open(path, encoding='utf-8').read()
        new, n = rewrite(text)
        if n:
            open(path, 'w', encoding='utf-8', newline='\n').write(new)
            shaders += 1
            pairs += n
            report.append('%s: %d pair(s)' % (os.path.basename(path), n))
    out = os.path.join(os.path.dirname(os.path.abspath(folder.rstrip('/\\'))), 'tt_shadow_taps.txt')
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('tt_shadow_taps: %d shaders, %d pairs of shadow-tap groups\n' % (shaders, pairs))
        f.write('\n'.join(report) + '\n')
    print('tt_shadow_taps: %d shaders, %d pairs of shadow-tap groups (%s)' % (shaders, pairs, out))


if __name__ == '__main__':
    main()
