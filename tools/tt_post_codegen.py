#!/usr/bin/env python3
"""tt-nx's post-codegen step: redirects three XAM imports of the generated game code to app/src/tt_xam_hooks.cpp.

Run after EVERY codegen: tools/win/tt_codegen.ps1 calls it, and app/CMakeLists.txt appends it to the build's own
codegen command (the PC build re-runs the generator by itself when an input changes, which rewrites the pch).

What it does: appends a block of #defines to app/generated/default/tabletennis_pch.h, so every generated call of
__imp__XamUserGetSigninState, __imp__XamUserCheckPrivilege and __imp__XamShowSigninUI goes to the hook instead.
This is the same redirection Table-Tennis-Rockstar-PC makes (tools/native_edits.json, its "tabletennis_pch.h" entry),
done by pattern instead of by byte offset, because sa2-nx's SDK fork does not generate byte-identical code.

Idempotent: a second run changes nothing. It does not touch any function body.

  python tools/tt_post_codegen.py [--gen app/generated/default]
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
    args = parser.parse_args()

    pch = args.gen / "tabletennis_pch.h"
    if not pch.is_file():
        sys.exit(f"tt_post_codegen: {pch} not found; run the code generator first")
    text = pch.read_text(encoding="utf-8")
    if MARKER_BEGIN in text:
        print(f"tt_post_codegen: hooks already in {pch.name}, nothing to do")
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
