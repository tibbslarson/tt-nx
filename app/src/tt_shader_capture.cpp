// tt-nx's shader capture build (step 7, diagnostic only; cmake -DTT_SHADER_CAPTURE=ON).
//
// Table Tennis's Direct3D (2.0.2417) has no shader containers: the game hands CreateVertexShader / CreatePixelShader a
// blob of {+0 flags, +4 header size, +8 microcode size, header, microcode} (docs/tt-d3d-notes.md). Renut's translator
// (XenosRecomp) reads containers, so step 7 needs every blob the game makes, to see what the header holds and to
// translate them. The shaders come from the game's files and from default.xex, so the simplest complete list is the
// one the game itself hands Direct3D while it runs. This build writes, into out/tt_shader_capture (relative to the
// folder the game was started from, or TT_SHADER_CAPTURE_DIR):
//
//   vs_<hash>.bin / ps_<hash>.bin   each blob once, as the game passed it (hash: FNV-1a 64 of the microcode)
//   decl_<hash>.bin                 each vertex declaration's elements (12 bytes each, with the 0xFF end marker)
//   device_swap_<n>.bin             the whole device (0x5080 bytes) at Swaps 600-603, to find the swap count and the
//                                   fence tags that tt_d3d_layout.h is still missing
//   capture.csv                     one line per call: what, hash, guest address, sizes, Swap count at the time
//
// These files are the game's own data: they stay on your computer and never go into the repository.
// The game's behaviour does not change: every hook runs the original function.

#include <rex/ppc.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>

extern "C" void __imp__sub_82357168(PPCContext& __restrict ctx, uint8_t* base);  // CreateVertexShader
extern "C" void __imp__sub_82356E60(PPCContext& __restrict ctx, uint8_t* base);  // CreatePixelShader
extern "C" void __imp__sub_82357480(PPCContext& __restrict ctx, uint8_t* base);  // CreateVertexDeclaration
extern "C" void __imp__sub_8235B750(PPCContext& __restrict ctx, uint8_t* base);  // Swap

namespace {

constexpr uint32_t kDeviceSize = 0x5080;  // tt_d3d_layout.h kDeviceAllocSize
constexpr uint32_t kFirstDeviceSwap = 600;
constexpr uint32_t kDeviceSwaps = 4;
constexpr uint32_t kMaxBlob = 1u << 20;
constexpr uint32_t kMaxDeclElements = 64;

uint32_t Be32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, 4);
  return __builtin_bswap32(v);
}
uint16_t Be16(const uint8_t* base, uint32_t address) {
  uint16_t v;
  std::memcpy(&v, base + address, 2);
  return __builtin_bswap16(v);
}

uint64_t Fnv1a64(const uint8_t* data, size_t size) {
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < size; ++i) {
    h ^= data[i];
    h *= 0x100000001B3ull;
  }
  return h;
}

struct Capture {
  std::mutex mutex;
  std::filesystem::path dir;
  FILE* csv = nullptr;
  std::unordered_set<std::string> written;
  std::atomic<uint32_t> swaps{0};

  Capture() {
    const char* env = std::getenv("TT_SHADER_CAPTURE_DIR");
    dir = env && *env ? env : "out/tt_shader_capture";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    csv = std::fopen((dir / "capture.csv").string().c_str(), "w");
    if (csv) {
      std::fprintf(csv, "what,hash,guest_address,flags,header_size,data_size,swap\n");
      std::fflush(csv);
    }
  }

  // Never destroyed: the game may still create shaders while static destructors run.
  static Capture& Get() {
    static Capture* capture = new Capture;
    return *capture;
  }

  void Write(const std::string& name, const uint8_t* data, size_t size) {
    if (!written.insert(name).second) return;
    if (FILE* f = std::fopen((dir / name).string().c_str(), "wb")) {
      std::fwrite(data, 1, size, f);
      std::fclose(f);
    }
  }

  void Line(const char* what, uint64_t hash, uint32_t address, uint32_t flags, uint32_t header, uint32_t data) {
    if (!csv) return;
    std::fprintf(csv, "%s,%016llx,%08X,%08X,%u,%u,%u\n", what, static_cast<unsigned long long>(hash), address, flags,
                 header, data, swaps.load(std::memory_order_relaxed));
    std::fflush(csv);
  }

  void Shader(const char* stage, uint32_t blob, const uint8_t* base) {
    if (blob == 0) return;
    const uint32_t flags = Be32(base, blob + 0);
    const uint32_t header = Be32(base, blob + 4);
    const uint32_t microcode = Be32(base, blob + 8);
    std::lock_guard lock(mutex);
    if (header < 12 || header > kMaxBlob || microcode > kMaxBlob) {
      Line(stage, 0, blob, flags, header, microcode);  // not the layout we expect: record it, write nothing
      return;
    }
    const uint64_t hash = Fnv1a64(base + blob + header, microcode);
    char name[64];
    std::snprintf(name, sizeof(name), "%s_%016llx.bin", stage, static_cast<unsigned long long>(hash));
    Write(name, base + blob, header + microcode);
    Line(stage, hash, blob, flags, header, microcode);
  }

  void Declaration(uint32_t elements, const uint8_t* base) {
    if (elements == 0) return;
    uint32_t count = 0;
    while (count < kMaxDeclElements && Be16(base, elements + count * 12) != 0xFF) ++count;
    const uint32_t size = (count + 1) * 12;
    std::lock_guard lock(mutex);
    const uint64_t hash = Fnv1a64(base + elements, size);
    char name[64];
    std::snprintf(name, sizeof(name), "decl_%016llx.bin", static_cast<unsigned long long>(hash));
    Write(name, base + elements, size);
    Line("decl", hash, elements, 0, 0, count);
  }

  void Swap(uint32_t device, const uint8_t* base) {
    const uint32_t n = swaps.fetch_add(1, std::memory_order_relaxed);
    if (device == 0 || n < kFirstDeviceSwap || n >= kFirstDeviceSwap + kDeviceSwaps) return;
    std::lock_guard lock(mutex);
    char name[64];
    std::snprintf(name, sizeof(name), "device_swap_%u.bin", n);
    Write(name, base + device, kDeviceSize);
    Line("device", 0, device, 0, 0, kDeviceSize);
  }
};

}  // namespace

extern "C" void sub_82357168(PPCContext& __restrict ctx, uint8_t* base) {
  Capture::Get().Shader("vs", ctx.r3.u32, base);
  __imp__sub_82357168(ctx, base);
}
extern "C" void sub_82356E60(PPCContext& __restrict ctx, uint8_t* base) {
  Capture::Get().Shader("ps", ctx.r3.u32, base);
  __imp__sub_82356E60(ctx, base);
}
extern "C" void sub_82357480(PPCContext& __restrict ctx, uint8_t* base) {
  Capture::Get().Declaration(ctx.r3.u32, base);
  __imp__sub_82357480(ctx, base);
}
extern "C" void sub_8235B750(PPCContext& __restrict ctx, uint8_t* base) {
  Capture::Get().Swap(ctx.r3.u32, base);
  __imp__sub_8235B750(ctx, base);
}
