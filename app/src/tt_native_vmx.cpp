// tt-nx: native versions of the hottest VMX128 functions of Table Tennis (2026-11-29).
//
// tt_native_vmx (read at start): 0 = the recompiled functions (default), 1 = the native ones, 2 = verify: the native
// one runs against a private copy of the memory it would write, then the recompiled one runs for real and the two
// results are compared byte for byte (the recompiled one's always win, so a mismatch cannot change the game). Every
// 10 s one summary line counts calls and mismatches; the first 16 mismatches are logged with their inputs.
//
// sub_82340900 is a distance-constraint pass over particles (cloth / rope physics: the workers' hottest function,
// docs: out/hot/sub_82340900.md is the local analysis). Arguments: r3 = number of constraints (signed), r4 = the
// particle array (16-byte vectors), r5 = the constraint records (16 bytes: u16 particle a, u16 particle b, then
// three floats W1 W2 W3), f1 = a stiffness factor. The guest processes the records eight at a time (the count rounded
// up to a multiple of 8), loads all 16 particles of a group before it stores any, and stores them in the order
// a0 b0 a1 b1 ... a7 b7. Per constraint and lane, with C0 / C12 two vectors of the game's data, V13 the stiffness
// vector (f1 stored three times on the guest stack, the fourth word whatever the stack holds there):
//   d = Pa - Pb, D = dot3(d, d), sel = W1 > D ? W3 : C0
//   Bv = C12 - (W2 * V13) * sel, E = ((C0 - W2) * V13) * sel
//   F = (1 / (W1 + D)) * (W1 + W1), G = C0 - F
//   Pa' = d * (G * Bv) + Pa, Pb' = d * (G * E) + Pb
// The native version computes exactly these operations with the generated code's own helpers (the pch's simde
// forms, REX_VSEL and REX_BSWAP128) in the same order and with the same operands, so every lane gets the same bits;
// only the divisions differ in form: W1 + D and W1 + W1 are the same in all four lanes, so four constraints share one
// vector division (each lane is still one IEEE division of the same operands). The flush mode is the guest's: off for
// the stfs of f1, on (enableFlushMode, as the generated code) for the vector arithmetic of every group, and on when the
// loop ran. The callers read none of the volatile registers the guest leaves (they reload r5-r7 after the call).

#include "generated/default/tabletennis_init.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(tt_native_vmx, 0, "TT/CPU",
                     "Native versions of the hottest VMX128 game functions: 0 = the recompiled ones (default), 1 = the "
                     "native ones, 2 = verify (both run, the recompiled one's results are kept and compared). Read at "
                     "start")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

// Guest memory as the native code sees it: direct, or (verify) a private overlay of the 16-byte blocks it writes.
struct DirectMemory {
  uint8_t* base;
  simde__m128 Load(u32 ea) const {
    return simde_mm_castsi128_ps(REX_BSWAP128(simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(ea & ~0xFu))));
  }
  void Store(u32 ea, simde__m128 v) {
    simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(ea & ~0xFu), REX_BSWAP128(simde_mm_castps_si128(v)));
  }
  void StoreWord(u32 ea, u32 value) { REX_STORE_U32(ea, value); }
};

struct OverlayMemory {
  uint8_t* base;
  struct Block {
    alignas(16) uint8_t bytes[16];
  };
  std::unordered_map<u32, Block> blocks;   // aligned address -> the bytes as guest memory would hold them
  std::vector<u32> order;                  // first-write order, for the comparison
  std::unordered_map<u32, u32> words;      // the stfs stores
  simde__m128 Load(u32 ea) const {
    const u32 a = ea & ~0xFu;
    auto it = blocks.find(a);
    const simde__m128i raw = it != blocks.end() ? simde_mm_load_si128((const simde__m128i*)it->second.bytes)
                                                : simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(a));
    return simde_mm_castsi128_ps(REX_BSWAP128(raw));
  }
  void Store(u32 ea, simde__m128 v) {
    const u32 a = ea & ~0xFu;
    auto [it, fresh] = blocks.try_emplace(a);
    if (fresh) order.push_back(a);
    simde_mm_store_si128((simde__m128i*)it->second.bytes, REX_BSWAP128(simde_mm_castps_si128(v)));
  }
  // A word store into the block that holds it (so a later vector load of that block sees it, as in the guest).
  void StoreWord(u32 ea, u32 value) {
    const u32 a = ea & ~0xFu;
    auto [it, fresh] = blocks.try_emplace(a);
    if (fresh) {
      order.push_back(a);
      std::memcpy(it->second.bytes, REX_RAW_ADDR(a), 16);
    }
    const u32 be = __builtin_bswap32(value);
    std::memcpy(it->second.bytes + (ea & 0xFu), &be, 4);
    words[ea] = value;
  }
  // The scalar loads of the indices see the guest's own memory: the function never writes its records.
};

