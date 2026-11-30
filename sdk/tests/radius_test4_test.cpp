// tt-nx (2026-11-30): app/src/tt_native_vmx.cpp's four-at-once "within a radius" test against the one-at-a-time form
// the recompiled code uses: d = P - C, D = dot3(d, d) as simde_mm_dp_ps(d, d, 0xEF), pass = (R > D in all four lanes).
// The four-at-once form takes four points to lanes, D = (x*x + y*y) + (z*z + 0) (the pairs both dpps and AArch64's
// vaddvq add in), and pass = D < min(R), no pass when R holds a NaN. Random points, centres and radii with lanes of
// every kind (+-0, denormals, infinities, NaNs, huge and tiny values), with the flush-to-zero / denormals-are-zero mode
// off and on; the pass bits must be identical.
//
//   clang++ -O2 -std=c++23 -march=x86-64-v2 -Isdk/include -Isdk/thirdparty/simde -Isdk/thirdparty/simde/simde
//           sdk/tests/radius_test4_test.cpp -o out/tools/radius_test4_test.exe
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <simde/x86/sse4.1.h>
#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace {

uint64_t g_state = 0x243F6A8885A308D3ull;
uint64_t Next() {
  g_state ^= g_state << 13;
  g_state ^= g_state >> 7;
  g_state ^= g_state << 17;
  return g_state;
}

float Lane() {
  static const uint32_t specials[] = {0x00000000u, 0x80000000u, 0x00000001u, 0x807FFFFFu, 0x7F800000u, 0xFF800000u,
                                      0x7FC00000u, 0x7F800001u, 0x00800000u, 0x7F7FFFFFu, 0x1F800000u, 0x5F000000u};
  uint32_t bits;
  const uint64_t r = Next();
  if ((r & 15) == 0) {
    bits = specials[(r >> 4) % (sizeof(specials) / sizeof(specials[0]))];
  } else {
    float f = float(int32_t((r >> 8) & 0xFFFF) - 32768) / float(1u << ((r >> 24) & 15));
    std::memcpy(&bits, &f, 4);
  }
  float out;
  std::memcpy(&out, &bits, 4);
  return out;
}

simde__m128 Vec() { return simde_mm_set_ps(Lane(), Lane(), Lane(), Lane()); }

int OneAtATime(const simde__m128 (&p)[4], simde__m128 c, simde__m128 r) {
  int bits = 0;
  for (int i = 0; i < 4; ++i) {
    const simde__m128 d = simde_mm_sub_ps(p[i], c);
    const simde__m128 dd = simde_mm_dp_ps(d, d, 0xEF);
    if (simde_mm_movemask_ps(simde_mm_cmpgt_ps(r, dd)) == 0xF) bits |= 1 << i;
  }
  return bits;
}

int FourAtOnce(const simde__m128 (&p)[4], simde__m128 c, simde__m128 r) {
  alignas(16) float rl[4];
  simde_mm_store_ps(rl, r);
  bool nan = false;
  float rmin = rl[0];
  for (int l = 0; l < 4; ++l) {
    nan |= rl[l] != rl[l];
    rmin = rl[l] < rmin ? rl[l] : rmin;
  }
  const simde__m128 cx = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(c), 0xFF));
  const simde__m128 cy = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(c), 0xAA));
  const simde__m128 cz = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(c), 0x55));
  const simde__m128 t0 = simde_mm_unpacklo_ps(p[0], p[1]), t1 = simde_mm_unpacklo_ps(p[2], p[3]);
  const simde__m128 t2 = simde_mm_unpackhi_ps(p[0], p[1]), t3 = simde_mm_unpackhi_ps(p[2], p[3]);
  const simde__m128 dx = simde_mm_sub_ps(simde_mm_movehl_ps(t3, t2), cx);
  const simde__m128 dy = simde_mm_sub_ps(simde_mm_movelh_ps(t2, t3), cy);
  const simde__m128 dz = simde_mm_sub_ps(simde_mm_movehl_ps(t1, t0), cz);
  const simde__m128 dd = simde_mm_add_ps(simde_mm_add_ps(simde_mm_setzero_ps(), simde_mm_mul_ps(dz, dz)),
                                               simde_mm_add_ps(simde_mm_mul_ps(dy, dy), simde_mm_mul_ps(dx, dx)));
  return nan ? 0 : simde_mm_movemask_ps(simde_mm_cmpgt_ps(simde_mm_set1_ps(rmin), dd));
}

}  // namespace

int main() {
  uint64_t checked = 0, failures = 0, passes = 0;
  for (int mode = 0; mode < 2; ++mode) {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_setcsr(mode ? (_mm_getcsr() | 0x8040u) : (_mm_getcsr() & ~0x8040u));  // FTZ | DAZ
#endif
    for (int t = 0; t < 2000000; ++t) {
      simde__m128 p[4] = {Vec(), Vec(), Vec(), Vec()};
      const simde__m128 c = Vec();
      // Radii: mostly a positive splat (as the game passes), sometimes four random lanes.
      simde__m128 r;
      if (Next() & 3) {
        const float f = float(Next() % 100000) / 100.0f;
        r = simde_mm_set1_ps(f);
      } else {
        r = Vec();
      }
      // Points near the centre now and then, so passes happen.
      if ((Next() & 3) == 0)
        for (auto &q : p) q = simde_mm_add_ps(c, simde_mm_set_ps(0, Lane() / 65536.0f, Lane() / 65536.0f, Lane() / 65536.0f));
      const int a = OneAtATime(p, c, r), b = FourAtOnce(p, c, r);
      ++checked;
      passes += __builtin_popcount(a);
      if (a != b && ++failures <= 10) std::printf("mismatch (mode %d): one at a time %X, four at once %X\n", mode, a, b);
    }
  }
#if defined(__x86_64__) || defined(_M_X64)
  _mm_setcsr(_mm_getcsr() & ~0x8040u);
#endif
  std::printf("radius_test4_test: %llu groups of four, %llu passes, %llu mismatches\n", (unsigned long long)checked,
              (unsigned long long)passes, (unsigned long long)failures);
  return failures ? 1 : 0;
}
