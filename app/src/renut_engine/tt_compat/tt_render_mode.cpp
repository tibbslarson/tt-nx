// tt-nx: the render resolution per console mode (tt_render_mode.h). From sa2-nx's src/me/sa2_render_mode.cpp.
#include "tt_render_mode.h"

#include <rex/cvar.h>
#include <rex/platform.h>

#if REX_PLATFORM_SWITCH
#include <switch.h>
#include <rex/ui/switch_saltynx.h>
#endif

REXCVAR_DEFINE_INT32(tt_render_height_handheld, 720, "TT",
                     "Renut's renderer: render height in handheld mode (on the PC unless tt_render_docked): 720 = the "
                     "game's own 1280x720. 480, 720, 1080, 1440 or 2160; the width follows at 16:9")
    .range(180, 4320)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// tt-nx (2026-12-03): 720 on the Switch by default (its built-in shader package draws at 1280x720 only; the owner's
// best settings); the PC keeps 1080.
#if REX_PLATFORM_SWITCH
constexpr int32_t kDockedHeightDefault = 720;
#else
constexpr int32_t kDockedHeightDefault = 1080;
#endif
REXCVAR_DEFINE_INT32(tt_render_height_docked, kDockedHeightDefault, "TT",
                     "Renut's renderer: render height in docked mode (the TV): 1080 = 1920x1080. Switching between "
                     "docked and handheld changes it at the next frame")
    .range(180, 4320)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tt_render_docked, false, "TT",
                    "PC only: render as if docked (tt_render_height_docked). The Switch always follows the console");

namespace tt::render {

bool Docked() {
#if REX_PLATFORM_SWITCH
  return rex::ui::switch_saltynx::BaseMode(appletGetOperationMode() == AppletOperationMode_Console);
#else
  return REXCVAR_GET(tt_render_docked);
#endif
}

int32_t RenderHeightOf(bool docked) {
  return docked ? REXCVAR_GET(tt_render_height_docked) : REXCVAR_GET(tt_render_height_handheld);
}

}  // namespace tt::render
