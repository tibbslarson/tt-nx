// Table Tennis's Direct3D (D3D9LTCG 2.0.2417) device and resource layout, for retargeting Renut (step 7).
//
// Every value was read from Table Tennis's own code (the function named in the comment, a guest address in the
// generated code). The value Renut uses for Banjo-Kazooie: Nuts & Bolts (2.0.7645, sa2-nx
// app/src/renut_engine/gpu/d3d/d3d.h) follows in brackets. Confidence: "high" means the function's job and the field's
// use are both clear from the code; "medium" means one of the two is inferred; "low" is a guess to check by a run.
//
// A wrong offset is not a crash but a wrong picture, so keep the source of every one.
//
// Nothing here is compiled yet: Renut's d3d.h takes these values in step 7.

#pragma once

#include <cstdint>

namespace tt::d3d {

// ---------------------------------------------------------------------------------------------------------------
// The device allocation
// ---------------------------------------------------------------------------------------------------------------

// sub_82359A98 (called by the game's device set-up sub_8214F648): XMemAlloc(20736), aligned to 128, memset 20608.
constexpr uint32_t kDeviceAllocSize = 20608;  // 0x5080 [N&B 0x5E00, SA2 0x6080]  high
constexpr uint32_t kDeviceAlignment = 128;    // [same]  high

// ---------------------------------------------------------------------------------------------------------------
// The public device: same block of constants as N&B, different head
// ---------------------------------------------------------------------------------------------------------------

// The ring: every packet writer loads +0 and compares it with +8, calling KickOff (sub_8235A980) when it passes.
constexpr uint32_t kDeviceOffsetRing = 0;        // m_pRing [0x30]  high
constexpr uint32_t kDeviceOffsetRingLimit = 8;   // m_pRingLimit [0x34]  high
// Direct3D's device init (sub_82366A30) stores 1 here first thing.
constexpr uint32_t kDeviceOffsetReferenceCount = 12;  // m_ReferenceCount [0x3C]  medium
// Dirty masks (D3DTAGCOLLECTION): the setters OR bits into the 64-bit words at +16..+48 (SetTexture sub_82359940:
// +32, bit 63 - slot; SetStreamSource sub_82356118: +48 | 0x400) and FlushState (sub_82363E20) clears them.
constexpr uint32_t kDeviceOffsetPending = 16;    // m_Pending[5] at +16, +24, +32, +40, +48 [0x00]  high
// InitializeApiState (sub_82366300): render state k's setter at (24 + k) * 4 and getter at (141 + k) * 4, for 97
// states; sampler state k's at (121 + k) * 4 and (238 + k) * 4, for 20.
constexpr uint32_t kRenderStates = 97;                 // [101]  high
constexpr uint32_t kDeviceOffsetSetRenderStateCall = 96;    // 0x060 [0x040]  high
constexpr uint32_t kDeviceOffsetSetSamplerStateCall = 484;  // 0x1E4 [0x1D4]  high
constexpr uint32_t kDeviceOffsetGetRenderStateCall = 564;   // 0x234 [0x224]  high
constexpr uint32_t kDeviceOffsetGetSamplerStateCall = 952;  // 0x3B8 [same]  high

// _D3DConstants at 0x480, N&B's layout:
// SetTexture (sub_82359940) writes slot n's fetch constant at 24 * (48 + n) = 0x480 + 24 n;
// the stream flush (sub_82362980) writes stream n's vertex fetch constant at 0x6F0 + 8 (17 - n);
// FlushState (sub_82363C00) uploads 1920, 6016 and 10112 (vertex / pixel float constants, vertex bools);
// SetPixelShaderConstantF (sub_82356A70) writes from 6016.
constexpr uint32_t kDeviceOffsetConstants = 0x480;          // [same]  high
constexpr uint32_t kDeviceOffsetTextureFetch = 0x480;       // [same]  high
constexpr uint32_t kDeviceOffsetVertexFetch = 0x6F0;        // [same]  high
constexpr uint32_t kDeviceOffsetVertexShaderF = 0x780;      // [same]  high
constexpr uint32_t kDeviceOffsetPixelShaderF = 0x1780;      // [same]  high
constexpr uint32_t kDeviceOffsetVertexShaderB = 0x2780;     // [same]  high

// ---------------------------------------------------------------------------------------------------------------
// Fences, flags, threads: N&B's 0x2A88 block, 512 bytes earlier
// ---------------------------------------------------------------------------------------------------------------

constexpr uint32_t kDeviceOffsetCreationThreadId = 10376;  // sub_82366A30 stores the thread id [10888]  high
constexpr uint32_t kDeviceOffsetIsTitleProcess = 10380;    // sub_82366A30, KeGetCurrentProcessType [10892]  high
// The block the GPU writes back: +0 the completed fence (BlockOnFence sub_8235AA78), +60 the ring's read pointer
// (wait for ring space sub_8235A270).
constexpr uint32_t kDeviceOffsetWriteBack = 10384;   // pointer, set by the ring start-up sub_8235AF08  high
constexpr uint32_t kDeviceOffsetFenceTag = 10396;    // current fence: stored into resources when unbound [11036 SA2, 0x2A9C N&B]  high
// SynchronizeToPresentationInterval (sub_8235B5E0) sets 0x40, Swap (sub_8235B750) clears it.
constexpr uint32_t kDeviceOffsetSwapFlags = 10433;   // [0x2ABD]  high
constexpr uint8_t kSwapFlagPending = 0x40;           // [0x10]  high
// Bit 0x04 of +10432 sends the draws down the predicated-tiling path (DrawIndexedVertices sub_82357B30).
constexpr uint32_t kDeviceOffsetFlags = 10432;       // medium

// ---------------------------------------------------------------------------------------------------------------
// The register packets: N&B's order and sizes, 1088 bytes later (after the fence block, not before it)
// ---------------------------------------------------------------------------------------------------------------

// FlushState (sub_82363E20) uploads each one with its first register: 0x2000 from 11456, 0x2100 from 11532, 0x2180
// from 11616, 0x2200 from 11636, 0x2280 from 11684, 0x2300 from 11768, 0x2380 from 11920. The window packet
// (0x2080, three registers, sub_823537B0) sits between the destination and values packets.
constexpr uint32_t kDeviceOffsetDestinationPacket = 11456;  // 64 bytes [0x2880]  high
constexpr uint32_t kDeviceOffsetWindowPacket = 11520;       // 12 bytes [0x28C0]  high: sub_82355E08 writes its scissor pair (+4, +8)
constexpr uint32_t kDeviceOffsetValuesPacket = 11532;       // 84 bytes [0x28CC]  high
constexpr uint32_t kDeviceOffsetProgramPacket = 11616;      // 20 bytes [0x2920]  high
constexpr uint32_t kDeviceOffsetControlPacket = 11636;      // 48 bytes [0x2934]  high
constexpr uint32_t kDeviceOffsetTessellatorPacket = 11684;  // 84 bytes [0x2964]  high
constexpr uint32_t kDeviceOffsetMiscPacket = 11768;         // 152 bytes [0x29B8]  high
constexpr uint32_t kDeviceOffsetPointPacket = 11920;        // 32 bytes [0x2A50]  high
// SetTexture (sub_82359940) clamps slot n's mip range with the bytes at 12046 + n and 12072 + n (two 26-byte arrays,
// as N&B's m_MaxAnisotropy / m_ZFilter at 0x2A70 / 0x2A8A, but not right after the point packet).
constexpr uint32_t kDeviceOffsetSamplerBytesA = 12046;  // [26]  medium
constexpr uint32_t kDeviceOffsetSamplerBytesB = 12072;  // [26]  medium

// ---------------------------------------------------------------------------------------------------------------
// Bound objects
// ---------------------------------------------------------------------------------------------------------------

constexpr uint32_t kDeviceOffsetVertexDeclaration = 11408;  // SetVertexDeclaration sub_82357400 [0x2E2C]  high
// The stream flush (sub_82362980) compares the strides of the last flush (+11424, 16 bytes) with +12688.
constexpr uint32_t kDeviceOffsetFlushedStrides = 11424;     // medium
constexpr uint32_t kDeviceOffsetIndexBuffer = 12532;        // SetIndices sub_82356210 [0x3094]  high
// SetDepthStencilSurface (sub_823565F8) checks the four targets at 12536-12548 and stores the depth at 12552.
constexpr uint32_t kDeviceOffsetRenderTargets = 12536;      // [4] [0x3098]  high
constexpr uint32_t kDeviceOffsetDepthStencil = 12552;       // [0x30A8]  high
// SetStreamSource (sub_82356118): stream n at 12556 + 8 n = {offset, vertex buffer}; N&B keeps a pointer array.
constexpr uint32_t kDeviceOffsetStreams = 12556;            // [16] of {u32 offset, u32 buffer} [0x30AC, pointers only]  high
constexpr uint32_t kStreamEntrySize = 8;                    // [4]  high
constexpr uint32_t kDeviceOffsetStreamStrides = 12688;      // u8[16], stride / 4 [0x30F0]  high
// SetTexture (sub_82359940): slot n at 4 * (3176 + n); device release (sub_82366CA0) walks 26 of them.
constexpr uint32_t kTextureSlots = 26;                      // [same]  high
constexpr uint32_t kDeviceOffsetTextures = 12704;           // [26] [0x3100]  high
// SetPixelShader (sub_82356F50) / SetVertexShader (sub_82357240); the device release drops the pixel shader at 12944.
constexpr uint32_t kDeviceOffsetPixelShader = 12944;        // [0x3194]  high
constexpr uint32_t kDeviceOffsetVertexShader = 12948;       // [0x3198]  high
// KickOff (sub_8235A980) does nothing while +13536 is set: a command buffer is being recorded.
constexpr uint32_t kDeviceOffsetCommandBuffer = 13536;      // [13516]  medium
// The tiling path of the draws appends to the list at 13552 (+8 current, +12 limit).
constexpr uint32_t kDeviceOffsetTileList = 13552;           // low

// Not found yet: the predication mask (N&B 0x31A4), BeginVertices' ring end (0x3484), the swap count (0x40B0) and the
// swap / present fence tags (0x2AB0, 0x3A5C). Swap (sub_8235B750) writes 13992, 14040 / 14044 (a fence pair),
// 20472, 20548 (+2 a swap) and 20584: the candidates for them.

// ---------------------------------------------------------------------------------------------------------------
// Resources: a 12-byte header, not N&B's 24
// ---------------------------------------------------------------------------------------------------------------

// Binding adds 0x80000 to Common and unbinding takes it off and stores the device's current fence at +4 (SetIndices,
// SetStreamSource, SetTexture, SetDepthStencilSurface all do it the same way); sub_82352708 runs when the count
// reaches zero. The data then starts at +12:
//   index buffer:  +12 address (DrawIndexedVertices sub_82357B30); Common bit 31: 32-bit indices
//   vertex buffer: +12 address, +16 size (the stream flush sub_82362980)
//   texture:       +16..+36 the fetch constant's sources (SetTexture), so +12 is the mip flush
//   surface:       +52 and +56 go to the device at SetDepthStencilSurface: larger than N&B's 48 bytes
constexpr uint32_t kResourceOffsetCommon = 0;   // [same]  high
constexpr uint32_t kResourceOffsetFence = 4;    // [8; +4 is N&B's reference count]  high
constexpr uint32_t kResourceHeaderSize = 12;    // [24]  medium
constexpr uint32_t kResourceBindCountUnit = 0x80000;  // high

// Shaders are not resources of that kind: CreateVertexShader (sub_82357168) makes a 592-byte object, CreatePixelShader
// (sub_82356E60) a 52-byte one, each with a reference count at +4 and a fence at +8; the microcode pointer is at +40
// (vertex) and +12 (pixel). There are no shader containers (no 0x102A11xx magic): the blob handed to Create* is
// {+0 flags, +4 header size, +8 microcode size, header, microcode}.
constexpr uint32_t kVertexShaderObjectSize = 592;   // high
constexpr uint32_t kPixelShaderObjectSize = 52;     // high
constexpr uint32_t kVertexShaderMicrocode = 40;     // high
constexpr uint32_t kPixelShaderMicrocode = 12;      // high

}  // namespace tt::d3d
