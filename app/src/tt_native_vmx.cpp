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

// tt-nx (2026-11-30): on by default on the Switch (each verified on the console: sub_82340900 110,766 checks, sub_82340DB8
// 4,773, sub_82337D28 94,277, all with 0 differences); the PC default stays 0 (recompiled).
#if REX_PLATFORM_SWITCH
constexpr int32_t kNativeDefault = 1;
#else
constexpr int32_t kNativeDefault = 0;
#endif
REXCVAR_DEFINE_INT32(tt_native_vmx, kNativeDefault, "TT/CPU",
                     "Native versions of the hottest VMX128 game functions: 0 = the recompiled ones (the PC's default), 1 = "
                     "the native ones (the Switch's default), 2 = verify (both run, the recompiled one's results are kept and compared). Read at "
                     "start")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tt_native_vmx_verify_every, 16, "TT/CPU",
                     "Verify mode of the native functions: check every Nth call of each (the native version and the "
                     "recompiled one both run and are compared); the other calls run the native version alone. 1 = "
                     "check every call (slow: the game runs at a few fps). Read at start")
    .range(1, 1 << 20)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tt_native_vmx_82340db8, kNativeDefault, "TT/CPU",
                     "Native sub_82340DB8 (the cloth constraints with square roots): 0 = the recompiled one (the PC's "
                     "default), 1 = native (the Switch's default), 2 = verify. Read at start")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tt_native_vmx_82339240, 0, "TT/CPU",
                     "Localized sub_82339240 (cloth points walking a triangle mesh, with sub_82337008 copied in; made "
                     "mechanically by tools/tt_localize_vmx.py from the generated code: the same operations, registers "
                     "in locals): 0 = the recompiled one (default), 1 = localized, 2 = verify. Read at start")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(tt_native_vmx_82337d28, kNativeDefault, "TT/CPU",
                     "Native sub_82337D28 (the points within a radius of a centre, by an index list): 0 = the "
                     "recompiled one (the PC's default), 1 = native (the Switch's default), 2 = verify. Read at start")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

