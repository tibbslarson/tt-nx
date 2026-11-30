// tt-nx (2026-11-30): app/src/tt_native_vmx.cpp's sub_82340900, four constraints' D at once, against the form one
// constraint at a time that it had before (the recompiled code's own form): d = Pa - Pb, D = simde_mm_dp_ps(d, d, 0xEF),
// mask = W1 > D, S = W1 + D, W = W1 + W1 (W1 = lane 2 of the record, splatted), then packed per four constraints. The
// packed form takes the four d to lanes and computes D = (+0 + p1) + (p2 + p3) of host lanes 1-3, mask, S and W packed.
// Random particles and records with lanes of every kind (+-0, denormals, infinities, NaNs), with the flush-to-zero /
// denormals-are-zero mode off and on: the masks and the bits of S and W must be identical (a NaN may differ in payload
// on x86 only, see below).
//
//   clang++ -O2 -std=c++23 -march=x86-64-v2 -Isdk/include -Isdk/thirdparty/simde -Isdk/thirdparty/simde/simde
//           sdk/tests/cloth_pack_test.cpp -o out/tools/cloth_pack_test.exe
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>

#include <simde/x86/sse4.1.h>
#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace {

uint64_t g_state = 0x13198A2E03707344ull;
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

struct Out {
  uint32_t mask[4], s[4], w[4];
};

Out OneAtATime(const simde__m128 (&pa)[4], const simde__m128 (&pb)[4], const simde__m128 (&rec)[4]) {
  Out o{};
  for (int k = 0; k < 4; ++k) {
    const simde__m128 w1 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(rec[k]), 0xAA));
    const simde__m128 d = simde_mm_sub_ps(pa[k], pb[k]);
    const simde__m128 dd = simde_mm_dp_ps(d, d, 0xEF);
    const simde__m128 mask = simde_mm_cmpgt_ps(w1, dd);
    const simde__m128 s = simde_mm_add_ps(w1, dd);
    const simde__m128 w = simde_mm_add_ps(w1, w1);
    alignas(16) uint32_t m4[4], s4[4], w4[4];
    simde_mm_store_ps(reinterpret_cast<float *>(m4), mask);
    simde_mm_store_ps(reinterpret_cast<float *>(s4), s);
    simde_mm_store_ps(reinterpret_cast<float *>(w4), w);
    // The native code packed lane 0 of S and W; the mask is used whole (all four lanes must agree).
    o.mask[k] = (m4[0] == m4[1] && m4[0] == m4[2] && m4[0] == m4[3]) ? m4[0] : 0x12345678u;
    o.s[k] = s4[0];
    o.w[k] = w4[0];
  }
  return o;
}

Out Packed(const simde__m128 (&pa)[4], const simde__m128 (&pb)[4], const simde__m128 (&rec)[4]) {
  simde__m128 d[4];
  for (int j = 0; j < 4; ++j) d[j] = simde_mm_sub_ps(pa[j], pb[j]);
  const simde__m128 t0 = simde_mm_unpacklo_ps(d[0], d[1]), t1 = simde_mm_unpacklo_ps(d[2], d[3]);
  const simde__m128 t2 = simde_mm_unpackhi_ps(d[0], d[1]), t3 = simde_mm_unpackhi_ps(d[2], d[3]);
  const simde__m128 l1 = simde_mm_movehl_ps(t1, t0), l2 = simde_mm_movelh_ps(t2, t3), l3 = simde_mm_movehl_ps(t3, t2);
  const simde__m128 ddp = simde_mm_add_ps(simde_mm_add_ps(simde_mm_setzero_ps(), simde_mm_mul_ps(l1, l1)),
                                          simde_mm_add_ps(simde_mm_mul_ps(l2, l2), simde_mm_mul_ps(l3, l3)));
  const simde__m128 w1p =
      simde_mm_movelh_ps(simde_mm_unpackhi_ps(rec[0], rec[1]), simde_mm_unpackhi_ps(rec[2], rec[3]));
  Out o{};
  simde_mm_storeu_ps(reinterpret_cast<float *>(o.mask), simde_mm_cmpgt_ps(w1p, ddp));
  simde_mm_storeu_ps(reinterpret_cast<float *>(o.s), simde_mm_add_ps(w1p, ddp));
  simde_mm_storeu_ps(reinterpret_cast<float *>(o.w), simde_mm_add_ps(w1p, w1p));
  return o;
}

}  // namespace

int main() {
  uint64_t checked = 0, failures = 0, passes = 0, nan_payloads = 0;
  for (int mode = 0; mode < 2; ++mode) {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_setcsr(mode ? (_mm_getcsr() | 0x8040u) : (_mm_getcsr() & ~0x8040u));  // FTZ | DAZ
#endif
    for (int t = 0; t < 2000000; ++t) {
      simde__m128 pa[4], pb[4], rec[4];
      for (int k = 0; k < 4; ++k) {
        pa[k] = Vec();
        pb[k] = (Next() & 1) ? simde_mm_add_ps(pa[k], simde_mm_set_ps(Lane() / 4096.0f, Lane() / 4096.0f,
                                                                     Lane() / 4096.0f, Lane() / 4096.0f))
                             : Vec();
        rec[k] = Vec();
        if (Next() & 1) {  // a W1 near D now and then, so both sides of the comparison happen
          const simde__m128 d = simde_mm_sub_ps(pa[k], pb[k]);
          alignas(16) float dd[4];
          simde_mm_store_ps(dd, simde_mm_dp_ps(d, d, 0xEF));
          alignas(16) float r[4];
          simde_mm_store_ps(r, rec[k]);
          r[2] = dd[0] * (0.999f + float(Next() % 3) * 0.001f);
          rec[k] = simde_mm_load_ps(r);
        }
      }
      const Out a = OneAtATime(pa, pb, rec), b = Packed(pa, pb, rec);
      ++checked;
      for (int k = 0; k < 4; ++k) passes += a.mask[k] != 0;
      // A NaN result may differ in payload or sign: x86's dpps returns the default NaN where adds pass an input's NaN
      // on (AArch64's vaddvq adds in the packed form's operand order, so the console keeps the same NaN). Any other
      // difference is a failure.
      auto nan = [](uint32_t x) { return (x & 0x7F800000u) == 0x7F800000u && (x & 0x007FFFFFu); };
      bool same = true, nan_only = false;
      for (int k = 0; k < 4; ++k) {
        same &= a.mask[k] == b.mask[k];
        for (const auto [x, y] : {std::pair{a.s[k], b.s[k]}, std::pair{a.w[k], b.w[k]}}) {
          if (x == y) continue;
          if (nan(x) && nan(y)) nan_only = true;
          else same = false;
        }
      }
      nan_payloads += same && nan_only;
      if (!same && ++failures <= 10) {
        std::printf("mismatch (mode %d):", mode);
        for (int k = 0; k < 4; ++k)
          std::printf(" [%08X %08X %08X | %08X %08X %08X]", a.mask[k], a.s[k], a.w[k], b.mask[k], b.s[k], b.w[k]);
        std::printf("\n");
      }
    }
  }
#if defined(__x86_64__) || defined(_M_X64)
  _mm_setcsr(_mm_getcsr() & ~0x8040u);
#endif
  std::printf("cloth_pack_test: %llu groups of four constraints, %llu with W1 > D, %llu mismatches\n",
              (unsigned long long)checked, (unsigned long long)passes, (unsigned long long)failures);
  return failures ? 1 : 0;
}
