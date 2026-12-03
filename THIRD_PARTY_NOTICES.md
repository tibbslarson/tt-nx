# Third-party notices

| Project | Used for | Licence |
|---|---|---|
| [sa2-nx](https://github.com/ChanseyIsTheBest/sa2-nx) by ChanseyIsTheBest, commit `baf523b8e93a1b02d8b73d13aebf86780f8cc0c6` | `sdk/` and `tools/` as they are (one change in `sdk/`, `patches/README.md`); the structure of `app/` | GPL-3.0; `sdk/` BSD-3-Clause. sa2-nx's own notices list the projects it is built on (masseffect-nx, nfsmw-nx, NFSMW Recompiled, the ReXGlue SDK and Xenia, the Horizon layer by StevensND, kameo-nx) |
| [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) v0.10.0 by Tom Clay, with portions from [Xenia](https://xenia.jp) | `sdk/` | BSD-3-Clause (`sdk/LICENSE`) |
| [Table-Tennis-Rockstar-PC](https://github.com/davidptrssvea/Table-Tennis-Rockstar-PC) by davidptrssvea, commit `b1e0ad12b5f409bcad92ed083d68dc669f6357be` | `app/overrides.toml`, `app/tabletennis_manifest.toml`, the XAM hooks in `app/src/tt_xam_hooks.cpp`, the startup settings in `app/src/tt_app.h`, the x64 FP exception mask in `sdk/include/rex/platform/fpscr.h` | MIT, below |
| [reNut](https://github.com/masterspike52/reNut) by masterspike52, as banjo-nx (ChanseyIsTheBest's Banjo-Kazooie: Nuts & Bolts port) carries it and sa2-nx (commit `baf523b`) retargeted it | `app/src/renut_engine`: Renut's Direct3D-level renderer (`tt_renderer = "renut"`, `docs/tt-renut.md`), with banjo-nx's and sa2-nx's tuning around it | **reNut has no licence file.** sa2-nx says its author permits ChanseyIsTheBest's ports to reuse it; that permission does not name this port. Ask masterspike52 before tt-nx is published. banjo-nx's and sa2-nx's parts: GPL-3.0 |
| [plume](https://github.com/renderbag/plume) by renderbag and contributors, with banjo-nx's deko3d back end and UnleashedRecomp-NX's Switch changes, as sa2-nx carries it | `app/thirdparty/plume` | MIT (`app/thirdparty/plume/LICENSE`) |
| [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (reblue fork, with reNut's and banjo-nx's changes), as sa2-nx carries it | `app/thirdparty/reblue-XenosRecomp`: the translator of the game's shaders (a build tool; zstd, smol-v, xxHash and fmt ship with it; DXC comes from `tools/fetch_dxc.py`) | MIT (`app/thirdparty/reblue-XenosRecomp/LICENSE.md`) and the licences of its `thirdparty/` |
| [uam](https://github.com/devkitPro/uam) by fincs, with SwitchWakerHD's and banjo-nx's patches (`app/thirdparty/uam/PATCHES.md`), as sa2-nx carries it | `app/thirdparty/uam`: the deko3d shader compiler (Mesa's nouveau code generator), in the Switch NRO and as a PC tool (`tools/deko3d_build_tools.sh`) | zlib (uam), MIT (Mesa's files), MPL-2.0 (SwitchWakerHD's patches); `app/thirdparty/uam/LICENSE` |
| [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | downloaded by `tools/deko3d_build_tools.sh` (a PC tool of the Switch shader chain), not in the repository | Apache-2.0 |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.5, as sa2-nx carries it | `app/thirdparty/imgui`: Renut's overlay | MIT |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) 1.8.2407 | downloaded by `tools/fetch_dxc.py`, not in the repository | MIT / LLVM (its release's licence files) |
| [libnx](https://github.com/switchbrew/libnx) and [deko3d](https://github.com/devkitPro/deko3d) by switchbrew / fincs, from devkitPro's packages | Linked into the Switch NRO (the Horizon system calls; the GPU API) | ISC (libnx), zlib (deko3d) |
| [FFmpeg](https://ffmpeg.org) (Xenia's fork with the XMA decoder), as the ReXGlue SDK carries it | `sdk/thirdparty/FFmpeg`: the game's XMA audio | LGPL-2.1 or later (`sdk/thirdparty/FFmpeg/LICENSE.md`) |
| The other libraries in `sdk/thirdparty` (fmt, spdlog, toml++, xxHash, zstd and others) | The SDK | Each library's own licence file in its folder |
| [Table-Tennis-Linux](https://github.com/ThisIsAkill/Table-Tennis-Linux) by ThisIsAkill (Akhil Moola) | The network callback thunks in `app/overrides.toml` (through Table-Tennis-Rockstar-PC) | MIT |

## MIT licence of Table-Tennis-Rockstar-PC

```
MIT License

Copyright (c) 2026 davidptrssvea

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Table-Tennis-Linux carries the same MIT licence, with the line
`Copyright (c) 2026 Akhil Moola (ThisIsAkill) - Linux port, launcher, installer, online server and the features added in this repository`.
