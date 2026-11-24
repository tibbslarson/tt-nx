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
| 7a | Shader capture build (`-DTT_SHADER_CAPTURE=ON`, docs/building.md) | built; waiting for a run |
| 7b | Table Tennis's 2.0.2417 shader blobs as containers the translator reads | not started (needs 7a's files) |
| 7c | Renut, plume, the translator and ImGui in the build, behind `TT_RENUT_RENDERER` | sources in; not yet built on the PC |
| 7d | Renut's device and resource layouts from `tt_d3d_layout.h` | not started |
| 7e | The hooks at Table Tennis's addresses | not started; still sa2-nx's addresses |
| 7f | First light on the PC, then pacing | |

Found so far for 7e: Table Tennis's Direct3D_CreateDevice is inlined into the game (sub_8214F648: the device block from
sub_82359A98, the behaviour flags at +20592, then the device's initialisation sub_82366A30 with the GPU, and
sub_8235EAD8). There is no device type without hardware as in SA2's, so the hook replaces sub_82366A30 itself. The
presentation interval is at +13788 (SynchronizeToPresentationInterval sub_8235B5E0; SA2 14000), and the Swap keeps the
shown surface at +13992.
