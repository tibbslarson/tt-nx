/**
 * @file    gpu/d3d/d3d.h
 * @brief   Guest D3D (Xbox 360 XDK) layouts as used by Banjo-Kazooie: Nuts & Bolts.
 *
 * tt-nx (step 7d): Table Tennis's Direct3D (D3D9LTCG 2.0.2417), from tt-nx's
 * app/src/tt_d3d_layout.h, which names the function every value was read from.
 * The constants block and the register packets are N&B's; the resources have a
 * 12-byte header with an Xbox-style Common word, and the device's head and
 * private part are Table Tennis's own. N&B's (or SA2's) value is in brackets.
 * Fields marked "unknown" were not found in Table Tennis's code: the renderer
 * only reads them on paths Table Tennis does not take (tiling, command buffers).
 *
 * Offsets come from N&B's own default.xex IDB (typed D3DDevice / D3DConstants /
 * GPU_*PACKET and resource structs); every one is static_asserted. Only fields
 * the renderer reads or maintains are named.
 *
 * sa2-nx (2026-10-20): Sonic Adventure 2's XDK (Direct3D 2.0.21076, N&B's is
 * 2.0.7645). The public device, the packets, the constants and the resource,
 * shader and surface headers are N&B's byte for byte; the CDevice-private part
 * is not: N&B's 0x2A88-0x2ABF block lies 128 bytes later, the vertex
 * declaration 420 later, the bound objects (0x3094-0x3400) 376 later and the
 * fields from 0x3400 on 400-412 later, and the device is 0x6080 bytes. Each
 * private offset below was read from SA2's own code (named in the comment);
 * N&B's value follows it. Sonic & All-Stars Racing Transformed (21119) has the
 * same layout.
 */
#pragma once

#include <cstddef>

#include <rex/types.h>