// The whole guest function on registers copied out of ctx. Returns true when the loop ran (the flush mode is then
// left on, as the guest leaves it).
template <typename Memory>
void ConstraintPass(PPCContext& ctx, uint8_t* base, Memory& mem) {
  const u32 r1 = ctx.r1.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32;
  const int32_t count = ctx.r3.s32;
  // stfs f1 at -352, -348, -344 (flush mode off here, as the generated code proves).
  REX_FLUSH_KNOWN_OFF();
  PPCRegister temp{};
  temp.f32 = float(ctx.f1.f64);
  mem.StoreWord(r1 - 352, temp.u32);
  mem.StoreWord(r1 - 348, temp.u32);
  mem.StoreWord(r1 - 344, temp.u32);
  if (count <= 0) return;
  u32 groups = (u32(count) - 1u) >> 3;  // addi r10,r3,-1; rlwinm r10,r10,29,3,31
  groups += 1;
  // The stfs words are visible to the vector load of V13 (an overlay serves them in verify mode).
  const simde__m128 v13 = mem.Load(r1 - 352);
  const simde__m128 c12 = mem.Load(0x82606750u);  // lis r9,-32160; addi r9,r9,26448
  const simde__m128 c0 = mem.Load(0x825CB7C0u);   // lis r8,-32163; addi r8,r8,-18496
  const simde__m128 one = simde_mm_set1_ps(1);
  u32 rec = r5;
  for (u32 g = 0; g < groups; ++g, rec += 128) {
    // All loads of the group first, as the guest does.
    u32 ea_a[8], ea_b[8];
    simde__m128 recv[8], pa[8], pb[8];
    for (int k = 0; k < 8; ++k) {
      const u32 r = rec + 16 * k;
      ea_a[k] = (u32(REX_LOAD_U16(r + 0)) << 4) + r4;
      ea_b[k] = (u32(REX_LOAD_U16(r + 2)) << 4) + r4;
      recv[k] = mem.Load(r);
      pa[k] = mem.Load(ea_a[k]);
      pb[k] = mem.Load(ea_b[k]);
    }
    // The generated code spills r23 (the first record's a index * 16, before r4 is added) to the guest stack.
    mem.StoreWord(r1 - 368, u32(REX_LOAD_U16(rec)) << 4);
    ctx.fpscr.enableFlushMode();  // as the generated code, before the group's vector arithmetic
    simde__m128 d[8], sel[8], bv[8], e[8], s[8], w2x[8];
    for (int k = 0; k < 8; ++k) {
      const simde__m128 w1 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(recv[k]), 0xAA));
      const simde__m128 w2 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(recv[k]), 0x55));
      const simde__m128 w3 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(recv[k]), 0x00));
      d[k] = simde_mm_sub_ps(pa[k], pb[k]);
      const simde__m128 dd = simde_mm_dp_ps(d[k], d[k], 0xEF);
      const simde__m128 mask = simde_mm_cmpgt_ps(w1, dd);
      sel[k] = simde_mm_castsi128_ps(REX_VSEL(simde_mm_castps_si128(mask), simde_mm_castps_si128(c0),
                                              simde_mm_castps_si128(w3)));
      bv[k] = simde_mm_sub_ps(c12, simde_mm_mul_ps(simde_mm_mul_ps(w2, v13), sel[k]));
      e[k] = simde_mm_mul_ps(simde_mm_mul_ps(simde_mm_sub_ps(c0, w2), v13), sel[k]);
      s[k] = simde_mm_add_ps(w1, dd);
      w2x[k] = simde_mm_add_ps(w1, w1);
    }
    simde__m128 npa[8], npb[8];
    for (int q = 0; q < 8; q += 4) {
      // Lane j of the packed vectors is constraint q + j (all four lanes of s[] and w2x[] are equal).
      const simde__m128 sp = simde_mm_movelh_ps(simde_mm_unpacklo_ps(s[q], s[q + 1]),
                                                simde_mm_unpacklo_ps(s[q + 2], s[q + 3]));
      const simde__m128 wp = simde_mm_movelh_ps(simde_mm_unpacklo_ps(w2x[q], w2x[q + 1]),
                                                simde_mm_unpacklo_ps(w2x[q + 2], w2x[q + 3]));
      const simde__m128 fp = simde_mm_mul_ps(simde_mm_div_ps(one, sp), wp);
      const simde__m128 f[4] = {simde_mm_shuffle_ps(fp, fp, 0x00), simde_mm_shuffle_ps(fp, fp, 0x55),
                                simde_mm_shuffle_ps(fp, fp, 0xAA), simde_mm_shuffle_ps(fp, fp, 0xFF)};
      for (int j = 0; j < 4; ++j) {
        const int k = q + j;
        const simde__m128 gv = simde_mm_sub_ps(c0, f[j]);
        npa[k] = simde_mm_add_ps(simde_mm_mul_ps(d[k], simde_mm_mul_ps(gv, bv[k])), pa[k]);
        npb[k] = simde_mm_add_ps(simde_mm_mul_ps(d[k], simde_mm_mul_ps(gv, e[k])), pb[k]);
      }
    }
    for (int k = 0; k < 8; ++k) {  // the guest's store order
      mem.Store(ea_a[k], npa[k]);
      mem.Store(ea_b[k], npb[k]);
    }
  }
}