// Guest memory as the native code sees it: direct, or (verify) a private overlay of the 16-byte blocks it writes.
// The store cards (tools/store_cards.py, when the generated pch has them): a store marks its page, as the
// recompiled code's own stores do, so Renut's cached vertex and index copies of these pages are hashed again.
// tt-nx (2026-11-29): whether the generated code marks the store cards (tools/tt_post_codegen.py runs banjo-nx's
// tools/store_cards.py last, which puts its card-marking store forms into the pch), read by Renut's renderer
// (banjo_renut_store_cards). Without them, or with REX_STORE_CARDS_OFF, Renut hashes its copies after every kick.
#if defined(REX_STORE_D_U32_C) && !defined(REX_STORE_CARDS_OFF)
extern "C" const bool g_banjo_store_cards = true;
#else
extern "C" const bool g_banjo_store_cards = false;
#endif
#ifndef REX_CARD
#define REX_CARD(ea) ((void)0)
#endif
struct DirectMemory {
  uint8_t* base;
  simde__m128 Load(u32 ea) const {
    return simde_mm_castsi128_ps(REX_BSWAP128(simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(ea & ~0xFu))));
  }
  void Store(u32 ea, simde__m128 v) {
    simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(ea & ~0xFu), REX_BSWAP128(simde_mm_castps_si128(v)));
    REX_CARD(ea);
  }
  void StoreWord(u32 ea, u32 value) {
    REX_STORE_U32(ea, value);
    REX_CARD(ea);
  }
  void StoreHalf(u32 ea, uint16_t value) {
    REX_STORE_U16(ea, value);
    REX_CARD(ea);
  }
  // The localized copies (tools/tt_localize_vmx.py): the generated macros' own forms; the copy writes its registers
  // back to ctx at its return.
  static constexpr bool kWritesBack = true;
  u32 Load16(u32 ea) const { return REX_LOAD_U16(ea); }
  u32 Load32(u32 ea) const { return REX_LOAD_U32(ea); }
  void Store16(u32 ea, u32 value) { REX_STORE_U16(ea, uint16_t(value)); }
  void Store32(u32 ea, u32 value) { REX_STORE_U32(ea, value); }
  simde__m128i LoadRaw(u32 ea) const { return simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(ea)); }
  void StoreRaw(u32 ea, simde__m128i raw) { simde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(ea), raw); }
  void Card(u32 ea) { REX_CARD(ea); }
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
  void StoreHalf(u32 ea, uint16_t value) {
    const u32 a = ea & ~0xFu;
    auto [it, fresh] = blocks.try_emplace(a);
    if (fresh) {
      order.push_back(a);
      std::memcpy(it->second.bytes, REX_RAW_ADDR(a), 16);
    }
    const uint16_t be = __builtin_bswap16(value);
    std::memcpy(it->second.bytes + (ea & 0xFu), &be, 2);
  }
  // The scalar loads of the indices see the guest's own memory: the function never writes its records.

  // The localized copies' interface: every load sees the private writes (byte by byte, so a word that straddles two
  // blocks is right too), every store goes into the private blocks. The copy leaves ctx alone (the original runs next
  // on the same registers).
  static constexpr bool kWritesBack = false;
  uint8_t ReadByte(u32 ea) const {
    auto it = blocks.find(ea & ~0xFu);
    return it != blocks.end() ? it->second.bytes[ea & 0xFu] : *(const uint8_t*)REX_RAW_ADDR(ea);
  }
  void WriteByte(u32 ea, uint8_t value) {
    const u32 a = ea & ~0xFu;
    auto [it, fresh] = blocks.try_emplace(a);
    if (fresh) {
      order.push_back(a);
      std::memcpy(it->second.bytes, REX_RAW_ADDR(a), 16);
    }
    it->second.bytes[ea & 0xFu] = value;
  }
  u32 Load16(u32 ea) const { return (u32(ReadByte(ea)) << 8) | ReadByte(ea + 1); }
  u32 Load32(u32 ea) const {
    return (u32(ReadByte(ea)) << 24) | (u32(ReadByte(ea + 1)) << 16) | (u32(ReadByte(ea + 2)) << 8) |
           ReadByte(ea + 3);
  }
  void Store16(u32 ea, u32 value) {
    WriteByte(ea, uint8_t(value >> 8));
    WriteByte(ea + 1, uint8_t(value));
  }
  void Store32(u32 ea, u32 value) {
    for (int i = 0; i < 4; ++i) WriteByte(ea + i, uint8_t(value >> (24 - 8 * i)));
  }
  simde__m128i LoadRaw(u32 ea) const {  // ea is 16-byte aligned (the generated code masks it)
    auto it = blocks.find(ea & ~0xFu);
    return it != blocks.end() ? simde_mm_load_si128((const simde__m128i*)it->second.bytes)
                              : simde_mm_load_si128((simde__m128i*)REX_RAW_ADDR(ea & ~0xFu));
  }
  void StoreRaw(u32 ea, simde__m128i raw) {
    const u32 a = ea & ~0xFu;
    auto [it, fresh] = blocks.try_emplace(a);
    if (fresh) order.push_back(a);
    simde_mm_store_si128((simde__m128i*)it->second.bytes, raw);
  }
  void Card(u32) {}  // the original marks the cards when it runs for real
};