namespace renut::gpu::d3d {

// ---------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------

// tt-nx: Table Tennis's Common word is the original Xbox's: the reference count
// in bits 0-15, the type in bits 16-18, the bind count in bits 19-23 (each
// SetTexture/SetStreamSource/SetIndices/Set*Surface adds 0x80000), bit 24 a
// resource Direct3D made, bit 31 an index buffer's 32-bit indices or a surface
// with EDRAM (the resource teardown sub_82352708, the surface create
// sub_823594E0). Shaders and declarations are objects of their own.
enum class ResourceType : u32 {
  VertexBuffer = 1,
  IndexBuffer = 2,
  Texture = 3,
  Surface = 4,
  // Not Common types in Table Tennis's Direct3D (Renut's own records only).
  VertexDeclaration = 5,
  VertexShader = 6,
  PixelShader = 7,
  ConstantBuffer = 8,
  CommandBuffer = 9,
  AsyncCommandBufferCall = 10,
  PerfCounterBatch = 11,
  OcclusionQueryBatch = 12,
  Volume = 16,
  VolumeTexture = 17,
  CubeTexture = 18,
  ArrayTexture = 19,
  LineTexture = 20,
};
constexpr u32 kCommonTypeShift = 16;
constexpr u32 kCommonTypeMask = 0x7;
constexpr u32 kCommonRefCountMask = 0xFFFF;
constexpr u32 kCommonBindCountUnit = 0x80000;
constexpr u32 kCommonD3DCreated = 0x01000000;
constexpr u32 CommonType(u32 common) {
  return (common >> kCommonTypeShift) & kCommonTypeMask;
}

// {Common, Fence, BaseFlush} [N&B's 24 bytes: Common, ReferenceCount, Fence,
// ReadFence, Identifier, BaseFlush]. Unbinding stores the device's current
// fence at +4; the surface create sets +8 to 0xFFFF0000, N&B's BaseFlush value.
struct Resource {
  be_u32 Common;     // +0x00
  be_u32 Fence;      // +0x04
  be_u32 BaseFlush;  // +0x08
};
static_assert(sizeof(Resource) == 12);

struct TextureFetchConstant {
  be_u32 dword[6];
};
static_assert(sizeof(TextureFetchConstant) == 24);

// A texture header holds the CPU addresses of its base and mip data; the
// GPU address is what D3DDevice_SetTexture (0x8222F410) writes into the
// device's fetch constant: the low 29 bits, plus 4 KB for the 0xE0000000
// (4 KB page) physical view, which starts at physical 0x1000.
constexpr u32 CpuToGpuAddress(u32 cpu_address) {
  return (cpu_address & 0x1FFFFFFFu) + (((cpu_address >> 20) + 0x200u) & 0x1000u);
}

struct VertexFetchConstant {
  be_u32 dword[2];
};
static_assert(sizeof(VertexFetchConstant) == 8);

// D3DBaseTexture: 40 bytes (CreateTexture sub_823593C0, its header sub_82358FA0;
// the teardown frees Format.dword[1] and dword[5], the base and mip data).
struct BaseTexture {
  Resource resource;            // +0x00
  be_u32 MipFlush;              // +0x0C
  TextureFetchConstant Format;  // +0x10
};
static_assert(sizeof(BaseTexture) == 40);
static_assert(offsetof(BaseTexture, Format) == 0x10);

// D3DSurface: 64 bytes (sub_823594E0, which also makes the automatic back and
// depth buffers). A texture-style fetch constant at +0x10 (its size word holds
// the dimensions, its format word the GPU format) and the render back-end
// registers after it [N&B: a 48-byte header with SurfaceDesc at +0x18].
struct Surface {
  Resource resource;            // +0x00
  be_u32 MipFlush;              // +0x0C
  TextureFetchConstant Format;  // +0x10
  be_u32 EdramSize;             // +0x28 bytes (5120 per tile)
  be_u32 Unknown2C;             // +0x2C
  be_u32 SurfaceInfo;           // +0x30 RB_SURFACE_INFO: pitch 0-13, msaa 16-17
  be_u32 ColorInfo;             // +0x34 RB_COLOR_INFO / RB_DEPTH_INFO: EDRAM base, format at 16
  be_u32 HiControl;             // +0x38 (depth surfaces: bit 0 owns the HiZ memory)
  be_u32 Unknown3C;             // +0x3C
};
static_assert(sizeof(Surface) == 64);
static_assert(offsetof(Surface, SurfaceInfo) == 0x30);
static_assert(offsetof(Surface, ColorInfo) == 0x34);

// D3DVertexBuffer: the CPU address and the size, from which the stream flush
// (sub_82362980) builds the fetch constant [N&B: the fetch constant itself].
struct VertexBuffer {
  Resource resource;  // +0x00
  be_u32 Address;     // +0x0C
  be_u32 Size;        // +0x10
};
static_assert(sizeof(VertexBuffer) == 20);

// D3DIndexBuffer (DrawIndexedVertices sub_82357B30 reads +0x0C).
struct IndexBuffer {
  Resource resource;  // +0x00
  be_u32 Address;     // +0x0C
  be_u32 Size;        // +0x10
};
static_assert(sizeof(IndexBuffer) == 20);

// Renut's own records of shaders and declarations start with a resource
// header (Table Tennis's objects keep a reference count at +4 instead).
struct Shader {
  Resource resource;
};
static_assert(sizeof(Shader) == 12);

// The microcode container handed to CreateVertexShader / CreatePixelShader
// (same layout XenosRecomp's shader.h reads).
struct ShaderContainer {
  be_u32 flags;
  be_u32 virtualSize;
  be_u32 physicalSize;
  be_u32 fieldC;
  be_u32 constantTableOffset;
  be_u32 definitionTableOffset;
  be_u32 shaderOffset;
  be_u32 field1C;
  be_u32 field20;
};
static_assert(sizeof(ShaderContainer) == 0x24);

// ---------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------

constexpr u32 kTextureFetchSlots = 26;
constexpr u32 kVertexFetchConstants = 18;
constexpr u32 kFirstVertexFetchIndex = 78;  // Xenos vfetch index of VertexFetch[0]

// _D3DConstants, the register image D3D keeps for the GPU.
struct Constants {
  TextureFetchConstant TextureFetch[kTextureFetchSlots];  // +0x000
  VertexFetchConstant VertexFetch[kVertexFetchConstants];  // +0x270
  be_f32 VertexShaderF[256][4];                           // +0x300
  be_f32 PixelShaderF[256][4];                            // +0x1300
  be_u32 VertexShaderB[4];                                // +0x2300
  be_u32 PixelShaderB[4];                                 // +0x2310
  be_u32 VertexShaderI[16];                               // +0x2320
  be_u32 PixelShaderI[16];                                // +0x2360
};
static_assert(sizeof(Constants) == 9120);
static_assert(offsetof(Constants, VertexFetch) == 0x270);
static_assert(offsetof(Constants, VertexShaderF) == 0x300);
static_assert(offsetof(Constants, PixelShaderF) == 0x1300);
static_assert(offsetof(Constants, VertexShaderB) == 0x2300);
static_assert(offsetof(Constants, VertexShaderI) == 0x2320);

struct DestinationPacket {
  be_u32 SurfaceInfo;      // +0x00
  be_u32 Color0Info;       // +0x04
  be_u32 DepthInfo;        // +0x08
  be_u32 Color1Info;       // +0x0C
  be_u32 Color2Info;       // +0x10
  be_u32 Color3Info;       // +0x14
  be_u32 CoherDestBase[8]; // +0x18
  be_u32 ScreenScissorTL;  // +0x38
  be_u32 ScreenScissorBR;  // +0x3C
};
static_assert(sizeof(DestinationPacket) == 64);

struct WindowPacket {
  be_u32 WindowOffset;
  be_u32 WindowScissorTL;
  be_u32 WindowScissorBR;
};
static_assert(sizeof(WindowPacket) == 12);

struct ValuesPacket {
  be_u32 MaxVtxIndx;            // +0x00
  be_u32 MinVtxIndx;            // +0x04
  be_u32 IndxOffset;            // +0x08
  be_u32 MultiPrimIbResetIndx;  // +0x0C
  be_u32 ColorMask;             // +0x10
  be_f32 BlendRed;              // +0x14
  be_f32 BlendGreen;            // +0x18
  be_f32 BlendBlue;             // +0x1C
  be_f32 BlendAlpha;            // +0x20
  be_u32 Unused[3];             // +0x24
  be_u32 StencilRefMaskBF;      // +0x30
  be_u32 StencilRefMask;        // +0x34
  be_f32 AlphaRef;              // +0x38
  be_f32 VportXScale;           // +0x3C
  be_f32 VportXOffset;          // +0x40
  be_f32 VportYScale;           // +0x44
  be_f32 VportYOffset;          // +0x48
  be_f32 VportZScale;           // +0x4C
  be_f32 VportZOffset;          // +0x50
};
static_assert(sizeof(ValuesPacket) == 84);

struct ProgramPacket {
  be_u32 ProgramControl;
  be_u32 ContextMisc;
  be_u32 InterpolatorControl;
  be_u32 Wrapping0;
  be_u32 Wrapping1;
};
static_assert(sizeof(ProgramPacket) == 20);

struct ControlPacket {
  be_u32 DepthControl;      // +0x00
  be_u32 BlendControl0;     // +0x04
  be_u32 ColorControl;      // +0x08
  be_u32 HiControl;         // +0x0C
  be_u32 ClipControl;       // +0x10
  be_u32 ModeControl;       // +0x14
  be_u32 VteControl;        // +0x18
  be_u32 Unused;            // +0x1C
  be_u32 EdramModeControl;  // +0x20
  be_u32 BlendControl1;     // +0x24
  be_u32 BlendControl2;     // +0x28
  be_u32 BlendControl3;     // +0x2C
};
static_assert(sizeof(ControlPacket) == 48);

// tt-nx: Table Tennis's device, 0x5080 bytes (sub_82359A98 allocates it for
// the game's device set-up sub_8214F648, aligned 128) [SA2 0x6080, N&B 0x5E00].
// The head differs from N&B's (the ring first, the dirty masks after it, 97
// render states); the constants at 0x480 and the register packets are N&B's,
// the packets 1088 bytes later, after the fence block.
constexpr u32 kDeviceAllocSize = 0x5080;
constexpr u32 kDeviceAlignment = 0x80;
constexpr u32 kRenderStates = 97;  // InitializeApiState sub_82366300 [101]

struct Device {
  be_u32 m_pRing;                     // +0x0000 [0x30] every packet writer compares it with +8
  be_u32 Unknown0004;                 // +0x0004 (perhaps m_pRingGuarantee [0x38])
  be_u32 m_pRingLimit;                // +0x0008 [0x34] KickOff (sub_8235A980) past it
  be_u32 m_ReferenceCount;            // +0x000C [0x3C] the device init stores 1
  be_u64 m_Pending[5];                // +0x0010 [0x00] D3DTAGCOLLECTION dirty masks
  u8 pad_0038[0x60 - 0x38];           // +0x0038
  be_u32 m_SetRenderStateCall[kRenderStates];   // +0x0060 [0x040]
  be_u32 m_SetSamplerStateCall[20];   // +0x01E4 [0x1D4]
  be_u32 m_GetRenderStateCall[kRenderStates];   // +0x0234 [0x224]
  be_u32 m_GetSamplerStateCall[20];   // +0x03B8 [same]
  u8 pad_0408[0x480 - 0x408];         // +0x0408
  Constants m_Constants;              // +0x0480 [same]
  be_f32 m_ClipPlanes[6][4];          // +0x2820 [same] (unknown: not checked in Table Tennis's code)
  u8 private_2880[11456 - 0x2880];    // +0x2880 the fence and thread block (10376-10600) and more
  DestinationPacket m_DestinationPacket;  // +11456 [0x2880]
  WindowPacket m_WindowPacket;        // +11520 [0x28C0]
  ValuesPacket m_ValuesPacket;        // +11532 [0x28CC]
  ProgramPacket m_ProgramPacket;      // +11616 [0x2920]
  ControlPacket m_ControlPacket;      // +11636 [0x2934]
  u8 m_TessellatorPacket[84];         // +11684 [0x2964]
  u8 m_MiscPacket[152];               // +11768 [0x29B8]
  u8 m_PointPacket[32];               // +11920 [0x2A50]
  u8 private_11952[kDeviceAllocSize - 11952];  // +11952 bound objects and the rest
};
static_assert(sizeof(Device) == kDeviceAllocSize);
static_assert(offsetof(Device, m_pRing) == 0);
static_assert(offsetof(Device, m_pRingLimit) == 8);
static_assert(offsetof(Device, m_ReferenceCount) == 12);
static_assert(offsetof(Device, m_Pending) == 16);
static_assert(offsetof(Device, m_SetRenderStateCall) == 0x60);
static_assert(offsetof(Device, m_SetSamplerStateCall) == 0x1E4);
static_assert(offsetof(Device, m_GetRenderStateCall) == 0x234);
static_assert(offsetof(Device, m_GetSamplerStateCall) == 0x3B8);
static_assert(offsetof(Device, m_Constants) == 0x480);
static_assert(offsetof(Device, m_DestinationPacket) == 11456);
static_assert(offsetof(Device, m_WindowPacket) == 11520);
static_assert(offsetof(Device, m_ValuesPacket) == 11532);
static_assert(offsetof(Device, m_ProgramPacket) == 11616);
static_assert(offsetof(Device, m_ControlPacket) == 11636);
static_assert(offsetof(Device, m_TessellatorPacket) == 11684);
static_assert(offsetof(Device, m_MiscPacket) == 11768);
static_assert(offsetof(Device, m_PointPacket) == 11920);
// Packet offsets the renderer compares as ranges.
constexpr u32 kDeviceOffsetDestinationPacket = 11456;
constexpr u32 kDeviceOffsetWindowPacket = 11520;
constexpr u32 kDeviceOffsetTessellatorPacket = 11684;
// PA_SU_VTX_CNTL, the misc packet's third word (register 0x2302) [N&B 0x29C0].
constexpr u32 kDeviceOffsetVtxCntl = 11768 + 8;
// SetViewport (sub_82355ED0): the D3DVIEWPORT9, X, Y, Width, Height as DWORDs,
// MinZ and MaxZ floats [N&B: floats at 0x3168].
constexpr u32 kDeviceOffsetViewport = 12808;
// SetTexture (sub_82359940) clamps slot n's mip range with these [N&B's
// m_MaxAnisotropy / m_ZFilter at 0x2A70 / 0x2A8A, right after the point packet].
constexpr u32 kDeviceOffsetSamplerBytesA = 12046;  // u8[26]
constexpr u32 kDeviceOffsetSamplerBytesB = 12072;  // u8[26]

// CDevice-private fields (byte offsets into the allocation).
constexpr u32 kDeviceOffsetCreationThreadId = 10376;  // the device init sub_82366A30 [SA2 11016]
constexpr u32 kDeviceOffsetIsTitleProcess = 10380;    // sub_82366A30, KeGetCurrentProcessType [SA2 11020]
constexpr u32 kDeviceOffsetBehaviorFlags = 20592;     // the game's device set-up sub_8214F648 [SA2 24392]

// Bound objects the Set* calls store (guest VAs).
constexpr u32 kDeviceOffsetVertexDeclaration = 11408;  // SetVertexDeclaration sub_82357400 [SA2 12240]
constexpr u32 kDeviceOffsetIndexBuffer = 12532;        // SetIndices sub_82356210 [SA2 12812]
constexpr u32 kDeviceOffsetRenderTargets = 12536;      // SetRenderTarget, [4] [SA2 12816]
constexpr u32 kDeviceOffsetDepthStencil = 12552;       // SetDepthStencilSurface sub_823565F8 [SA2 12832]
// SetStreamSource (sub_82356118): stream n at 12556 + 8 n = {offset, vertex
// buffer} [SA2 12836: a pointer array]. Read with StreamSourceOffset.
constexpr u32 kDeviceOffsetStreamSources = 12556;
constexpr u32 kStreamSourceStride = 8;
constexpr u32 StreamSourceOffset(u32 stream) {
  return kDeviceOffsetStreamSources + stream * kStreamSourceStride + 4;
}
constexpr u32 kDeviceOffsetStreamStrides = 12688;      // u8[16], stride / 4 [SA2 12904]
constexpr u32 kDeviceOffsetTextures = 12704;           // SetTexture sub_82359940, [26] [SA2 12920]
constexpr u32 kDeviceOffsetPixelShader = 12944;        // SetPixelShader sub_82356F50 [SA2 13068]
constexpr u32 kDeviceOffsetVertexShader = 12948;       // SetVertexShader sub_82357240 [SA2 13072]
// In m_TessellatorPacket (registers 0x2280 on): VGT_HOS_CNTL and the float
// VGT_HOS_MAX_TESS_LEVEL / VGT_HOS_MIN_TESS_LEVEL; N&B's place in the packet.
constexpr u32 kDeviceOffsetTessellationControl = 11684 + 0x14;
constexpr u32 kDeviceOffsetMaxTessellationLevel = 11684 + 0x18;
constexpr u32 kDeviceOffsetMinTessellationLevel = 11684 + 0x1C;
// Tile predication mask of the draws that follow (SetPredication
// sub_8235BF00: 0 for none) [SA2 13084]. The renderer reads it only while
// tiling. 12964 is 1 while the mask is non-zero.
constexpr u32 kDeviceOffsetPredication = 12960;
// Not a D3DCommandBuffer in Table Tennis: BeginTiling (sub_8235C038, through
// sub_82367A90) sets it while the tiles' commands are collected, and KickOff
// (sub_8235A980) and BlockOnFence (sub_8235AA78) do not submit then. The game
// records no command buffers (guest/command_buffers.cpp, RecordingBuffer).
constexpr u32 kDeviceOffsetCommandBuffer = 13536;
// The leading part of the device the draw, clear and resolve paths read (to
// past the bound shaders and the predication mask); a copy of it stands in for
// the device when a recorded command buffer is replayed.
constexpr u32 kDeviceSnapshotSize = 12968;
static_assert(kDeviceOffsetVertexShader + 4 <= kDeviceSnapshotSize);
static_assert(kDeviceOffsetPredication + 4 <= kDeviceSnapshotSize);
// m_pRing the inline end of BeginVertices restores: BeginVertices
// (sub_82357630) stores the ring there, and its callers end with
// m_pRing = [device + 13652] (sub_821501E8) [SA2: N&B's place].
constexpr u32 kDeviceOffsetVerticesRingEnd = 13652;
// Swap bookkeeping (Swap sub_8235B750, SynchronizeToPresentationInterval
// sub_8235B5E0). Table Tennis's own Swap runs under Renut's renderer (its hook
// queues the frame first, hooks/device.cpp), so the renderer writes none of
// these; the swap count is not read either.
constexpr u32 kDeviceOffsetFrontBuffer = 13992;
constexpr u32 kDeviceOffsetSwapCount = 20548;        // low [SA2 16968]
constexpr u32 kDeviceOffsetFenceTag = 10396;         // current fence tag [SA2 11036]
constexpr u32 kDeviceOffsetSwapFenceTag = 14040;     // the last Swap's fence (sub_8235A150 waits for it) [SA2 11056]
constexpr u32 kDeviceOffsetPresentFenceTag = 14044;  // the one before [SA2 15344]
constexpr u32 kDeviceOffsetSwapFlags = 10433;        // [SA2 11069]
constexpr u8 kSwapFlagPending = 0x40;                // [0x10]
constexpr u32 kDeviceOffsetPresentationInterval = 13788;  // D3DPRESENT_PARAMETERS at 13736, +52
// The automatic surfaces the device init's presentation set-up (sub_82366530) makes.
constexpr u32 kDeviceOffsetAutoDepthStencil = 13972;
constexpr u32 kDeviceOffsetAutoFrontBuffer = 13976;
constexpr u32 kDeviceOffsetAutoBackBuffer = 13980;

constexpr u32 kMaxStreams = 16;
constexpr u32 kMaxRenderTargets = 4;

// Stream n's vertex fetch constant is VertexFetch[17 - n] (Xenos index 95 - n).
constexpr u32 StreamFetchIndex(u32 stream) {
  return kVertexFetchConstants - 1 - stream;
}

// Common bits of an index buffer: bit 31 32-bit indices. tt-nx: the endian
// mode is not in Common: DrawIndexedVertices (sub_82357B30) sends 8-in-32 for
// 32-bit indices and 8-in-16 for 16-bit ones [N&B: Common bits 29-30].
constexpr u32 kIndexBufferCommon32Bit = 0x80000000u;
constexpr u32 IndexBufferEndian(u32 common) {
  return (common & kIndexBufferCommon32Bit) ? 2u : 1u;
}

// What the renderer reads of a surface, in N&B's words (D3DSURFACE after its
// Resource header, SetSurfaceHeader 0x82655A40). tt-nx: made from Table
// Tennis's header by ReadSurfaceDesc: Size in N&B's packing from the fetch
// constant's size word, Format the GPU format from its format word (the low 6
// bits of a D3DFORMAT, all the renderer reads of it).
struct SurfaceDesc {
  be_u32 SurfaceInfo;  // RB_SURFACE_INFO: pitch 0-13, msaa 16-17
  be_u32 ColorInfo;    // RB_COLOR_INFO / RB_DEPTH_INFO: EDRAM base, format at 16
  be_u32 HiControl;
  be_u32 Size;         // (height - 1) << 3 | (width - 1) << 18
  be_u32 Format;       // D3DFORMAT (here only its GPU format bits)
  be_u32 EdramSize;    // bytes (5120 per tile)
};
static_assert(sizeof(SurfaceDesc) == 24);

inline SurfaceDesc ReadSurfaceDesc(const Surface &surface) {
  SurfaceDesc desc;
  const u32 size = surface.Format.dword[2];
  const u32 width_minus_1 = size & 0x1FFF, height_minus_1 = (size >> 13) & 0x1FFF;
  desc.SurfaceInfo = u32(surface.SurfaceInfo);
  desc.ColorInfo = u32(surface.ColorInfo);
  desc.HiControl = u32(surface.HiControl);
  desc.Size = (height_minus_1 << 3) | (width_minus_1 << 18);
  desc.Format = u32(surface.Format.dword[1]) & 0x3F;
  desc.EdramSize = u32(surface.EdramSize);
  return desc;
}

inline u32 SurfaceWidth(u32 size) {
  return ((size >> 18) & 0x3FFF) + 1;
}
inline u32 SurfaceHeight(u32 size) {
  return ((size >> 3) & 0x7FFF) + 1;
}
// D3DFORMAT low 6 bits of the two depth formats (D24S8, D24FS8).
inline bool IsDepthFormat(u32 d3d_format) {
  const u32 f = d3d_format & 0x3F;
  return f == 22 || f == 23;
}

} // namespace renut::gpu::d3d
