# Table Tennis's Direct3D (step 6 notes)

Table Tennis links **D3D9LTCG 2.0.2417** (every library in the XEX header is 2417: the launch-era XDK). Renut was
built on N&B (2.0.7645) and retargeted to SA2 (2.0.21076). "LTCG" means Direct3D was compiled with the game, so
some small Direct3D functions are inlined into the game's own code (for example `sub_82225D90`, game code that
writes ring packets and calls the ring's out-of-space path itself).

Found with `tools/tt_d3d_survey.py` (kernel `Vd*` callers, MMIO, the API surface) and `tools/tt_d3d_packets.py`
(the PM4 packet headers each function builds), then checked by the census run of 2026-11-22 (below).

## Where it is

- Direct3D's block runs from `0x823501D8` (nothing below it calls into it) to about `0x82368000`. From about
  `0x82369000` on, the functions call the game's own code (`0x820C`-`0x8224`), so that is game or other library code.
- The game's own renderer (Rockstar's device layer) sits around `0x8214F000`-`0x82153000`: it is what calls the
  draws, Swap and Resolve.
- The device starts with the ring's write pointer at +0 and its limit at +8, as in the later XDKs; `sub_8235A980`
  is the ring's out-of-space path (46 functions call it: all the packet writers).
- Draws set the PM4 predicate bit (`0xC0012201`), which later XDKs do not.

## Candidates (address, likely name, why, confidence)

The "Likely" column is what the census build (below) labels each function with.

| TT address | Likely | Evidence | Confidence |
|---|---|---|---|
| `82366A30` | Direct3D_CreateDevice | VdInitializeEngines, VdInitializeEDRAM, VdSetGraphicsInterruptCallback; starts the ring (`8235AF08`) and installs the segment allocator `82359E80`; called once by the game's device set-up `8214F648` right after XGetVideoMode | high (census: 1 call, at start) |
| `8235AF08` | ring start-up | VdInitializeRingBuffer, VdEnableRingBufferRPtrWriteBack, ME_INIT/18 | high (census: 1 call) |
| `8235A980` | CDevice::KickOff | 81 callers: every packet writer calls it when the ring pointer (+0) passes the limit (+8), BlockOnFence when its fence is not sent yet; returns the new ring pointer | high |
| `8235A780` | KickOffSegment | called only by KickOff; inserts the fence (`8235A6A8`) and submits the segment (`8235A8C0`) | medium-high |
| `8235A8C0` | primary ring submit | spin lock around `8235A340` | medium |
| `8235A340` | primary ring write | INDIRECT_BUFFER packet into the primary ring, then MMIO (the write pointer) | high |
| `8235A270` | wait for primary ring space | waits on the read pointer the GPU writes back (+10384 -> +60) with CBlocker::Check | medium |
| `82359E80` | ring segment allocator | a callback installed by CreateDevice; fields 13536-14024; waits in `82359DC0` | medium |
| `82359DC0` | segment allocator wait | spin wait (db16cyc) with CBlocker::Check | medium |
| `823643E0` | CBlocker::Check | called in every wait loop; 2000 ms GPU-hang timeout with a debug message and a dump | high (census: 110,000-140,000 per frame: the CPU spins waiting for the emulated GPU) |
| `8235AA78` | CDevice::BlockOnFence | kicks off if the fence is still the current one, then waits until the completed fence (+10384 -> +0) passes it | high (census: about 1 per frame) |
| `8235AD98` | BlockUntilIdle (or InsertFence + BlockOnFence) | KickOff, then BlockOnFence; 17 callers, the game's present among them | low (census: never called) |
| `8235A6A8` | InsertFence | EVENT_WRITE_SHD/3 | medium |
| `8235AEB0` | D3DDevice_InsertCallback | KickOff, then `8235AB60` | low |
| `8235AB60` | InsertCallback packets | WAIT_REG_MEM + INTERRUPT | low |
| `8235B5E0` | SynchronizeToPresentationInterval | WAIT_REG_MEM; runs right before Swap in both the game's present (`8214FC90`) and D3D's (`8235BDC0`) | high (census: 1 call per frame, as Swap) |
| `8235B750` | D3DDevice_Swap | VdSwap, VdGetSystemCommandBuffer, VdPersistDisplay; EVENT_WRITE_SHD. Census: exactly 1 call per frame | confirmed |
| `8235BDC0` | D3DDevice_Present | Resolve, KickOff, SynchronizeToPresentationInterval, Swap in that order | medium (census: never called; the game presents with its own `8214FC90`) |
| `82357630` | D3DDevice_DrawVertices | DRAW_INDX with 2 dwords (no index buffer) | high (census: about 200 per frame, from the first menu) |
| `82357B30` | D3DDevice_DrawIndexedVertices | DRAW_INDX with 4 dwords (index buffer address and size) | high (census: from the first 3D scene on) |
| `823578F0` | another DrawVertices form | DRAW_INDX/2; one caller `82484268` | low (census: never called) |
| `8235CD88` | D3DDevice_DrawVerticesUP | DRAW_INDX_2 (inline data), no internal shaders | medium (census: never called) |
| `8235CFD8` | D3DDevice_ClearF | internal shaders + DRAW_INDX_2; the only call of the game's clear wrapper `8214F088` (18 callers); Resolve calls it too (resolve-and-clear) | medium (census: about 7 per frame) |
| `8235DD08` | D3DDevice_Resolve | internal shaders, DRAW_INDX_2, waits; twice in the game's present before Swap | medium (census: 30-50 per frame, more than expected; check by a capture) |
| `8235C728` | internal blit (Resolve / Clear helper) | internal shaders + DRAW_INDX_2 | low |
| `82363500` | draw-time shader load | IM_LOAD, INVALIDATE_STATE, SET_CONSTANT | low |
| `82357168` | D3DDevice_CreateVertexShader | takes the shader blob (+4 header size, +8 microcode size), allocates a 592-byte object and the microcode (physical, attributes `0xA580....`) and copies both; 414 calls at load | high |
| `82356E60` | D3DDevice_CreatePixelShader | the same with a 52-byte object (attributes `0xB580....`); 523 calls at load | high |
| `82356DA8` | D3DVertexShader_Release | reference count at +4; at zero BlockOnFence on +8, frees the microcode (+40) and the object (flags +588) | high |
| `82356CF0` | D3DPixelShader_Release | the same for the pixel shader's layout (+12, +28) | high |
| `82357480` | D3DDevice_CreateVertexDeclaration | walks 12-byte vertex elements up to stream 0xFF (D3DDECL_END), allocates 40 + 12 n and copies them; 13 calls at load | high |
| `82357400` | D3DDevice_SetVertexDeclaration | AddRef the new one, Release the old one at device +11408, marks state dirty | high |
| `8235A088` | ring allocation (RingBufferDeviceAllocate?) | called by KickOff with (4, 4) and by 8 packet writers; about 260 per frame | low |