// tt-nx (2026-11-29): the localized copies (tools/tt_localize_vmx.py writes them after every other post-codegen step;
// generated code, never committed). Without the file the switches below run the recompiled functions.
#if __has_include("generated/default/tt_localized_vmx.inc")
#include "generated/default/tt_localized_vmx.inc"
#define TT_HAVE_LOCALIZED_82339240 1
#endif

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
    simde__m128 d[8], bv[8], e[8];
    simde__m128 npa[8], npb[8];
    for (int q = 0; q < 8; q += 4) {
      // tt-nx (2026-11-30): four constraints' D at once. D is the generated code's simde_mm_dp_ps(d, d, 0xEF): the
      // products of host lanes 1-3, (+0 + p1) + (p2 + p3) (vaddvq's and dpps's pairs; sdk/tests/cloth_pack_test.cpp).
      // W1 and D are the same in all four lanes of a constraint, so W1 > D, W1 + D and W1 + W1 are computed once per
      // constraint, packed: lane j is constraint q + j.
      for (int j = 0; j < 4; ++j) d[q + j] = simde_mm_sub_ps(pa[q + j], pb[q + j]);
      const simde__m128 t0 = simde_mm_unpacklo_ps(d[q], d[q + 1]), t1 = simde_mm_unpacklo_ps(d[q + 2], d[q + 3]);
      const simde__m128 t2 = simde_mm_unpackhi_ps(d[q], d[q + 1]), t3 = simde_mm_unpackhi_ps(d[q + 2], d[q + 3]);
      const simde__m128 l1 = simde_mm_movehl_ps(t1, t0), l2 = simde_mm_movelh_ps(t2, t3);
      const simde__m128 l3 = simde_mm_movehl_ps(t3, t2);
      const simde__m128 ddp = simde_mm_add_ps(simde_mm_add_ps(simde_mm_setzero_ps(), simde_mm_mul_ps(l1, l1)),
                                              simde_mm_add_ps(simde_mm_mul_ps(l2, l2), simde_mm_mul_ps(l3, l3)));
      // W1 is lane 2 of each record.
      const simde__m128 w1p = simde_mm_movelh_ps(simde_mm_unpackhi_ps(recv[q], recv[q + 1]),
                                                 simde_mm_unpackhi_ps(recv[q + 2], recv[q + 3]));
      const simde__m128 maskp = simde_mm_cmpgt_ps(w1p, ddp);
      const simde__m128 sp = simde_mm_add_ps(w1p, ddp);
      const simde__m128 wp = simde_mm_add_ps(w1p, w1p);
      const simde__m128i mp = simde_mm_castps_si128(maskp);
      const simde__m128i masks[4] = {simde_mm_shuffle_epi32(mp, 0x00), simde_mm_shuffle_epi32(mp, 0x55),
                                     simde_mm_shuffle_epi32(mp, 0xAA), simde_mm_shuffle_epi32(mp, 0xFF)};
      for (int j = 0; j < 4; ++j) {
        const int k = q + j;
        const simde__m128 w2 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(recv[k]), 0x55));
        const simde__m128 w3 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(recv[k]), 0x00));
        const simde__m128 sel = simde_mm_castsi128_ps(REX_VSEL(masks[j], simde_mm_castps_si128(c0),
                                                               simde_mm_castps_si128(w3)));
        bv[k] = simde_mm_sub_ps(c12, simde_mm_mul_ps(simde_mm_mul_ps(w2, v13), sel));
        e[k] = simde_mm_mul_ps(simde_mm_mul_ps(simde_mm_sub_ps(c0, w2), v13), sel);
      }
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

