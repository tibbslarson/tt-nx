// Rockstar Games presents Table Tennis: the ReXGlue application (window, paths, startup settings).
//
// Structure from sa2-nx (app/src/sa2_app.h, GPL-3.0); the game settings come from Table-Tennis-Rockstar-PC
// (src/main.cpp and src/tabletennis_app.h, MIT, davidptrssvea).

#pragma once

#include <filesystem>
#include <memory>
#include <string_view>
#include <system_error>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/rex_app.h>

// Step 7: Renut's Direct3D-level renderer (src/renut_engine/gpu, from reNut by masterspike52 through banjo-nx and
// sa2-nx), chosen at boot with tt_renderer = "renut". The emulated Xenos GPU stays the default and the reference.
#if defined(TT_BUILTIN_CONFIG)
#include "tt_builtin_config.h"  // generated from app/tt_switch_defaults.toml and app/tt_switch.toml (CMake, Switch)
#endif

#if TT_RENUT_RENDERER
#include <functional>
#include <optional>

#include "renut_engine/gpu/banjo_renut_select.h"
#include "renut_engine/gpu/overlay/app_integration.h"
#endif

class TtApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<TtApp>(new TtApp(ctx, "tabletennis", PPCImageConfig));
  }

  // The Switch build's settings (sa2-nx's): compiled-in defaults, and the player's file when there is none.
  std::string_view BuiltInConfig() const override {
#if defined(TT_BUILTIN_CONFIG)
    return kTtBuiltInConfig;
#else
    return {};
#endif
  }
  std::string_view DefaultConfigFile() const override {
#if defined(TT_BUILTIN_CONFIG)
    return kTtPlayerConfig;
#else
    return {};
#endif
  }

  void OnPostInitLogging() override {
    // The runtime defaults to no GPU plugin: select ReXGlue's Xenos emulation unless the config or command line
    // chose something else.
    if (!rex::cvar::HasNonDefaultValue("gpu_plugin")) {
      rex::cvar::SetFlagByName("gpu_plugin", "xenos");
    }
    // The PC recomp runs Table Tennis with these two (its EarlyInit in src/main.cpp): the game reads near address 0,
    // and some of its fetch constants are ones the emulated GPU would otherwise refuse.
    if (!rex::cvar::HasNonDefaultValue("protect_zero")) {
      rex::cvar::SetFlagByName("protect_zero", "false");
    }
    if (!rex::cvar::HasNonDefaultValue("gpu_allow_invalid_fetch_constants")) {
      rex::cvar::SetFlagByName("gpu_allow_invalid_fetch_constants", "true");
    }
  }

#if TT_RENUT_RENDERER
  // No SDK graphics system and no GPU plugin with Renut's renderer: it has its own window swapchain and thread
  // (sa2-nx's sa2_app.h). ReXApp loads the plugin only when config.graphics is empty, so the plugin is turned off too.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (banjo::renut_gpu::Active()) {
      renut::gpu::ConfigureRuntime(config);
      REXLOG_INFO("graphics: Renut's Direct3D-level renderer (tt_renderer = renut: no PM4 ring, no EDRAM)");
    }
  }
  // Renut draws the SDK's menus through its own plume drawer, resizes its swapchain itself, and starts once the window
  // exists (here, before the game: the paths are final).
  std::unique_ptr<rex::ui::ImmediateDrawer> OnCreateImmediateDrawer() override {
    if (banjo::renut_gpu::Active()) return renut::gpu::CreateOverlayDrawer();
    return rex::ReXApp::OnCreateImmediateDrawer();
  }
  void OnWindowPixelSizeChanged(uint32_t pixel_width, uint32_t pixel_height) override {
    rex::ReXApp::OnWindowPixelSizeChanged(pixel_width, pixel_height);
    if (banjo::renut_gpu::Active()) renut::gpu::OnWindowResized();
  }
  std::optional<rex::PathConfig> OnFinalizePaths(const rex::PathConfig& defaults,
                                                 std::function<void(rex::PathConfig)> resume) override {
    if (banjo::renut_gpu::Active()) renut::gpu::StartRenderer(app_context(), [this] { return imgui_drawer(); });
    return rex::ReXApp::OnFinalizePaths(defaults, std::move(resume));
  }
  void OnShutdown() override {
    if (banjo::renut_gpu::Active()) renut::gpu::ShutdownRenderer();
  }
#endif

  // Without --game_data_root: a game_root/ folder next to the executable (on the Switch: sdmc:/switch/tt-nx/game_root,
  // or its game_root.nxpack), and in a PC build tree the repository's assets/game_root. An explicit path always wins.
  void OnConfigurePaths(rex::PathConfig& paths) override {
    if (!paths.game_data_root.empty()) {
      return;
    }
    std::error_code ec;
    const auto folder = rex::filesystem::GetExecutableFolder();
    if (folder.empty()) {
      return;
    }
    for (auto candidate = folder; !candidate.empty(); candidate = candidate.parent_path()) {
      for (const auto& sub : {std::filesystem::path("game_root"), std::filesystem::path("assets") / "game_root"}) {
        auto pack = candidate / sub;
        pack += ".nxpack";
        if (std::filesystem::is_regular_file(candidate / sub / "default.xex", ec) ||
            std::filesystem::is_regular_file(pack, ec)) {
          paths.game_data_root = candidate / sub;
          REXLOG_INFO("tt-nx: game files at {}", paths.game_data_root.string());
          return;
        }
      }
      if (candidate == candidate.parent_path()) {
        break;
      }
    }
  }
};