Still to find: IsFencePending (may be inlined), BeginRingBig and the inline-data allocators, and the release /
destroy of textures and buffers (D3D never frees their memory itself: the game's own allocator does, so the host's
textures need another lifetime rule than Renut's D3DResource_Destroy hook).

## What differs from Renut's targets (N&B, SA2)

- **Shaders:** 2417 has no shader containers (no `0x102A11xx` magic anywhere) and no XGRegisterVertexShader /
  PixelShader. The game hands a blob straight to CreateVertexShader / CreatePixelShader. Renut's shader lookup by
  container hash moves to those two hooks (hash of the blob's microcode).
- **The device's private part:** the vertex declaration is at +11408 (N&B 11820, SA2 12240), 412 bytes before N&B's.
  The ring pointer and limit (+0, +8) are where they are in the later versions. The rest is step 6e.
- **Draw packets** carry the predicate bit (`0xC0012201`).
- **The game's own renderer** presents with its own function (`8214FC90`: Resolve twice, SynchronizeToPresentationInterval,
  Swap), not with D3DDevice_Present.

## The device layout (step 6e)

`app/src/tt_d3d_layout.h` has every offset with the function it was read from, N&B's value and a confidence. In short:

- **Same as N&B:** the whole constants block at `0x480` (texture and vertex fetch constants, shader float and bool
  constants), the order and sizes of the register packets, the sampler-state call table at `0x3B8`.
- **Moved:** the ring pointer and limit are at `+0` / `+8` (N&B `0x30` / `0x34`), the dirty masks at `+16`, the
  render-state call tables start at `0x60` with 97 states (N&B 101). The fence and thread block is 512 bytes earlier
  than N&B's, the register packets 1088 bytes later (they come after it), the bound objects about 100 bytes later.
- **Different shape:** streams are `{offset, buffer}` pairs, resources have a 12-byte header (fence at `+4`), shaders
  have no containers, and the device is `0x5080` bytes (N&B `0x5E00`).
- **Not found yet:** the predication mask, BeginVertices' ring end, the swap count and the swap / present fence tags.

## The census run of 2026-11-22

175 s of menus and one match: 7721 frames at the Swap candidate (44 FPS on the 680M), 459 of the 949 hooked functions
called. Swap and SynchronizeToPresentationInterval: 1 per frame. DrawVertices about 200 per frame from the first menu;
DrawIndexedVertices from the first 3D scene. CreateDevice and the ring start-up: 1 call. CBlocker::Check:
1.07 billion calls (110,000-140,000 per frame), nearly all in the ring segment allocator's wait: the game thread spends
much of each frame spinning until the emulated GPU frees ring space. Renut's ring sink removes that wait.

## The census build (checks the names by a run)

`cmake -S app -B out/pc -DTT_D3D_CENSUS=ON` adds one hook to every function from `0x82350000` to `0x82390000`
(`tools/tt_d3d_census_gen.py`, about 950): each counts its calls and runs the original, so the game plays as before.
While it runs, `out/tt_d3d_census.csv` is rewritten every 5 seconds and at exit: per function its calls, its calls
per frame in the last 5 seconds (frames counted at the Swap candidate) and when it was first called. Swap should show
1.00 per frame, the draws hundreds, CreateDevice 1 call in all. `-DTT_D3D_CENSUS=OFF` goes back.