// sub_82340DB8: the distance constraints with true lengths (the other cloth pass of the same callers). Arguments:
// r3 = count (signed), r4 = particles, r5 = a second particle array (Q, the previous positions), r6 = the 16-byte
// records (u16 a, u16 b, W1 W2 W3), r9 = a vector argument (the selected value when W1 <= D), f1 = a factor.
// Per constraint and lane (symbolic run: all eight unrolled constraints the same, except that constraint 0 multiplies
// (K1 * Y) * NR where the others multiply NR * (K1 * Y)):
//   d = Pa - Pb, D = dot3(d, d), rs = 1 / sqrt(D), dn = d * rs, L = 1 / rs
//   rw = 1 / sqrt(W1), Y = (rw == KE) ? KC : rw, NR = -((W1 * (Y * Y)) - K0), Yr = NR * (K1 * Y) + Y
//   T = L - W1 * Yr, sel = (W1 > D) ? W3 : V9
//   Pa' = dn * (T * ((KC - W2) * sel)) + Pa, Pb' = dn * (T * ((K0 - W2) * sel)) + Pb
//   e = (Qa - Pa) - (Qb - Pb), g = dot3(e, dn) * F1
//   Qa' = dn * (g * (KC - W2)) + Qa, Qb' = dn * (g * (K0 - W2)) + Qb
// (vrsqrtefp and vrefp are exact in the generated code: 1 / sqrt(x) and 1 / x.) D, rs, L and rw are the same in all
// four lanes, so four constraints share each division and square root. The guest's frame (stwu r1,-944) holds the
// back chain, f1, the group count and the particle addresses of the last group; they are written as the guest does.
template <typename Memory>
void SqrtConstraintPass(PPCContext& ctx, uint8_t* base, Memory& mem) {
  const u32 sp0 = ctx.r1.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32, r9 = ctx.r9.u32;
  const int32_t count = ctx.r3.s32;
  const u32 sp = sp0 - 944;
  mem.StoreWord(sp, sp0);  // stwu r1,-944(r1): the back chain
  REX_FLUSH_KNOWN_OFF();
  PPCRegister temp{};
  temp.f32 = float(ctx.f1.f64);
  mem.StoreWord(sp + 80, temp.u32);  // stfs f1,80(r1)
  const simde__m128 f1v = mem.Load(sp + 80);
  const simde__m128 F1 = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(f1v), 0xFF));
  if (count <= 0) return;
  const u32 groups = ((u32(count) - 1u) >> 3) + 1;
  mem.StoreWord(sp + 76, groups);
  const simde__m128 v9arg = mem.Load(r9);
  const simde__m128 kc = mem.Load(0x82606750u);  // v13
  const simde__m128 k1 = mem.Load(0x825CB7D0u);  // v11
  const simde__m128 k0 = mem.Load(0x825CB7C0u);  // v0
  const simde__m128 ke = mem.Load(0x82619BF0u);  // v12
  const simde__m128 one = simde_mm_set1_ps(1);
  const simde__m128 sign = simde_mm_castsi128_ps(simde_mm_set1_epi32(int(0x80000000)));
  // The frame slots of the particle addresses (the guest keeps b6 and b7 in registers, and b7's raw index at +16).
  static constexpr int kSlotA[8] = {20, 28, 36, 44, 52, 60, 68, 72};
  static constexpr int kSlotB[6] = {24, 32, 40, 48, 56, 64};
  u32 rec = r6;
  for (u32 g = 0; g < groups; ++g, rec += 128) {
    u32 ea_a[8], ea_b[8], eq_a[8], eq_b[8];
    simde__m128 recv[8], pa[8], pb[8], qa[8], qb[8];
    for (int k = 0; k < 8; ++k) {
      const u32 r = rec + 16 * k;
      const u32 ia = u32(REX_LOAD_U16(r + 0)) << 4, ib = u32(REX_LOAD_U16(r + 2)) << 4;
      ea_a[k] = ia + r4;
      ea_b[k] = ib + r4;
      eq_a[k] = ia + r5;
      eq_b[k] = ib + r5;
    }
    mem.StoreHalf(sp + 16, REX_LOAD_U16(rec + 114));
    for (int k = 0; k < 8; ++k) mem.StoreWord(sp + kSlotA[k], ea_a[k]);
    for (int k = 0; k < 6; ++k) mem.StoreWord(sp + kSlotB[k], ea_b[k]);
    for (int k = 0; k < 8; ++k) {
      recv[k] = mem.Load(rec + 16 * k);
      pa[k] = mem.Load(ea_a[k]);
      pb[k] = mem.Load(ea_b[k]);
      qa[k] = mem.Load(eq_a[k]);
      qb[k] = mem.Load(eq_b[k]);
    }
    ctx.fpscr.enableFlushMode();  // as the generated code, before the group's vector arithmetic
    simde__m128 w1[8], w2[8], w3[8], d[8], dd[8];
    for (int k = 0; k < 8; ++k) {
      const simde__m128i rv = simde_mm_castps_si128(recv[k]);
      w1[k] = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(rv, 0xAA));
      w2[k] = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(rv, 0x55));
      w3[k] = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(rv, 0x00));
      d[k] = simde_mm_sub_ps(pa[k], pb[k]);
      dd[k] = simde_mm_dp_ps(d[k], d[k], 0xEF);
    }
    simde__m128 npa[8], npb[8], nqa[8], nqb[8];
    for (int q = 0; q < 8; q += 4) {
      auto pack = [&](const simde__m128* x) {
        return simde_mm_movelh_ps(simde_mm_unpacklo_ps(x[q], x[q + 1]), simde_mm_unpacklo_ps(x[q + 2], x[q + 3]));
      };
      const simde__m128 rsp = simde_mm_div_ps(one, simde_mm_sqrt_ps(pack(dd)));  // vrsqrtefp of D
      const simde__m128 lp = simde_mm_div_ps(one, rsp);                          // vrefp of rs
      const simde__m128 rwp = simde_mm_div_ps(one, simde_mm_sqrt_ps(pack(w1)));  // vrsqrtefp of W1
      const simde__m128 rs4[4] = {simde_mm_shuffle_ps(rsp, rsp, 0x00), simde_mm_shuffle_ps(rsp, rsp, 0x55),
                                  simde_mm_shuffle_ps(rsp, rsp, 0xAA), simde_mm_shuffle_ps(rsp, rsp, 0xFF)};
      const simde__m128 l4[4] = {simde_mm_shuffle_ps(lp, lp, 0x00), simde_mm_shuffle_ps(lp, lp, 0x55),
                                 simde_mm_shuffle_ps(lp, lp, 0xAA), simde_mm_shuffle_ps(lp, lp, 0xFF)};
      const simde__m128 rw4[4] = {simde_mm_shuffle_ps(rwp, rwp, 0x00), simde_mm_shuffle_ps(rwp, rwp, 0x55),
                                  simde_mm_shuffle_ps(rwp, rwp, 0xAA), simde_mm_shuffle_ps(rwp, rwp, 0xFF)};
      for (int j = 0; j < 4; ++j) {
        const int k = q + j;
        const simde__m128 dn = simde_mm_mul_ps(d[k], rs4[j]);
        const simde__m128 y = simde_mm_castsi128_ps(REX_VSEL(simde_mm_castps_si128(simde_mm_cmpeq_ps(rw4[j], ke)),
                                                             simde_mm_castps_si128(rw4[j]), simde_mm_castps_si128(kc)));
        const simde__m128 nr =
            simde_mm_xor_ps(simde_mm_sub_ps(simde_mm_mul_ps(w1[k], simde_mm_mul_ps(y, y)), k0), sign);
        const simde__m128 k1y = simde_mm_mul_ps(k1, y);
        const simde__m128 yr = simde_mm_add_ps(k == 0 ? simde_mm_mul_ps(k1y, nr) : simde_mm_mul_ps(nr, k1y), y);
        const simde__m128 t = simde_mm_sub_ps(l4[j], simde_mm_mul_ps(w1[k], yr));
        const simde__m128 sel =
            simde_mm_castsi128_ps(REX_VSEL(simde_mm_castps_si128(simde_mm_cmpgt_ps(w1[k], dd[k])),
                                           simde_mm_castps_si128(v9arg), simde_mm_castps_si128(w3[k])));
        const simde__m128 ca = simde_mm_sub_ps(kc, w2[k]), cb = simde_mm_sub_ps(k0, w2[k]);
        npa[k] = simde_mm_add_ps(simde_mm_mul_ps(dn, simde_mm_mul_ps(t, simde_mm_mul_ps(ca, sel))), pa[k]);
        npb[k] = simde_mm_add_ps(simde_mm_mul_ps(dn, simde_mm_mul_ps(t, simde_mm_mul_ps(cb, sel))), pb[k]);
        const simde__m128 e = simde_mm_sub_ps(simde_mm_sub_ps(qa[k], pa[k]), simde_mm_sub_ps(qb[k], pb[k]));
        const simde__m128 gq = simde_mm_mul_ps(simde_mm_dp_ps(e, dn, 0xEF), F1);
        nqa[k] = simde_mm_add_ps(simde_mm_mul_ps(dn, simde_mm_mul_ps(gq, ca)), qa[k]);
        nqb[k] = simde_mm_add_ps(simde_mm_mul_ps(dn, simde_mm_mul_ps(gq, cb)), qb[k]);
      }
    }
    for (int k = 0; k < 8; ++k) {
      mem.Store(ea_a[k], npa[k]);
      mem.Store(ea_b[k], npb[k]);
    }
    mem.StoreWord(sp + 76, groups - 1 - g);  // the guest's count decrement
    for (int k = 0; k < 8; ++k) {
      mem.Store(eq_a[k], nqa[k]);
      mem.Store(eq_b[k], nqb[k]);
    }
  }
}

