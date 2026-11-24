# Renut's renderer on Table Tennis (step 7)

Renut's Direct3D-level renderer (reNut by masterspike52, as banjo-nx carries it and sa2-nx retargeted it to Sonic
Adventure 2; sa2-nx `docs/renut-renderer.md` and `docs/deko3d-renderer-guide.md`) replaces ReXGlue's emulated Xenos GPU:
the game's Direct3D calls reach the renderer at the API level, and a render thread replays each frame on plume
(Vulkan or D3D12 on the PC, deko3d on the Switch). No PM4 ring is written or parsed and there is no EDRAM model.

On the PC the emulated GPU stays the default (`tt_renderer = "xenos"`) as the reference. `tt_renderer = "renut"`
chooses Renut at boot, in a build configured with `-DTT_RENUT_RENDERER=ON`.

## Where it is

| Part | Where |
|---|---|
| The renderer | `app/src/renut_engine/gpu` (`backend`, `render`, `guest`, `overlay`, `d3d`) |
| Table Tennis's layout and hooks | `app/src/tt_d3d_layout.h` (read from the game's code), then `d3d/d3d.h`, `d3d/d3d_native.h`, `d3d/hooks/*.cpp` |
| What banjo-nx's SDK and app gave it | `app/src/renut_engine/tt_compat` (sa2-nx's `sa2_compat`) |
| Build | `app/cmake/tt_renut_gpu.cmake` (sa2-nx's `sa2_renut_gpu.cmake`, PC only for now), `gpu/gpu.cmake` (Renut's) |
| Third-party code | `app/thirdparty/plume`, `reblue-XenosRecomp`, `imgui`; DXC from `tools/fetch_dxc.py` |

The keys sa2-nx named `sa2_renut_*`, `sa2_renderer` and `sa2_vsync_relaxed` are `tt_renut_*`, `tt_renderer` and
`tt_vsync_relaxed` here; banjo-nx's `banjo_*` and Renut's `renut_*` keep their names.

## Status

| Step | What | State |
|---|---|---|
| 7a | Shader capture build (`-DTT_SHADER_CAPTURE=ON`, docs/building.md) | done: 94 vertex and 191 pixel shaders, 18 vertex declarations |
| 7b | Table Tennis's 2.0.2417 shader blobs as containers the translator reads | done: all 285 translate and compile (SPIR-V, Linux) |
| 7c | Renut, plume, the translator and ImGui in the build, behind `TT_RENUT_RENDERER` | sources in; not yet built on the PC |
| 7d | Renut's device and resource layouts from `tt_d3d_layout.h` | not started |
| 7e | The hooks at Table Tennis's addresses | not started; still sa2-nx's addresses |
| 7f | First light on the PC, then pacing | |

Found so far for 7e: Table Tennis's Direct3D_CreateDevice is inlined into the game (sub_8214F648: the device block from
sub_82359A98, the behaviour flags at +20592, then the device's initialisation sub_82366A30 with the GPU, and
sub_8235EAD8). There is no device type without hardware as in SA2's, so the hook replaces sub_82366A30 itself. The
presentation interval is at +13788 (SynchronizeToPresentationInterval sub_8235B5E0; SA2 14000), and the Swap keeps the
shown surface at +13992.

## The shaders (7b)

Table Tennis's Direct3D comes from XDK 2.0.2417, and so do its shaders: `CreateVertexShader` and `CreatePixelShader`
get containers with the flags 0x102A0E01 and 0x102A0E00, an older version of the format the translator reads
(0x102A11xx). The translator rewrites them itself (`XenosRecomp/tt_v14_container.h`, called from `main.cpp`) and keys
each by the hash of the container as the game made it, which is what the renderer hashes at create time; so the files
the shader capture run wrote go into the translator unchanged. `tt_renut_gpu.cmake` copies them from
`out/tt_shader_capture` into `out/renut_shader_dump`, and a shader a later run finds missing is added by Renut's own
capture (`renut_shader_capture_dir`).

What differs from today's layout, from the game's 285 shaders:

- The header has no fields after +0x14: +0xC is the definition table (0 when there is none), +0x10 the constant table
  (as today), +0x14 the shader block.
- The literal floats sit in the definition table itself, as today's integer literals do: {u16 register, u16 floats,
  the floats}. The register is 0x300 + 16 × register, with pixel shaders' registers from 256 (0x22F0 is the pixel
  shader's c255). They are in the second list; the first was empty in every shader.
- Pixel shader block: w1 is today's fieldC (0x306: the pixel position in r3, flags 6), w4 interpolatorInfo, w6 today's
  field18, w7 the outputs, then the interpolators. There is no physical offset or size: the microcode is the whole
  physical part.
- Vertex shader block: w4 interpolatorInfo, w7 the vertex element count, w8 a count of trailing words, then (from w11)
  the vertex elements, the interpolators and those trailing words.

The capture files are game data: they stay in `out/` and are never committed.
