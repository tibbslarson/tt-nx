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

The "Likely" column is what the census build (below) labels each function with.

| TT address | Likely | Evidence | Confidence |
|---|---|---|---|
| `82366A30` | Direct3D_CreateDevice | VdInitializeEngines, VdInitializeEDRAM, VdSetGraphicsInterruptCallback; starts the ring (`8235AF08`) and installs the segment allocator `82359E80`; called once by the game's device set-up `8214F648` right after XGetVideoMode | medium-high |
| `8235AF08` | ring start-up | VdInitializeRingBuffer, VdEnableRingBufferRPtrWriteBack, ME_INIT/18 | high |
| `8235A980` | CDevice::KickOff | 81 callers: every packet writer calls it when the ring pointer (+0) passes the limit (+8), BlockOnFence when its fence is not sent yet; returns the new ring pointer | high |
| `8235A780` | KickOffSegment | called only by KickOff; inserts the fence (`8235A6A8`) and submits the segment (`8235A8C0`) | medium-high |
| `8235A8C0` | primary ring submit | spin lock around `8235A340` | medium |
| `8235A340` | primary ring write | INDIRECT_BUFFER packet into the primary ring, then MMIO (the write pointer) | high |
| `8235A270` | wait for primary ring space | waits on the read pointer the GPU writes back (+10384 -> +60) with CBlocker::Check | medium |
| `82359E80` | ring segment allocator | a callback installed by CreateDevice; fields 13536-14024; waits in `82359DC0` | medium |
| `82359DC0` | segment allocator wait | spin wait (db16cyc) with CBlocker::Check | medium |
| `823643E0` | CBlocker::Check | called in every wait loop; 2000 ms GPU-hang timeout with a debug message and a dump | high |
| `8235AA78` | CDevice::BlockOnFence | kicks off if the fence is still the current one, then waits until the completed fence (+10384 -> +0) passes it | high |
| `8235AD98` | BlockUntilIdle (or InsertFence + BlockOnFence) | KickOff, then BlockOnFence; 17 callers, the game's present among them | low |
| `8235A6A8` | InsertFence | EVENT_WRITE_SHD/3 | medium |
| `8235AEB0` | D3DDevice_InsertCallback | KickOff, then `8235AB60` | low |
| `8235AB60` | InsertCallback packets | WAIT_REG_MEM + INTERRUPT | low |
| `8235B5E0` | SynchronizeToPresentationInterval | WAIT_REG_MEM; runs right before Swap in both the game's present (`8214FC90`) and D3D's (`8235BDC0`) | medium |
| `8235B750` | D3DDevice_Swap | VdSwap, VdGetSystemCommandBuffer, VdPersistDisplay; EVENT_WRITE_SHD | high |
| `8235BDC0` | D3DDevice_Present | Resolve, KickOff, SynchronizeToPresentationInterval, Swap in that order | medium |
| `82357630` | D3DDevice_DrawVertices | DRAW_INDX with 2 dwords (no index buffer) | high |
| `82357B30` | D3DDevice_DrawIndexedVertices | DRAW_INDX with 4 dwords (index buffer address and size) | high |
| `823578F0` | another DrawVertices form | DRAW_INDX/2; one caller `82484268` | low |
| `8235CD88` | D3DDevice_DrawVerticesUP | DRAW_INDX_2 (inline data), no internal shaders | medium |
| `8235CFD8` | D3DDevice_ClearF | internal shaders + DRAW_INDX_2; the only call of the game's clear wrapper `8214F088` (18 callers); Resolve calls it too (resolve-and-clear) | medium |
| `8235DD08` | D3DDevice_Resolve | internal shaders, DRAW_INDX_2, waits; twice in the game's present before Swap | medium |
| `8235C728` | internal blit (Resolve / Clear helper) | internal shaders + DRAW_INDX_2 | low |
| `82363500` | draw-time shader load | IM_LOAD, INVALIDATE_STATE, SET_CONSTANT | low |

Still to find: IsFencePending, shader creation / registration (no shader-container magic `0x102A11xx` appears as a
constant anywhere, so 2417 may load shaders differently), CreateVertexDeclaration, D3DResource_Destroy, BeginRingBig
and the inline-data allocators. The census run should sort these out: creation functions run at load only, setters
and draws every frame.

## The census build (checks the names by a run)

`cmake -S app -B out/pc -DTT_D3D_CENSUS=ON` adds one hook to every function from `0x82350000` to `0x82390000`
(`tools/tt_d3d_census_gen.py`, about 950): each counts its calls and runs the original, so the game plays as before.
While it runs, `out/tt_d3d_census.csv` is rewritten every 5 seconds and at exit: per function its calls, its calls
per frame in the last 5 seconds (frames counted at the Swap candidate) and when it was first called. Swap should show
1.00 per frame, the draws hundreds, CreateDevice 1 call in all. `-DTT_D3D_CENSUS=OFF` goes back.