// sub_82337D28: which points of a list lie within a radius of a centre. r3 = the number of entries (signed), r4 = the
// points (16-byte vectors), r5 = the list (u32 point indices), r6 = the output list, v1 = the squared radius (compared
// per lane), v2 = the centre. The guest takes the list 32 entries at a time (the count rounded up to a multiple of 32:
// it reads the list past the count, as here) and compacts without branches: for each entry, in order,
//   d = P[i] - v2, D = dot3(d, d), out[c] = i, c += (v1 > D in all four lanes)
// and returns c in r3. The comparison's "all four" is cr6.lt of vcmpgtfp. (setFromMask, the generated code's own
// form). Vector arithmetic in flush mode, enabled as the generated code does when the loop runs. The recompiled code
// keeps the non-volatile registers in locals (no save to the guest stack), so the output words are all it writes. The
// callers pass an output on their stack and a list elsewhere; a list that overlaps the output (where the guest's
// interleaving of loads and stores would matter) runs the recompiled function instead.
template <typename Memory>
void WithinRadius(PPCContext& ctx, uint8_t* base, Memory& mem) {
  const int32_t count = ctx.r3.s32;
  const u32 r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;
  u32 c = 0;
  if (count > 0) {
    ctx.fpscr.enableFlushMode();
    const simde__m128 radius = simde_mm_load_ps(ctx.v1.f32), centre = simde_mm_load_ps(ctx.v2.f32);
    // tt-nx (2026-11-30): four entries at once. The dot product is the generated code's simde_mm_dp_ps(d, d, 0xEF):
    // the products of host lanes 1-3 (the guest's x, y, z after the byte swap; mask 0xE0), on AArch64 vmulq then
    // vaddvq of (+0, p1, p2, p3), the pairwise (+0 + p1) + (p2 + p3) (x86's dpps adds in the same pairs). Here for four
    // points in four lanes, in the same order and the same flush mode (sdk/tests/radius_test4_test.cpp: 4 million
    // groups, 0 mismatches). "v1 > D in all four lanes" is D < min(v1) (a NaN in v1 makes every comparison false, so no
    // entry passes then). The stores and the count go entry by entry, as the guest's.
    const simde__m128 zero = simde_mm_setzero_ps();
    alignas(16) float rl[4];
    simde_mm_store_ps(rl, radius);
    bool radius_nan = false;
    float rmin = rl[0];
    for (int l = 0; l < 4; ++l) {
      radius_nan |= rl[l] != rl[l];
      rmin = rl[l] < rmin ? rl[l] : rmin;
    }
    const simde__m128 rsplat = simde_mm_set1_ps(rmin);
    const simde__m128 cx = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(centre), 0xFF));
    const simde__m128 cy = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(centre), 0xAA));
    const simde__m128 cz = simde_mm_castsi128_ps(simde_mm_shuffle_epi32(simde_mm_castps_si128(centre), 0x55));
    int32_t k = 0;
    do {
      for (int j = 0; j < 32; j += 4) {
        u32 index[4];
        simde__m128 pt[4];
        for (int i = 0; i < 4; ++i) {
          index[i] = REX_LOAD_U32(r5 + u32(k + j + i) * 4u);
          pt[i] = mem.Load(r4 + (index[i] << 4));
        }
        // Points to lanes: x0 x1 x2 x3, y0 ..., z0 ... (bit moves only).
        const simde__m128 t0 = simde_mm_unpacklo_ps(pt[0], pt[1]), t1 = simde_mm_unpacklo_ps(pt[2], pt[3]);
        const simde__m128 t2 = simde_mm_unpackhi_ps(pt[0], pt[1]), t3 = simde_mm_unpackhi_ps(pt[2], pt[3]);
        const simde__m128 dx = simde_mm_sub_ps(simde_mm_movehl_ps(t3, t2), cx);
        const simde__m128 dy = simde_mm_sub_ps(simde_mm_movelh_ps(t2, t3), cy);
        const simde__m128 dz = simde_mm_sub_ps(simde_mm_movehl_ps(t1, t0), cz);
        const simde__m128 dd = simde_mm_add_ps(simde_mm_add_ps(zero, simde_mm_mul_ps(dz, dz)),
                                               simde_mm_add_ps(simde_mm_mul_ps(dy, dy), simde_mm_mul_ps(dx, dx)));
        const int pass = radius_nan ? 0 : simde_mm_movemask_ps(simde_mm_cmpgt_ps(rsplat, dd));
        for (int i = 0; i < 4; ++i) {
          mem.StoreWord(r6 + (c << 2), index[i]);
          c += (pass >> i) & 1;
        }
      }
      k += 32;
    } while (k < count);
  }
  ctx.r3.u64 = c;
}

