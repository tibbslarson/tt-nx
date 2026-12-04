# Table Tennis NX on the Switch

The folder `sdmc:/switch/tt-nx` holds:

- `tabletennis.nro`, the game;
- `tabletennis.toml`, your settings (written with the defaults when missing);
- `game_root.nxpack` and `game_root.nxidx`, your game files packed by `tools\win\package_switch.ps1 -IncludeGame`;
- `logs/`, written while the game runs.

## Starting it

Start it from the homebrew menu **opened through a game** (hold R while starting any game you own, with Atmosphère's
default override). The album applet gives homebrew too little memory for a recompiled Xbox 360 game: it fails at start.

To play again after quitting, close the game you started it through (Home, then X) and hold R on a game again.
Starting it a second time from the same homebrew menu, or opening and closing it straight away, can also leave it
short of memory, and it fails at start in the same way.

## When something goes wrong

Send the newest file in `sdmc:/switch/tt-nx/logs/`. Crash reports from Atmosphère are in `sdmc:/atmosphere/crash_reports/`.

The first start of a new build compiles shader variants on a background core: short hitches in the first minutes are
expected.
