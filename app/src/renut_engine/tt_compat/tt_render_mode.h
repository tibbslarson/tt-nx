// tt-nx: the render resolution per console mode, for Renut's renderer (render/surfaces.cpp, tt_renut_dock_resolution).
// From sa2-nx's src/me/sa2_render_mode.h (1.0.3.1), cut down to what Renut asks: the mode, and the height set for it.
#pragma once

#include <cstdint>

namespace tt::render {

// The console's mode on the Switch (libnx's cached operation mode, Reverse-NX obeyed); on the PC tt_render_docked.
bool Docked();

// The render height set for a mode (tt_render_height_docked / tt_render_height_handheld).
int32_t RenderHeightOf(bool docked);

}  // namespace tt::render
