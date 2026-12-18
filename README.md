# tt-nx: Rockstar Games presents Table Tennis on Nintendo Switch

A port of the Xbox 360 game **Rockstar Games presents Table Tennis** to the Nintendo Switch by static recompilation:
the game's PowerPC code is translated to C++ with [ReXGlue](https://github.com/rexglue/rexglue-sdk), then built for
the PC (to test) and for the Switch.

Development: I have some fond memories of playing Table Tennis with my buddies back in the day. I have been interested in being in being able to play it and other Xbox360 (also PS2) games on the hardware I currently have. This project was heavily supported by AI (Claude), as I have limited coding experience. I have been using it as a learning project. 

Thanks to: 
Table-Tennis-Rockstar-PC by davidptrssvea: the PC recomp this port is built on.
sa2-nx by ChanseyIsTheBest: the porting recipe and the Switch build setup.
reNut by masterspike52: the native renderer that makes it run well on Switch.
ReXGlue: the Xbox 360 recompiler underneath all of these projects.

**Status: playable on the Switch** (December 2026). Matches, menus and sound work. Matches run at about 50-52 fps
docked with an overclock (the GPU is the limit), with the picture the game draws on the Xbox 360: 1280x720, scaled
to the TV.

## Build

[docs/building.md](docs/building.md) walks through it: the tools to install, unpacking your ISO, translating the
game, building and playing the PC version once to collect its shaders, then building the Switch app and the SD card
folder. Everything is built on your own computer from your own ISO; no built program or game file is shared.

## Speed, and why an overclock is recommended

| Mode | Clocks | Speed in a match |
|---|---|---|
| Docked | overclocked with sys-clk | about 50-52 fps |
| Handheld | stock | about 25 fps: too slow to play well |
| Handheld | stock, drawn at 480 lines (test build) | about 30 fps |
| Handheld | overclocked with sys-clk, plugged in | about 45-47 fps |
| Handheld | overclocked with sys-clk, on battery (a lower GPU clock in that profile) | about 37 fps |

Stability: A couple of hours of matches docked and handheld (December 2026), switching modes mid-match, without a
crash.

The recommendation for **both modes** is an overclock with [sys-clk](https://github.com/retronx-team/sys-clk), the
GPU at your docked clock in handheld too. An overclock is unofficial, runs the console warmer and drains the battery
faster in handheld: your choice, at your own risk. The game sets no clocks of its own; the one exception is when
Reverse-NX makes it run docked in your hands, where it asks sys-clk for your profile's docked clocks
(`sdk/src/ui/switch_sysclk.cpp`).

sys-clk keeps separate handheld profiles for **on battery** and **charging**: give both the same GPU clock. Some
sys-clk versions also cap the GPU on battery unless higher clocks are allowed in their settings.

Start it by holding R on a game you own (title takeover). Started from the album, it gets too little memory: it
says so and exits.

The settings that gave this speed are the Switch build's defaults (2x anti-aliasing for the scene instead of the
game's 4x, the busy game threads placed on their own cores, native versions of the hottest cloth functions); a
missing `tabletennis.toml` is written with them. `docs/switch-testing.md` says how to start the game and what to send
when something goes wrong.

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
play and the hash-checked edits of generated functions (`tools/native_edits.json`). See `docs/dev-notes.md`, "Known
gaps".

## Licence

GPL-3.0 (`LICENSE`), as sa2-nx. `sdk/` stays BSD-3-Clause. The parts from Table-Tennis-Rockstar-PC and
Table-Tennis-Linux are MIT: see `THIRD_PARTY_NOTICES.md`.
