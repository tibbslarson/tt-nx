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
| 7a | Shader capture build (`-DTT_SHADER_CAPTURE=ON`, docs/dev-notes.md) | done: 94 vertex and 191 pixel shaders, 18 vertex declarations |
| 7b | Table Tennis's 2.0.2417 shader blobs as containers the translator reads | done: all 285 translate and compile (SPIR-V, Linux) |
| 7c | Renut, plume, the translator and ImGui in the build, behind `TT_RENUT_RENDERER` | sources in; first PC build in 7f |
| 7d | Renut's device and resource layouts from `tt_d3d_layout.h` | done in `d3d/d3d.h` and the renderer's reads |
| 7e | The hooks at Table Tennis's addresses | done: 21 hooks, below; compiles (syntax check in the cloud), not yet run |
| 7f | First light on the PC, then pacing | first light 2026-11-24: D3D12 on the 680M, a steady 60 fps (38-44 with Xenos), HUD and menus drawn; 3D models fixed by the stream fetch constants (below): the user saw no issues, steady 60 fps, GPU about 8.7 ms a frame in a match |

## First light (7f)

- The game runs at a steady 60 fps on the A6 with `--tt_renderer=renut` (GPU about 6 ms a frame).
- The HUD, menus and flares (BeginVertices) drew, but no 3D model did. Table Tennis's SetStreamSource
  (`sub_82356118`) keeps only `{offset, buffer}` and the stride; the vertex fetch constants are made at draw time by the
  flush (`sub_82363C00` -> `sub_82362980`) inside the game's draws, which Renut replaces. The draw hooks now make them
  (`TtStreamFetchConstants` in `hooks/draw.cpp`).
- The resolve trace showed the frame's chain working: three 1280x256 tiles at 4x MSAA, resolved per tile, one
  full-screen draw to the back buffer, resolved to the front buffer.

## The hooks (7e)

sa2-nx's model: Table Tennis's own Direct3D keeps running under Renut, and its device's shadow state is what the
renderer reads at each draw. Its own device init (`sub_82366A30`, called by the game's inlined CreateDevice
`sub_8214F648`), state setters, resource creation and locks, Clear, Resolve, tiling and Swap all run; their GPU packets
go into a ring sink nothing reads. Without the emulated GPU the kernel's `Vd*` calls and the GPU's registers are inert.
The hooks are the GPU boundary only:

| Address | Function | Hook |
|---|---|---|
| `8235AF08` | ring start-up (from the device init) | the sink set up first, the game's own code, then the ring on the sink and the device the renderer's |
| `8235A980` | KickOff | the batch's fence queued for the render thread, ring rewound |
| `8235A150` | new ring segment | the sink again (its wait for the Swap before last left out) |
| `8235A088` | inline data | scratch nothing reads |
| `8235AA78` | BlockOnFence (fence by pointer) | waits for the render thread to complete the fence |
| `823643E0` | CBlocker::Check | 0: every other GPU wait ends at once |
| `8235AEB0` | InsertCallback | run once the render thread has read the work before it |
| `8235B750` | Swap | the frame queued around the game's own Swap (which does the device's bookkeeping) |
| `823578F0`, `82357B30` | DrawVertices, DrawIndexedVertices | Renut's draws |
| `82357630` | BeginVertices | Renut's (the inline end restores the ring from +13652) |
| `8235CFD8`, `8235DD08` | ClearF, Resolve | host work queued, then the game's code |
| `8235C038`, `8235C460` | BeginTiling, EndTiling | the tiles to the renderer, then the game's code |
| `82357168`, `82356E60` | CreateVertexShader, CreatePixelShader | the game's code, then the host shader keyed by the container's hash |
| `82356DA8`, `82356CF0` | the shaders' Release | the host side dropped at the last one |
| `82357480` | CreateVertexDeclaration | the game's code, then the host declaration |
| `82352708` | D3DResource_Destroy | the host objects dropped, then the game's code |

Found on the way:

- **The game tiles its frames** (predicated tiling, two brackets a frame). Between BeginTiling and EndTiling it draws
  once, then resolves each tile itself with SetPredication (`sub_8235BF00`, the mask at +12960) to that tile. On the
  host a surface bound while tiling is backed by one target covering all the tiles, drawn once; each tile's resolve
  copies its rect from it. Table Tennis's EndTiling takes only the device, and BeginTiling's own clear covers one tile
  of EDRAM, which on the host is the whole target.
- **What the census called DrawVertices** (`82357630`, about 200 a frame) is BeginVertices: the game's quads and
  sprites write their vertices straight into the ring. The real DrawVertices is `823578F0`.
- **DrawIndexedVertices ignores BaseVertexIndex and StartIndex** (it zeroes VGT_INDX_OFFSET and starts at the index
  buffer's address); the game passes 0 for both.
- **13536 is not a command buffer:** BeginTiling sets it while it collects the tiles' commands. Table Tennis records
  no command buffers, so the renderer's command buffer recording is off (`guest/command_buffers.cpp`).
- The device snapshot the render thread reads grew to 12968 bytes, to take in the predication mask.

Not hooked: DrawVerticesUP (`8235CD88`, never called in the census run) and SynchronizeToPresentationInterval (its
packets go to the sink; it sets the swap-pending flag itself). The gamma ramp is not passed to the scan-out yet.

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

## The layouts (7d)

`gpu/d3d/d3d.h` now describes Table Tennis's Direct3D, with N&B's or SA2's value in brackets:

- **Resources** have a 12-byte header `{Common, Fence, BaseFlush}`. Common is the original Xbox's word: the reference
  count in bits 0-15, the type in 16-18 (1 vertex buffer, 2 index buffer, 3 texture, 4 surface), the bind count in
  19-23 (0x80000 per bind), bit 24 "made by Direct3D", bit 31 32-bit indices or a surface with EDRAM.
- **Textures** are 40 bytes: the fetch constant at +0x10 (CreateTexture `sub_823593C0`).
- **Surfaces** are 64 bytes (`sub_823594E0`): a texture-style fetch constant at +0x10, the EDRAM size at +0x28, then
  RB_SURFACE_INFO, RB_COLOR_INFO / RB_DEPTH_INFO and the HiZ control at +0x30, +0x34, +0x38. `d3d::ReadSurfaceDesc`
  turns that into the words the renderer reads (N&B's).
- **Vertex and index buffers** keep the CPU address at +0x0C and the size at +0x10. Streams are `{offset, buffer}`
  pairs (`d3d::StreamSourceOffset`). Index endian comes from the index size, not from Common.
- **The device** is 0x5080 bytes: the ring at +0/+8, the dirty masks at +16, the constants at 0x480 (N&B's), the
  packets from 11456 (N&B's order), the bound objects from 11408 (declaration) and 12532 on, the viewport at 12808
  (DWORDs, not floats), the presentation parameters at 13736.
- The renderer's own offsets (the chain reuse ranges, PA_SU_VTX_CNTL, the clear's viewport clamp) and the snapshot
  delta's private range follow. The SA2-tuned setter marks are off by default (`tt_renut_setter_marks`).

Still unknown, marked in `d3d.h`: the tile predication mask (12952 assumed), BeginVertices' ring end, the swap count
and the swap / present fence tags (candidates from Swap's stores). They matter only for tiling, command buffers and
the hooks' Swap, which 7e works out.
