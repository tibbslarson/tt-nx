# Building tt-nx

This guide turns your own copy of the game into a Switch homebrew app. Everything runs on a Windows PC. Nothing from
the game is in this repository, and nothing you build from it should be shared: the extracted files, the generated
code, the shaders and the `.nro` all stay on your computer and your SD card.

The first build takes a few hours, most of it the computer working on its own. You also play the PC version for a
while in the middle, to collect the game's shaders.

## What you need

**The game**
- An unmodified retail ISO of Rockstar Games presents Table Tennis for the Xbox 360 (title ID `545407DF`).

**A Windows 10 or 11 PC (64-bit)**, with:

| Tool | Notes |
|---|---|
| [Git for Windows](https://git-scm.com/download/win) | |
| [Python 3](https://www.python.org/downloads/) | Tested with 3.12. Tick "Add python.exe to PATH" when installing |
| [LLVM clang 20](https://github.com/llvm/llvm-project/releases) | Tested with 20.1.8. Unpack the Windows x64 build so that `C:\dev\_tools\llvm\bin\clang++.exe` exists (or set `$env:SA2_LLVM` to your folder) |
| [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) | Choose "Desktop development with C++". It brings the Windows libraries, CMake and Ninja |
| [devkitPro](https://devkitpro.org/wiki/Getting_Started) | The Switch homebrew toolchain. Install it to the default `C:\devkitPro`, then add the packages in step 7a |

**A Switch** running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere), with
[sys-clk](https://github.com/retronx-team/sys-clk) (step 8) and any game you own to start homebrew through.

## Before every session

Each step runs in **PowerShell**, one line at a time. A new PowerShell window starts in another folder, so every time
you open one, run these two lines first:

```powershell
cd C:\dev\tt-nx
. .\tools\win\env.ps1
```

The first line moves into the repository. The second sets up clang, CMake, Ninja and the Visual Studio libraries for
this window (it prints nothing when it works).

Many steps below use `tools\win\run.ps1`. It runs a command, saves everything it prints to the log file named first
(for example `out\pc_build.log`) and shows the last 40 lines. If a step fails, that log says why.

> If you have devkitPro installed, typing `git` in PowerShell may run devkitPro's copy, which reports every file as
> changed. Use Git for Windows by its full path: `& "C:\Program Files\Git\cmd\git.exe" status`.

## 1. Get the code (once)

```powershell
cd C:\dev
git clone https://github.com/tibbslarson/tt-nx
cd C:\dev\tt-nx
python tools\fetch_thirdparty.py
python tools\fetch_dxc.py
```

`fetch_thirdparty.py` downloads the parts of the ReXGlue SDK that are not stored in this repository.
`fetch_dxc.py` downloads Microsoft's shader compiler, which the renderer's build uses.

## 2. Unpack your game

```powershell
python tools\extract_iso.py "D:\path\to\Table Tennis.iso"
```

This reads the ISO (it never changes it) and copies the game's files to `assets\game_root`. At the end it prints the
title ID: it should be `545407DF`.

## 3. Build the code translator

This builds `rexglue`, the tool that turns the Xbox 360 code into C++. It takes 10 to 30 minutes.

```powershell
powershell -File tools\win\run.ps1 out\host_configure.log "cmake -S sdk -B out/host -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2"
```
```powershell
powershell -File tools\win\run.ps1 out\host_build.log "cmake --build out/host --target rexglue"
```

## 4. Translate the game

```powershell
powershell -File tools\win\tt_codegen.ps1
```

This writes the game as C++ into `app\generated`, with its log in `out\codegen.log`. The last lines should say how
many functions it wrote, then `tt_post_codegen: added 3 XAM hooks`.

## 5. Build the PC version and collect the shaders

The Switch build uses the shaders the game actually creates while it runs, so you play the PC version once with a
build that saves them.

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake --preset win-pc -S app"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake -S app -B out/pc -DTT_SHADER_CAPTURE=ON"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```

The first build compiles the whole game and takes a long time. Then start it:

```powershell
.\out\pc\tabletennis.exe
```

Play through the menus, a full match, training mode and a second venue if you can, then quit the game normally. The
shaders are saved to `out\tt_shader_capture`. This version draws with an emulated GPU, so it may run slowly. That's
expected.

## 6. Build the PC version with the new renderer

This build uses Renut, the renderer the Switch version uses, and prepares the shaders for it.

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake -S app -B out/pc -DTT_SHADER_CAPTURE=OFF -DTT_RENUT_RENDERER=ON"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```
```powershell
.\out\pc\tabletennis.exe --tt_renderer=renut
```

Play a match to check it draws correctly. Any shader the capture in step 5 missed is saved now, in
`out\pc\shader_capture`. If that folder has files in it, run the build line again so they are included.

## 7. Build the Switch version

### 7a. devkitPro packages (once)

Open devkitPro's MSYS2 terminal (`C:\devkitPro\msys2\usr\bin\bash.exe -l`). First add this to the end of
`C:\devkitPro\msys2\etc\pacman.conf`:

```ini
[clang64]
Server = https://mirror.msys2.org/mingw/clang64/
```

Then, in the MSYS2 terminal:

```sh
pacman -Sy
pacman -S --needed switch-dev deko3d switch-zlib switch-libzstd make zstd git mingw-w64-clang-x86_64-clang mingw-w64-clang-x86_64-cmake mingw-w64-clang-x86_64-ninja
```

`switch-dev` and `deko3d` are the Switch compiler, libnx and the GPU library. The others build two PC tools for
converting shaders. Close the MSYS2 terminal and go back to PowerShell.

### 7b. Convert the shaders for the Switch

```powershell
powershell -File tools\win\run.ps1 out\deko3d_shaders.log "powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_deko3d_shaders.ps1"
```

The first run also builds the two converter tools. Run this again whenever step 6 picked up new shaders.

### 7c. Build the app

```powershell
powershell -File tools\win\run.ps1 out\nx_build.log "powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_switch.ps1 -Lto"
```
```powershell
python tools\check_switch_build.py
```

`-Lto` (link-time optimisation) makes the final link much longer, but the game runs faster on the console. The
check should finish without errors. The app is `out\nx\tabletennis.nro`.

### 7d. Package the SD card folder

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\package_switch.ps1 -IncludeGame
```

This makes `out\nx\sdcard\switch\tt-nx` (about 3.5 GB), with the app, its settings and your game files packed for
the Switch.

## 8. Play on the Switch

1. Copy the folder `out\nx\sdcard\switch\tt-nx` to `switch\tt-nx` on your SD card.
2. Set up sys-clk. Without an overclock the game runs at about 25 fps in handheld, which is too slow. The clocks
   below gave about 50 fps docked and 45 fps in handheld. Make the profile for **the game you hold R on**, because
   sys-clk sees that game's title ID, not this app's:
   - docked: CPU 1785 MHz, GPU 921 MHz;
   - handheld: the same GPU clock, in both the on-battery and the charging profiles.

   Overclocking is unofficial, runs the console warmer and drains the battery faster. It's your choice, at your own
   risk.
3. Start it from the homebrew menu **opened through a game**: hold R while you start any game you own. The album
   gives homebrew too little memory: if you start it from there, it says so and exits.
4. To play again after quitting, close the game you started it through (Home, then X) and hold R on a game again.

The first start compiles some shaders in the background, so expect short hitches in the first minutes.

## If something goes wrong

- **A build step fails:** open the log named in that step's command (in `out\`). The error is usually near the end.
- **A script says a file is missing:** an earlier step hasn't run, or failed. Go back to that step.
- **The game crashes on the Switch:** the newest file in `sdmc:/switch/tt-nx/logs/` and the crash reports in
  `sdmc:/atmosphere/crash_reports/` show what happened. Logs hold no game files, so they're fine to share when asking
  for help.

How the port was made, with the diagnostic builds used along the way, is in [dev-notes.md](dev-notes.md).