bool ListOverlapsOutput(const PPCContext& ctx) {
  if (ctx.r3.s32 <= 0) return false;
  const uint64_t bytes = (uint64_t(ctx.r3.u32 + 31u) & ~31ull) * 4u;
  const uint64_t list = ctx.r5.u32, out = ctx.r6.u32;
  return list < out + bytes && out < list + bytes;
}

struct Stats {
  const char* name;
  std::atomic<uint64_t> calls{0}, checked_calls{0}, mismatch_calls{0}, logged{0};
  std::atomic<int64_t> next_report_ns{0};
};
Stats g_stats_0900{"sub_82340900"}, g_stats_0db8{"sub_82340DB8"}, g_stats_7d28{"sub_82337D28"},
    g_stats_9240{"sub_82339240"};

void MaybeReport(Stats& s, int32_t mode) {
  const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  int64_t next = s.next_report_ns.load(std::memory_order_relaxed);
  if (now < next) return;
  if (!s.next_report_ns.compare_exchange_strong(next, now + 10'000'000'000LL)) return;
  if (next == 0) return;  // the first call only starts the clock
  REXLOG_INFO("[native vmx] {} ({}): {} calls, {} checked, {} with a difference", s.name,
              mode == 2 ? "verify" : "native", s.calls.load(), s.checked_calls.load(), s.mismatch_calls.load());
}

void LogMismatch(Stats& s, PPCContext& ctx, const char* what, u32 address, const uint8_t* native,
                 const uint8_t* guest, size_t size) {
  if (s.logged.fetch_add(1, std::memory_order_relaxed) >= 16) return;
  char n[40] = {}, o[40] = {};
  for (size_t i = 0; i < size && i < 16; ++i) {
    std::snprintf(n + 2 * i, 3, "%02X", native[i]);
    std::snprintf(o + 2 * i, 3, "%02X", guest[i]);
  }
  REXLOG_ERROR("[native vmx] DIFFERENCE {} {} at {:08X}: native {} recompiled {} (r3 {} r4 {:08X} r5 {:08X} r6 "
               "{:08X} f1 {} r1 {:08X})",
               s.name, what, address, n, o, ctx.r3.s32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.f1.f64, ctx.r1.u32);
}

// mode 1: the native pass; mode 2: the native pass on an overlay, then the original for real, then the comparison of
// every 16-byte block the native pass wrote (particles and the guest stack) with what the original left there, and with
// kResultR3 the r3 both return.
template <bool kResultR3 = false, typename Pass, typename Original>
void RunNative(PPCContext& ctx, uint8_t* base, int32_t mode, Stats& s, Pass pass, Original original) {
  static const uint32_t every = uint32_t(REXCVAR_GET(tt_native_vmx_verify_every));
  const uint64_t n = s.calls.fetch_add(1, std::memory_order_relaxed);
  // Mode 1, and in verify mode every call but each Nth: the native pass alone.
  if (mode == 1 || (every > 1 && n % every != 0)) {
    DirectMemory mem{base};
    pass(ctx, base, mem);
    MaybeReport(s, mode);
    return;
  }
  s.checked_calls.fetch_add(1, std::memory_order_relaxed);
  // The passes read only the context's registers and change only the flush mode and r3, which are put back before the
  // original runs (no copy of the whole context; the localized copies leave ctx alone on an overlay).
  const uint32_t fpscr = ctx.fpscr.csr;
  OverlayMemory mem{base};
  mem.blocks.reserve(64);
  mem.order.reserve(64);
  const PPCRegister r3_in = ctx.r3;
  pass(ctx, base, mem);
  const uint64_t native_r3 = ctx.r3.u64;
  ctx.r3 = r3_in;
  ctx.fpscr.restoreGuestBits(fpscr);
  original(ctx, base);
  bool same = true;
  if (kResultR3 && ctx.r3.u64 != native_r3) {
    same = false;
    if (s.logged.fetch_add(1, std::memory_order_relaxed) < 16)
      REXLOG_ERROR("[native vmx] DIFFERENCE {} r3: native {} recompiled {} (count {} r4 {:08X} r5 {:08X} r6 {:08X})",
                   s.name, native_r3, ctx.r3.u64, r3_in.s32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  }
  for (u32 a : mem.order) {
    const uint8_t* native = mem.blocks[a].bytes;
    const uint8_t* guest = (const uint8_t*)REX_RAW_ADDR(a);
    if (std::memcmp(native, guest, 16) != 0) {
      same = false;
      LogMismatch(s, ctx, "block", a, native, guest, 16);
    }
  }
  if (!same) s.mismatch_calls.fetch_add(1, std::memory_order_relaxed);
  MaybeReport(s, mode);
}

}  // namespace

REX_HOOK_RAW(sub_82340900) {
  static const int32_t mode = REXCVAR_GET(tt_native_vmx);
  if (mode == 0) {
    __imp__sub_82340900(ctx, base);
    return;
  }
  RunNative(ctx, base, mode, g_stats_0900,
            [](PPCContext& c, uint8_t* b, auto& m) { ConstraintPass(c, b, m); }, __imp__sub_82340900);
}

REX_HOOK_RAW(sub_82340DB8) {
  static const int32_t mode = REXCVAR_GET(tt_native_vmx_82340db8);
  if (mode == 0) {
    __imp__sub_82340DB8(ctx, base);
    return;
  }
  RunNative(ctx, base, mode, g_stats_0db8,
            [](PPCContext& c, uint8_t* b, auto& m) { SqrtConstraintPass(c, b, m); }, __imp__sub_82340DB8);
}

REX_HOOK_RAW(sub_82337D28) {
  static const int32_t mode = REXCVAR_GET(tt_native_vmx_82337d28);
  if (mode == 0 || ListOverlapsOutput(ctx)) {
    __imp__sub_82337D28(ctx, base);
    return;
  }
  RunNative<true>(ctx, base, mode, g_stats_7d28,
                  [](PPCContext& c, uint8_t* b, auto& m) { WithinRadius(c, b, m); }, __imp__sub_82337D28);
}

REX_HOOK_RAW(sub_82339240) {
#if defined(TT_HAVE_LOCALIZED_82339240)
  static const int32_t mode = REXCVAR_GET(tt_native_vmx_82339240);
  if (mode != 0) {
    RunNative(ctx, base, mode, g_stats_9240,
              [](PPCContext& c, uint8_t* b, auto& m) { Localized_82339240(c, b, m); }, __imp__sub_82339240);
    return;
  }
#endif
  __imp__sub_82339240(ctx, base);
}
