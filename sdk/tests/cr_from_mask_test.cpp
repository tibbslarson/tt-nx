// rex/ppc/context.h, CRRegister::setFromMask: on AArch64 the full-mask case uses the sign bits' minimum (lt: all
// set) and maximum (eq: none set) instead of movemask == imm / movemask == 0. This runs on a PC: the reference is
// the header's own form (simde's movemask, what the PC build executes), the other side the AArch64 expression written
// with simde's implementation of the NEON instructions (its model of USHR, UMINV and UMAXV). Every 4-lane sign
// pattern with lanes of every kind (+-0, +-denormal, +-normal, +-inf, quiet and signalling NaNs of both signs, compare
// masks), every 16-byte sign pattern of the byte form over random bytes, and random vectors must give the same flags.
//
//   clang++ -O2 -std=c++23 -march=x86-64-v2 -Isdk/include -Isdk/thirdparty/simde -Isdk/thirdparty/simde/simde
//           sdk/tests/cr_from_mask_test.cpp -o out/tools/cr_from_mask_test.exe
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <simde/arm/neon.h>
#include <simde/x86/sse2.h>

namespace {

uint64_t g_state = 0x9E3779B97F4A7C15ull;
uint64_t Next() {
  g_state ^= g_state << 13;
  g_state ^= g_state >> 7;
  g_state ^= g_state << 17;
  return g_state;
}

struct Flags {
  bool lt, eq;
};

Flags ReferencePs(simde__m128 v) {
  const int m = simde_mm_movemask_ps(v);
  return {m == 0xF, m == 0};
}
Flags NeonPs(const uint32_t lanes[4]) {
  const simde_uint32x4_t u = simde_vld1q_u32(lanes);
  const simde_uint32x4_t sign = simde_vshrq_n_u32(u, 31);
  return {simde_vminvq_u32(sign) != 0, simde_vmaxvq_u32(sign) == 0};
}
Flags ReferenceEpi8(simde__m128i v) {
  const int m = simde_mm_movemask_epi8(v);
  return {m == 0xFFFF, m == 0};
}
Flags NeonEpi8(const uint8_t bytes[16]) {
  const simde_uint8x16_t u = simde_vld1q_u8(bytes);
  const simde_uint8x16_t sign = simde_vshrq_n_u8(u, 7);
  return {simde_vminvq_u8(sign) != 0, simde_vmaxvq_u8(sign) == 0};
}

}  // namespace

int main() {
  // Lane values: magnitudes of every kind, each with sign 0 or 1.
  const uint32_t magnitudes[] = {0x00000000u, 0x00000001u, 0x007FFFFFu, 0x00800000u, 0x3F800000u, 0x7F7FFFFFu,
                                 0x7F800000u, 0x7FC00000u, 0x7F800001u, 0x7FFFFFFFu, 0x7FFFFFFFu, 0x12345678u};
  const size_t kinds = sizeof(magnitudes) / sizeof(magnitudes[0]);
  uint64_t checked = 0, failures = 0;
  auto check_ps = [&](const uint32_t lanes[4]) {
    simde__m128 v;
    std::memcpy(&v, lanes, 16);
    const Flags a = ReferencePs(v), b = NeonPs(lanes);
    ++checked;
    if (a.lt != b.lt || a.eq != b.eq) {
      if (++failures <= 10)
        std::printf("ps mismatch %08X %08X %08X %08X: ref lt %d eq %d, neon lt %d eq %d\n", lanes[0], lanes[1],
                    lanes[2], lanes[3], a.lt, a.eq, b.lt, b.eq);
    }
  };
  // Every sign pattern of the four lanes, with every combination of lane kinds for two lanes and the rest varied.
  for (uint32_t pattern = 0; pattern < 16; ++pattern) {
    for (size_t k0 = 0; k0 < kinds; ++k0) {
      for (size_t k1 = 0; k1 < kinds; ++k1) {
        uint32_t lanes[4];
        for (int i = 0; i < 4; ++i) {
          const size_t kind = i == 0 ? k0 : i == 1 ? k1 : (k0 + k1 + i) % kinds;
          lanes[i] = magnitudes[kind] | (((pattern >> i) & 1u) << 31);
        }
        check_ps(lanes);
      }
    }
    // Compare masks (all ones / all zeros per lane), as vcmp* produce.
    uint32_t masks[4];
    for (int i = 0; i < 4; ++i) masks[i] = ((pattern >> i) & 1u) ? 0xFFFFFFFFu : 0u;
    check_ps(masks);
  }
  for (int i = 0; i < 1000000; ++i) {
    uint32_t lanes[4];
    for (auto& l : lanes) l = uint32_t(Next());
    check_ps(lanes);
  }
  // The byte form: every byte's sign bit; the 2^16 sign patterns over random low bits.
  for (uint32_t pattern = 0; pattern < 0x10000; ++pattern) {
    uint8_t bytes[16];
    for (int i = 0; i < 16; ++i) bytes[i] = uint8_t((Next() & 0x7F) | (((pattern >> i) & 1u) << 7));
    simde__m128i v;
    std::memcpy(&v, bytes, 16);
    const Flags a = ReferenceEpi8(v), b = NeonEpi8(bytes);
    ++checked;
    if (a.lt != b.lt || a.eq != b.eq) {
      if (++failures <= 10) std::printf("epi8 mismatch pattern %04X\n", pattern);
    }
  }
  std::printf("cr_from_mask_test: %llu cases, %llu mismatches\n", (unsigned long long)checked,
              (unsigned long long)failures);
  return failures ? 1 : 0;
}
