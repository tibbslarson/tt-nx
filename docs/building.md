# Building tt-nx on Windows

These are steps 4 and 5 of the plan: get your game into the repository folder, translate its code with this tree's
code generator, build the PC program and check that it plays like the Table-Tennis-Rockstar-PC build you already have.

Run everything from **PowerShell**, one line at a time. Each new window starts somewhere else, so begin with:

```powershell
cd C:\dev\tt-nx
. .\tools\win\env.ps1
```

`env.ps1` finds clang at `C:\dev\_tools\llvm` (the folder next to the repository) and VS 2022 Build Tools, and puts
clang, CMake and Ninja on this window's PATH. It prints nothing when it works.

## 0. Get the repository and the SDK's other parts (once)

```powershell
cd C:\dev
git clone https://github.com/4p8bm554wt-web/tt-nx
cd C:\dev\tt-nx
python tools\fetch_thirdparty.py
```

`fetch_thirdparty.py` downloads the parts of ReXGlue that are not stored in the repository, as it did for sa2-nx.

## 4. Extract your ISO

```powershell
python tools\extract_iso.py "D:\path\to\Table Tennis.iso"
```

This reads your ISO (never changes it) and writes its files to `assets\game_root`. At the end it prints the
`default.xex` header: the title ID should be `545407DF`. `assets\` is ignored by git, so the game never gets committed.

## 5a. The code generator

sa2-nx's `rexglue` and this tree's are the same code (the one tt-nx change in `sdk/` is not in the code generator).
If you built it in sa2-nx, use that one and skip this. Otherwise build it here (10 to 30 minutes).
`-march=x86-64-v2` is required: the SDK uses SSSE3 instructions, and without it clang stops in `memory.cpp` with
"always_inline function '_mm_shuffle_epi8' requires target feature 'ssse3'" (sa2-nx's prompt names the flag; its
`docs/building.md` command leaves it out).

```powershell
powershell -File tools\win\run.ps1 out\host_configure.log "cmake -S sdk -B out/host -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2"
```
```powershell
powershell -File tools\win\run.ps1 out\host_build.log "cmake --build out/host --target rexglue"
```

## 5b. Translate the game's code

```powershell
powershell -File tools\win\tt_codegen.ps1
```

or, with sa2-nx's generator:

```powershell
powershell -File tools\win\tt_codegen.ps1 -Rexglue C:\dev\sa2-nx\out\host\rexglue.exe
```

(If `rexglue.exe` is in a subfolder, `dir C:\dev\sa2-nx\out\host\rexglue.exe -Recurse` shows its full path.)

It writes the game as C++ into `app\generated` (ignored by git) and the log to `out\codegen.log`. The last lines
should say how many functions it wrote and then `tt_post_codegen: added 3 XAM hooks`. Errors that name an address
("target not in any function" and similar) are missed code: send the log.

## 5c. Build the PC program

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake --preset win-pc -S app"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```

The first build compiles the whole game and takes a long time. The program is `out\pc\tabletennis.exe`, with its
settings in `out\pc\tabletennis.toml`.

## 5d. Run it

```powershell
.\out\pc\tabletennis.exe
```

It finds `assets\game_root` by itself. Compare with the PC recomp you already have: intro, menus, a full match.
If it crashes, look for the log files next to the program (in `out\pc`, usually a `logs` folder) and send them.

## 6. Find the game's Direct3D (first pass)

Renut, the new renderer, plugs into about twenty of the game's Direct3D functions. The game has no names for them,
so the first job is to find where its Direct3D sits and which functions to name first.

```powershell
python tools\tt_d3d_survey.py
```

It reads `default.xex`'s header and the generated code (nothing is changed) and writes `out\tt_d3d_survey.txt`:

1. the Direct3D (D3D9) and XDK versions the game was built with;
2. the functions that call the kernel's video functions (`Vd*`, which only Direct3D calls; `VdSwap`'s caller is
   `D3DDevice_Swap`);