std::atomic<uint64_t> g_calls{0}, g_mismatch_calls{0}, g_logged{0};
std::atomic<int64_t> g_next_report_ns{0};

void MaybeReport() {
  const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  int64_t next = g_next_report_ns.load(std::memory_order_relaxed);
  if (now < next) return;
  if (!g_next_report_ns.compare_exchange_strong(next, now + 10'000'000'000LL)) return;
  if (next == 0) return;  // the first call only starts the clock
  REXLOG_INFO("[native vmx] sub_82340900 ({}): {} calls, {} with a difference",
              REXCVAR_GET(tt_native_vmx) == 2 ? "verify" : "native", g_calls.load(), g_mismatch_calls.load());
}

void LogMismatch(PPCContext& ctx, const char* what, u32 address, const uint8_t* native, const uint8_t* guest,
                 size_t size) {
  if (g_logged.fetch_add(1, std::memory_order_relaxed) >= 16) return;
  char n[40] = {}, o[40] = {};
  for (size_t i = 0; i < size && i < 16; ++i) {
    std::snprintf(n + 2 * i, 3, "%02X", native[i]);
    std::snprintf(o + 2 * i, 3, "%02X", guest[i]);
  }
  REXLOG_ERROR("[native vmx] DIFFERENCE sub_82340900 {} at {:08X}: native {} recompiled {} (r3 {} r4 {:08X} r5 {:08X} "
               "f1 {} r1 {:08X})",
               what, address, n, o, ctx.r3.s32, ctx.r4.u32, ctx.r5.u32, ctx.f1.f64, ctx.r1.u32);
}

}  // namespace

REX_HOOK_RAW(sub_82340900) {
  static const int32_t mode = REXCVAR_GET(tt_native_vmx);
  if (mode == 0) {
    __imp__sub_82340900(ctx, base);
    return;
  }
  g_calls.fetch_add(1, std::memory_order_relaxed);
  if (mode == 1) {
    DirectMemory mem{base};
    ConstraintPass(ctx, base, mem);
    MaybeReport();
    return;
  }
  // Verify: the native pass on copies, then the guest's own for real, then compare.
  PPCContext saved = ctx;
  const uint32_t fpscr = ctx.fpscr.csr;
  OverlayMemory mem{base};
  ConstraintPass(saved, base, mem);
  ctx.fpscr.restoreGuestBits(fpscr);
  __imp__sub_82340900(ctx, base);
  bool same = true;
  for (u32 a : mem.order) {
    const uint8_t* native = mem.blocks[a].bytes;
    const uint8_t* guest = (const uint8_t*)REX_RAW_ADDR(a);
    if (std::memcmp(native, guest, 16) != 0) {
      same = false;
      LogMismatch(ctx, "particle", a, native, guest, 16);
    }
  }
  for (auto& [ea, value] : mem.words) {
    const u32 guest = REX_LOAD_U32(ea);
    if (guest != value) {
      same = false;
      uint8_t n[4], o[4];
      for (int i = 0; i < 4; ++i) n[i] = uint8_t(value >> (24 - 8 * i)), o[i] = uint8_t(guest >> (24 - 8 * i));
      LogMismatch(ctx, "stack word", ea, n, o, 4);
    }
  }
  if (!same) g_mismatch_calls.fetch_add(1, std::memory_order_relaxed);
  MaybeReport();
}
