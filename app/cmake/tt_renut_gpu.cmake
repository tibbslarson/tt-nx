# tt-nx (step 7): Renut's Direct3D-level renderer (github.com/masterspike52/reNut, as banjo-nx carries it and sa2-nx
# retargeted it; src/renut_engine/gpu), chosen at boot with tt_renderer = "renut" (src/renut_engine/gpu/
# banjo_renut_select.h). From sa2-nx's cmake/sa2_renut_gpu.cmake (2026-10-20), PC only for now: the Switch parts
# (deko3d, uam, the shader package) come with step 9.
#
# Dependencies where Renut's gpu.cmake looks for them: thirdparty/plume, thirdparty/reblue-XenosRecomp (the translator,
# with zstd, smol-v and xxHash; DXC from tools/fetch_dxc.py), thirdparty/imgui, cmake/collect_captured_shaders.cmake.
#
# An OBJECT library, not a static one: its hooks replace the generated code's weak sub_X definitions, and a static
# archive's members are only pulled in for undefined symbols, so the hooks would silently not be linked.

if(REXGLUE_PLATFORM_SWITCH)
    message(FATAL_ERROR "TT_RENUT_RENDERER: the Switch build of Renut's renderer is not set up yet (step 9)")
endif()

if(NOT EXISTS "${CMAKE_SOURCE_DIR}/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin/bin/x64")
    message(FATAL_ERROR "No DXC for Renut's shaders: run  python tools/fetch_dxc.py  first")
endif()

# The game's shaders for Renut's translator. A normal variable, so it shadows gpu.cmake's cache entry. An empty folder
# builds a renderer without game shaders (every draw is then skipped, and logged once per shader).
set(RENUT_SHADER_DUMP_DIR "${CMAKE_SOURCE_DIR}/../out/renut_shader_dump")
file(MAKE_DIRECTORY "${RENUT_SHADER_DUMP_DIR}")
# Seeded from the shader capture run (out/tt_shader_capture, step 7a): the containers as the game made them, which the
# translator rewrites itself (XenosRecomp/tt_v14_container.h). Shaders a later run finds missing are added by Renut's
# own capture (renut_shader_capture_dir, next to the executable), which the build copies in here too.
file(GLOB _tt_captured "${CMAKE_SOURCE_DIR}/../out/tt_shader_capture/[pv]s_*.bin")
foreach(_tt_shader IN LISTS _tt_captured)
    get_filename_component(_tt_name "${_tt_shader}" NAME)
    if(NOT EXISTS "${RENUT_SHADER_DUMP_DIR}/${_tt_name}")
        file(COPY "${_tt_shader}" DESTINATION "${RENUT_SHADER_DUMP_DIR}")
    endif()
endforeach()
list(LENGTH _tt_captured _tt_count)
if(_tt_count EQUAL 0)
    message(WARNING "No shaders in out/tt_shader_capture: Renut will draw nothing until the shader capture run "
                    "(docs/building.md, 7a) has been done")
endif()
set(RENUT_ASSETS_DIR "${CMAKE_SOURCE_DIR}/../assets/game_root" CACHE PATH "Game files (default.xex)")

# Renut's XenosRecomp is built as an ExternalProject (gpu.cmake): it gets this build's whole host toolchain, not only
# the compiler paths. On the PC, clang for the MSVC ABI.
set(BANJO_RENUT_XENOS_RECOMP_ARGS "")
foreach(_tt_var CMAKE_C_COMPILER_TARGET CMAKE_CXX_COMPILER_TARGET CMAKE_LINKER_TYPE CMAKE_C_FLAGS CMAKE_CXX_FLAGS
                CMAKE_AR CMAKE_RC_COMPILER CMAKE_MT)
    if(DEFINED ${_tt_var} AND NOT "${${_tt_var}}" STREQUAL "")
        list(APPEND BANJO_RENUT_XENOS_RECOMP_ARGS "-D${_tt_var}=${${_tt_var}}")
    endif()
endforeach()

# Renut's SDK exports o1heap as rex::o1heap; this SDK fork names it o1heap.
if(TARGET o1heap AND NOT TARGET rex::o1heap)
    add_library(rex::o1heap ALIAS o1heap)
endif()

# The shader steps run Python (the early alpha pass).
if(NOT Python3_EXECUTABLE)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
endif()
if(NOT PYTHON_EXECUTABLE)
    set(PYTHON_EXECUTABLE "${Python3_EXECUTABLE}")
endif()

include("${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/gpu.cmake")

add_library(tt_renut_gpu OBJECT
    "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_select.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_tuning.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_checks.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_record.cpp"
    # banjo-nx (2026-10-19, latency batch 3): the display's refresh for the frame limiter (it reads the presents' fences)
    "${CMAKE_SOURCE_DIR}/src/renut_engine/display_sync.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/perf/frame_stats.cpp"
    # What banjo-nx's SDK and app give the renderer (sa2-nx's sa2_compat): the frame latency probe from futari-nx,
    # the store cards off, the render resolution per console mode.
    "${CMAKE_SOURCE_DIR}/src/renut_engine/tt_compat/frame_latency.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/tt_compat/tt_compat.cpp"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/tt_compat/tt_render_mode.cpp"
    # The game's frames at its presentation interval (the console's vertical blank; sa2-nx's).
    "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/tt_renut_pacing.cpp")
target_include_directories(tt_renut_gpu PRIVATE
    "${CMAKE_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/renut_engine/tt_compat"
    "${REXGLUE_ENTRYPOINT_INCLUDE_DIR}"
    "${REXSDK_DIR}/src/core")
target_link_libraries(tt_renut_gpu PRIVATE rex::runtime)
if(COMMAND rexglue_apply_target_settings)
    rexglue_apply_target_settings(tt_renut_gpu)
endif()
renut_gpu_setup(tt_renut_gpu)
target_compile_definitions(tt_renut_gpu PRIVATE TT_RENUT_RENDERER=1)

# The app's wiring (tt_app.h).
target_link_libraries(tabletennis PRIVATE tt_renut_gpu)
target_compile_definitions(tabletennis PRIVATE TT_RENUT_RENDERER=1)
