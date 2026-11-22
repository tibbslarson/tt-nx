# Table Tennis's Direct3D (step 6 notes)

Table Tennis links **D3D9LTCG 2.0.2417** (every library in the XEX header is 2417: the launch-era XDK). Renut was
built on N&B (2.0.7645) and retargeted to SA2 (2.0.21076). "LTCG" means Direct3D was compiled with the game, so
some small Direct3D functions are inlined into the game's own code (for example `sub_82225D90`, game code that
writes ring packets and calls the ring's out-of-space path itself).

Found with `tools/tt_d3d_survey.py` (kernel `Vd*` callers, MMIO, the API surface) and `tools/tt_d3d_packets.py`
(the PM4 packet headers each function builds). Nothing here is confirmed by a run yet.

## Where it is

- Direct3D's block starts at `0x823501D8` (nothing below it calls into it) and runs past `0x82370000` (the
  functions just above still have callers inside the block). XGRAPHC and other XDK code may follow.
- The game's own renderer (Rockstar's device layer) sits around `0x8214F000`-`0x82153000`: it is what calls the
  draws, Swap and Resolve.
- The device starts with the ring's write pointer at +0 and its limit at +8, as in the later XDKs; `sub_8235A980`
  is the ring's out-of-space path (46 functions call it: all the packet writers).
- Draws set the PM4 predicate bit (`0xC0012201`), which later XDKs do not.

## Candidates (address, likely name, why, confidence)

| TT address | Likely | Evidence | Confidence |
|---|---|---|---|
| `8235B750` | D3DDevice_Swap | calls VdSwap, VdGetSystemCommandBuffer, VdPersistDisplay; EVENT_WRITE_SHD | high |
| `8235AF08` | ring start-up (SetRingBufferParameters / InitializeRingBuffer) | VdInitializeRingBuffer, VdEnableRingBufferRPtrWriteBack, ME_INIT/18 | high |
| `82366A30` | Direct3D_CreateDevice, or its GPU part | VdInitializeEngines, VdInitializeEDRAM, VdSetGraphicsInterruptCallback; calls `8235AF08`; one caller, the game's `8214F648` | medium |
| `8235A340` | CDevice::KickOff (core) | INDIRECT_BUFFER packet into the primary ring, MMIO write (the ring's write pointer) | high |
| `8235A8C0` | KickOff wrapper (spin lock around `8235A340`) | KfAcquireSpinLock / KfReleaseSpinLock, 3 callers | medium |
| `8235A980` | ring out-of-space path (KickOffSegment / BeginRing slow path) | called when ring pointer > limit, by every packet writer | high |
| `82357630` | D3DDevice_DrawVertices | DRAW_INDX with 2 dwords (no index buffer) | high |
| `82357B30` | D3DDevice_DrawIndexedVertices | DRAW_INDX with 4 dwords (index buffer address and size) | high |
| `823578F0` | a second non-indexed draw (DrawPrimitive-style, or BeginVertices' end) | DRAW_INDX/2; one caller `82484268` | low |
| `8235CD88` | D3DDevice_DrawVerticesUP / DrawIndexedVerticesUP | DRAW_INDX_2 (inline data), no internal shaders | medium |
| `8235DD08` | D3DDevice_Resolve | internal shaders (IM_LOAD_IMMEDIATE), DRAW_INDX_2, waits; called by the game's present (`8214FC90`, which also calls Swap) | medium |
| `8235CFD8`, `8235C728`, `8235CB48` | Clear / Resolve internal blits | internal shaders + DRAW_INDX_2 | low |
| `8235A6A8` | fence insert (InsertFence) | EVENT_WRITE_SHD/3 | medium |
| `8235AB60` | InsertCallback, or the interrupt fence | WAIT_REG_MEM + INTERRUPT | low |
| `82363500` | shader load at draw time (FlushState part) | IM_LOAD, INVALIDATE_STATE, SET_CONSTANT | low |

Still to find: BlockOnFence / CBlocker::Check / IsFencePending (wait loops on the fence word),
SynchronizeToPresentationInterval, ClearF, the two XGRegister shader functions and CreateVertexDeclaration (XGRAPHC
may be outside the block), D3DResource_Destroy, BeginRingBig and the inline-data allocators.