3. the functions that touch GPU registers directly (the ring's `KickOff` is one);
4. a first guess at Direct3D's address range, and the functions in it that the game calls (its API surface).

The report holds addresses and counts only, no game code, so it can be shared. The guessed range can be changed with
`--lo 0x82... --hi 0x82...`.

## 6b. The census run (checks the Direct3D names)

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake -S app -B out/pc -DTT_D3D_CENSUS=ON"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```
```powershell
.\out\pc\tabletennis.exe
```

Only two files are added and the program is relinked, so this build is quick. Play through the menus and one match,
then quit the game normally. `out\tt_d3d_census.csv` holds the counts (docs/tt-d3d-notes.md says what to look for).
To go back to the normal build, run the first two lines again with `-DTT_D3D_CENSUS=OFF`.

## 7a. The shader capture run (collects the game's shaders for Renut)

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake -S app -B out/pc -DTT_D3D_CENSUS=OFF -DTT_SHADER_CAPTURE=ON"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```
```powershell
.\out\pc\tabletennis.exe
```

Again only a relink. Play the menus, a match, training mode and a second venue if you can, then quit normally.
Everything goes to `out\tt_shader_capture` (vs_/ps_ files are shaders, decl_ files vertex declarations,
`capture.csv` the list). It is your game's data, so it stays out of the repository. To go back to the normal build,
run the first two lines again with `-DTT_SHADER_CAPTURE=OFF`.

## 7f. First light with Renut (the new renderer)

Once, to get Microsoft's shader compiler (DXC) into the tree:

```powershell
python tools\fetch_dxc.py
```

Then the build with Renut in it (the capture build goes off: both hook the same functions):

```powershell
powershell -File tools\win\run.ps1 out\pc_configure.log "cmake -S app -B out/pc -DTT_D3D_CENSUS=OFF -DTT_SHADER_CAPTURE=OFF -DTT_RENUT_RENDERER=ON"
```
```powershell
powershell -File tools\win\run.ps1 out\pc_build.log "cmake --build out/pc"
```

This build is long the first time: it builds the shader translator, translates the shaders from
`out\tt_shader_capture` and compiles them. Then start the game with Renut chosen:

```powershell
.\out\pc\tabletennis.exe --tt_renderer=renut
```

Without `--tt_renderer=renut` the same program draws with the emulated GPU as before. If Renut's run crashes, hangs or
draws nothing, quit it and send `out\pc_build.log` and the log from `out\pc` (the `logs` folder). Shaders the game
uses that the capture run missed are saved next to the program and go into the next build.

## 8. The Nintendo Switch build

The console build always draws with Renut's renderer on deko3d and links no Vulkan driver. Everything below runs on the
Windows PC, in PowerShell from `C:\dev\tt-nx` with `. .\tools\win\env.ps1` loaded. It needs the 7f build in `out\pc`
(with `-DTT_RENUT_RENDERER=ON`).

### 8a. devkitPro packages (once)

In devkitPro's MSYS2 (`C:\devkitPro\msys2\usr\bin\bash.exe -l`):

```sh
pacman -S --needed switch-dev deko3d switch-zlib switch-libzstd make zstd git mingw-w64-clang-x86_64-clang mingw-w64-clang-x86_64-cmake mingw-w64-clang-x86_64-ninja
```

`switch-dev` is the compiler and libnx; the MinGW clang, CMake and Ninja build the two PC tools of the shader chain
(uam builds its command line tool only with MinGW). devkitPro's MSYS2 has no `[clang64]` repository by default: add

```ini
[clang64]
Server = https://mirror.msys2.org/mingw/clang64/
```

to `C:\devkitPro\msys2\etc\pacman.conf` and run `pacman -Sy` first.

### 8b. The game's shaders for deko3d

```powershell
powershell -File tools\win\run.ps1 out\deko3d_shaders.log "powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_deko3d_shaders.ps1"
```

The first run builds SPIRV-Cross and uam for the PC (`out\deko3d_tools`). Then it translates the shaders of
`out\renut_shader_dump` to SPIR-V, to GLSL for the console's shader compiler, and packs them with Renut's shader cache
into `app\out\renut_switch`. Run it again whenever the PC build gained shaders.

### 8c. The NRO

```powershell
powershell -File tools\win\run.ps1 out\nx_build.log "powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_switch.ps1"
```
```powershell
python tools\check_switch_build.py
```

The NRO is `out\nx\tabletennis.nro`. `-Lto` builds with link-time optimisation (faster on the console, a much longer
link); `-Reconfigure` configures `out\nx` again.

### 8d. The SD card

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\package_switch.ps1 -IncludeGame
```

Copy `out\nx\sdcard\switch\tt-nx` to `sdmc:/switch/tt-nx`. `docs/switch-testing.md` says how to start it.

## Known gaps (on purpose, for now)

These come from Table-Tennis-Rockstar-PC and were left out of the skeleton. Each is a candidate fix if 5d shows the
matching problem:

| Problem you might see | What the PC recomp does | Where |
|---|---|---|
| A crash on a call to address 0 or to an unknown function | Its generated pch skips such calls with a warning instead of crashing | `tools/native_edits.json`, the `tabletennis_pch.h` entry |
| Xbox Live screens, waits or prompts | About a dozen edits of generated functions force the online flags off | `tools/native_edits.json`, the `sub_8…` entries |
| Long intro movies | Skips them | `src/intro_skip.cpp` |
| Wrong language | Its own `XGetLanguage` hook | `src/main.cpp` |
| Uneven frame pacing | A DXGI frame pacer (Windows only, not needed on the Switch) | `src/frame_pacer.cpp` |

The PC recomp makes its edits by exact byte offsets and checks a hash of each generated function first. sa2-nx's SDK
fork does not generate byte-identical code, so those edits cannot be applied as they are; each one would be redone
by pattern, the way `tools/tt_post_codegen.py` does the XAM hooks.
