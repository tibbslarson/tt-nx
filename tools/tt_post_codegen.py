#!/usr/bin/env python3
"""tt-nx's post-codegen step: redirects three XAM imports of the generated game code to app/src/tt_xam_hooks.cpp.

Run after EVERY codegen: tools/win/tt_codegen.ps1 calls it, and app/CMakeLists.txt appends it to the build's own
codegen command (the PC build re-runs the generator by itself when an input changes, which rewrites the pch).

What it does: appends a block of #defines to app/generated/default/tabletennis_pch.h, so every generated call of
__imp__XamUserGetSigninState, __imp__XamUserCheckPrivilege and __imp__XamShowSigninUI goes to the hook instead.
This is the same redirection Table-Tennis-Rockstar-PC makes (tools/native_edits.json, its "tabletennis_pch.h" entry),
done by pattern instead of by byte offset, because sa2-nx's SDK fork does not generate byte-identical code.

Then (tt-nx, 2026-11-26: the first CPU steps of sa2-nx's "optimised" flavour, all generic and idempotent) unless
--classic is given:
  - tools/pch_no_volatile.py   guest memory without volatile, so GCC can keep values in registers
  - tools/loop_barriers.py     REQUIRED with it: a compiler barrier in every guest loop that polls memory
  - tools/loop_locals.py       the ctx registers a call-free loop uses as C++ locals for the length of the loop
  - tools/leaf_locals.py       the same for leaf functions with loops
Round 2 (2026-11-27, with sa2-nx's generator options in app/codegen_flavor.toml) adds, in sa2-nx's order:
  - tools/direct_calls.py      calls to unhooked functions as direct calls, so GCC can inline them
  - tools/guest_cas.py         lwarx/stwcx. loops as one compare-and-swap
  - tools/flush_mode_flow.py   flush-mode checks proven by control flow dropped (entry modes from out/default_image.bin)
  - tools/vec_byteswap.py      the byte reversal of vector loads and stores as one permutation
  - tools/pch_neon_shuffles.py constant word shuffles as one permutation on AArch64
On the Switch the workers' hottest functions (the vector maths cluster sub_82337008..sub_82340DB8) stored every VMX
result back to ctx.vN: 241 such stores in sub_82340DB8 alone (the console profile of 2026-11-26).

Idempotent: a second run changes nothing.

  python tools/tt_post_codegen.py [--gen app/generated/default] [--classic]
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MARKER_BEGIN = "// ---- tt-nx: XAM hooks (tools/tt_post_codegen.py) ----"
MARKER_END = "// ---- tt-nx: end of XAM hooks ----"
HOOKS = ("XamUserGetSigninState", "XamUserCheckPrivilege", "XamShowSigninUI")


def hook_block(newline):
    lines = [MARKER_BEGIN]
    for name in HOOKS:
        lines.append(f'extern "C" void Tabletennis_{name}_Hook(PPCContext& ctx, uint8_t* base);')
        lines.append(f"#define __imp__{name} Tabletennis_{name}_Hook")
    lines.append(MARKER_END)
    return newline.join(lines) + newline


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--gen", type=Path, default=ROOT / "app" / "generated" / "default")
    parser.add_argument("--classic", action="store_true", help="only the XAM hooks, none of the CPU steps")
    args = parser.parse_args()
    add_hooks(args)
    if not args.classic:
        cpu_steps(args.gen)


def cpu_steps(gen):
    import os
    import subprocess
    env = dict(os.environ)
    env.setdefault("REXSDK_DIR", str(ROOT / "sdk"))
    pch = gen / "tabletennis_pch.h"
    image = ROOT / "out" / "default_image.bin"
    xex = ROOT / "assets" / "game_root" / "default.xex"
    # sa2-nx's order (its tools/post_codegen.py). Round 2 (2026-11-27) adds direct calls (unhooked callees can be
    # inlined), the guest compare-and-swap, the flush-mode proofs, the vector byte swaps and the NEON shuffles.
    # Round 4: as in sa2-nx, the late rewrites are taken back out first on a tree processed before, so every analysis
    # reads the text it was written for (without this a second run changed 83 files: flush_mode_flow kept checks it
    # had proved on the first run, because it then read the inline copies of inline_leaves).
    # 2026-11-29: every file's content and time before the steps. The late rewrites come out first and go back in
    # last, so a tree processed before ends with the same text but new file times, which made the build compile
    # everything again (and broke the PC build's precompiled header when the build re-ran this step): a file whose
    # text ends the same gets its old time back.
    import hashlib
    before = {}
    for f in gen.iterdir():
        if f.suffix in (".cpp", ".h") and f.is_file():
            before[f] = (hashlib.sha1(f.read_bytes()).digest(), f.stat().st_mtime_ns)
    # 2026-11-29: the store cards (the last step, below) come out first of all, as in sa2-nx.
    for step in (["store_cards.py", "--gen", str(gen), "--hot", "-", "--restore"],
                 ["inline_leaves.py", "--gen", str(gen), "--restore"],
                 ["vsel_neon.py", "--gen", str(gen), "--restore"]):
        result = subprocess.run([sys.executable, str(ROOT / "tools" / step[0]), *step[1:]], cwd=ROOT, env=env)
        if result.returncode != 0:
            sys.exit(f"tt_post_codegen: {step[0]} --restore failed ({result.returncode})")
    for step in (["pch_no_volatile.py", str(pch)],
                 # REQUIRED with pch_no_volatile.py: without barriers GCC turns guest polling loops into infinite loops.
                 ["loop_barriers.py", str(gen)],
                 ["direct_calls.py", "--redo", "--gen", str(gen)],
                 ["guest_cas.py", "--gen", str(gen)],
                 ["flush_mode_flow.py", "--redo", "--gen", str(gen), *(["--image", str(image)] if image.is_file() else [])],
                 ["vec_byteswap.py", "--gen", str(gen)],
                 ["pch_neon_shuffles.py", str(pch)],
                 # Round 4 (2026-11-27): sa2-nx's second-round steps. ro_constants before float_loads (it folds the
                 # integer form of a float load); --xex keeps the loader-written import records as loads.
                 *([["ro_constants.py", "--gen", str(gen), "--image", str(image), "--xex", str(xex)]]
                   if image.is_file() and xex.is_file() else []),
                 ["float_loads.py", "--gen", str(gen)],
                 ["pch_cold_traps.py", str(pch)],
                 ["loop_locals.py", "--gen", str(gen)],
                 ["leaf_locals.py", "--gen", str(gen)],
                 # banjo-nx's codegen round, after leaf_locals (they read its forms), in sa2-nx's order. Left out:
                 # fp_sign_ops (its folds are exact only while the game never selects round-up / round-down, not
                 # checked for TT), inline_memcalls (needs TT's own memcpy / memset addresses), indirect_calls (needs
                 # a promotions file) and localize_native (needs a list and hook files).
                 ["vperm_one_source.py", "--gen", str(gen)],
                 ["single_floats.py", "--gen", str(gen)],
                 ["vec_unaligned_stores.py", "--gen", str(gen)],
                 ["vsel_neon.py", "--gen", str(gen)],
                 # Then inline copies of the tiny leaves each file calls in another.
                 ["inline_leaves.py", "--gen", str(gen)],
                 # Last of all (2026-11-29, banjo-nx's CPU proposal 1 as sa2-nx has it): the store cards, after the
                 # inline copies. Every guest store outside the stack marks its 4 KB page, so Renut proves its cached
                 # vertex and index copies by the pages' cards (banjo_renut_store_cards) instead of hashing them all
                 # after every kick. REX_STORE_CARDS_OFF compiles the marks out. TT has no localized copies (--hot -).
                 ["store_cards.py", "--gen", str(gen), "--hot", "-"],
                 # 2026-11-29: the localized copies of app/src/tt_native_vmx.cpp, from the final text (cards included):
                 # app/generated/default/tt_localized_vmx.inc.
                 ["tt_localize_vmx.py", "--gen", str(gen), "--func", "sub_82339240", "--inline", "sub_82337008"]):
        result = subprocess.run([sys.executable, str(ROOT / "tools" / step[0]), *step[1:]], cwd=ROOT, env=env)
        if result.returncode != 0:
            sys.exit(f"tt_post_codegen: {step[0]} failed ({result.returncode})")
    kept = 0
    for f, (digest, mtime) in before.items():
        if f.is_file() and f.stat().st_mtime_ns != mtime and hashlib.sha1(f.read_bytes()).digest() == digest:
            os.utime(f, ns=(mtime, mtime))
            kept += 1
    print(f"tt_post_codegen: {kept} files with the same text as before keep their old times")


def add_hooks(args):

    pch = args.gen / "tabletennis_pch.h"
    if not pch.is_file():
        sys.exit(f"tt_post_codegen: {pch} not found; run the code generator first")
    text = pch.read_text(encoding="utf-8")
    if MARKER_BEGIN in text:
        print(f"tt_post_codegen: hooks already in {pch.name}")
        return
    # sa2-nx's SDK declares the imports in tabletennis_funcs*.h (DECLARE_REX_FUNC), not in the pch: look in every
    # generated header and source. A name the game does not import at all is only a note.
    generated = "".join(path.read_text(encoding="utf-8", errors="replace")
                        for path in sorted(args.gen.glob("*.h")) + sorted(args.gen.glob("*.cpp")))
    missing = [name for name in HOOKS if f"__imp__{name}" not in generated]
    if missing:
        print("tt_post_codegen: note: the generated code never calls " + ", ".join(missing) +
              "; those hooks have nothing to redirect")
    newline = "\r\n" if "\r\n" in text else "\n"
    if not text.endswith(("\n", "\r\n")):
        text += newline
    pch.write_text(text + newline + hook_block(newline), encoding="utf-8", newline="")
    print(f"tt_post_codegen: added {len(HOOKS)} XAM hooks to {pch.name}")


if __name__ == "__main__":
    main()
