// XAM sign-in hooks for an offline game, from Table-Tennis-Rockstar-PC (src/main.cpp, MIT, davidptrssvea).
//
// tools/tt_post_codegen.py redirects the generated code's calls of these three XAM imports to the functions below
// (#defines at the end of generated/default/tabletennis_pch.h). Their online (LAN / system link) branches are left
// out: tt-nx has no network play.

#include "generated/default/tabletennis_init.h"

#include <rex/logging.h>

// Player 1 is signed in locally (offline profile, saves and tournaments); nobody is signed in to Xbox Live.
extern "C" void Tabletennis_XamUserGetSigninState_Hook(PPCContext& ctx, uint8_t* base) {
  (void)base;
  const uint32_t user_index = ctx.r3.u32;
  ctx.r3.u64 = user_index == 0 ? 1 /* eXUserSigninState_SignedInLocally */ : 0 /* NotSignedIn */;
}
extern "C" void __imp__Tabletennis_XamUserGetSigninState_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamUserGetSigninState_Hook(ctx, base);
}

// No Xbox Live multiplayer privilege: the game greys out its Xbox Live entry.
extern "C" void Tabletennis_XamUserCheckPrivilege_Hook(PPCContext& ctx, uint8_t* base) {
  const uint32_t result_ptr = ctx.r5.u32;
  if (result_ptr != 0) {
    REX_STORE_U32(result_ptr, 0);
  }
  ctx.r3.u64 = 0;
  (void)base;
}
extern "C" void __imp__Tabletennis_XamUserCheckPrivilege_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamUserCheckPrivilege_Hook(ctx, base);
}

// The sign-in screen would wait forever: report it as cancelled.
extern "C" void Tabletennis_XamShowSigninUI_Hook(PPCContext& ctx, uint8_t* base) {
  (void)base;
  REXLOG_INFO("tt-nx: XamShowSigninUI blocked (no Xbox Live)");
  ctx.r3.u64 = 1223;  // ERROR_CANCELLED
}
extern "C" void __imp__Tabletennis_XamShowSigninUI_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamShowSigninUI_Hook(ctx, base);
}
