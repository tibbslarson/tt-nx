# tt-nx: Rockstar Games presents Table Tennis on Nintendo Switch (work in progress)

A port of the Xbox 360 game **Rockstar Games presents Table Tennis** to the Nintendo Switch by static recompilation:
the game's PowerPC code is translated to C++ with [ReXGlue](https://github.com/rexglue/rexglue-sdk), then built for
the PC (to test) and for the Switch.

**Status: step 3 of the plan, the project skeleton.** Nothing runs on the Switch yet. The goal of the next step is the
same game you already have from Table-Tennis-Rockstar-PC, built from this tree on Windows.

You need your own unmodified retail **Table Tennis ISO** (title ID `545407DF`). Nothing from the game is in this
repository, and nothing made from it ever goes in: the extracted files, the generated code and the built program stay
on your computer.

## Where everything comes from

| Folder | From | What it is |
|---|---|---|
| `sdk/` | [sa2-nx](https://github.com/ChanseyIsTheBest/sa2-nx) at `baf523b` | ReXGlue v0.10.0 with the Switch (Horizon) layer. One tt-nx change: `patches/README.md` |
| `tools/` | sa2-nx at `baf523b` | Build, codegen, sweep and Switch scripts. Many are SA2-specific and are not used yet |
| `tools/tt_post_codegen.py`, `tools/win/tt_codegen.ps1` | tt-nx | Codegen for this game and the XAM hook redirection |
| `app/overrides.toml`, `app/tabletennis_manifest.toml` | [Table-Tennis-Rockstar-PC](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC) at `b1e0ad1` | The functions the code generator misses, found by davidptrssvea and ThisIsAkill |
| `app/src/` | tt-nx, after sa2-nx's `app/src/sa2_app.h` and the PC recomp's `src/main.cpp` | The application: paths, startup settings, XAM sign-in hooks |

Not taken from the PC recomp: its launcher, installer, updater, frame pacer, photo mode, achievements UI, network
play and the hash-checked edits of generated functions (`tools/native_edits.json`). See `docs/building.md`, "Known
gaps".

## Build

[docs/building.md](docs/building.md): extract the ISO, build the code generator, translate, build and run on the PC.

## Licence

GPL-3.0 (`LICENSE`), as sa2-nx. `sdk/` stays BSD-3-Clause. The parts from Table-Tennis-Rockstar-PC and
Table-Tennis-Linux are MIT: see `THIRD_PARTY_NOTICES.md`.
