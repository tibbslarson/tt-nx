# tt-nx (step 7): Renut's Direct3D-level renderer (github.com/masterspike52/reNut, as banjo-nx carries it and sa2-nx
# retargeted it; src/renut_engine/gpu), chosen at boot with tt_renderer = "renut" (src/renut_engine/gpu/
# banjo_renut_select.h). From sa2-nx's cmake/sa2_renut_gpu.cmake (2026-10-20), with its Switch parts (step 8: plume's
# deko3d back end, uam, the game shaders' GLSL package; docs/building.md, section 8).
#
# Dependencies where Renut's gpu.cmake looks for them: thirdparty/plume, thirdparty/reblue-XenosRecomp (the translator,
# with zstd, smol-v and xxHash; DXC from tools/fetch_dxc.py), thirdparty/imgui, cmake/collect_captured_shaders.cmake.
#
# An OBJECT library, not a static one: its hooks replace the generated code's weak sub_X definitions, and a static
# archive's members are only pulled in for undefined symbols, so the hooks would silently not be linked.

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

# The Switch build is a cross build on the Windows PC: Renut's XenosRecomp (a host tool) cannot be built with the
# console's compiler. Its shader cache comes from the PC build of the same tree (tools/renut_switch_shader_cache.py
# writes a copy without the DXIL arrays, which only Windows reads), and the game shaders' GLSL for deko3d from
# tools/deko3d_shader_package.py. tools\win\build_deko3d_shaders.ps1 runs both (docs/building.md, 8b).
if(REXGLUE_PLATFORM_SWITCH)
    # plume's Switch back end. No Vulkan driver in tt-nx's NROs (REXGLUE_SWITCH_NO_NVK, tools\win\build_switch.ps1):
    # Renut draws with deko3d, and the "NVK SDK" is a stand-in folder with the Vulkan headers and an empty archive.
    set(PLUME_PLATFORM_SWITCH ON CACHE BOOL "" FORCE)
    set(PLUME_SWITCH_DEVKITPRO "${DEVKITPRO}" CACHE PATH "" FORCE)
    set(PLUME_SWITCH_NVK_ROOT "${REXGLUE_SWITCH_NVK_SDK}" CACHE PATH "" FORCE)
    set(PLUME_SWITCH_NVK_LIBRARY "${REXGLUE_SWITCH_NVK_SDK}/lib/libvulkan.a" CACHE FILEPATH "" FORCE)
    set(PLUME_SWITCH_NO_NVK "${REXGLUE_SWITCH_NO_NVK}" CACHE BOOL "" FORCE)
    # banjo-nx: plume's deko3d back end (renut_gpu_backend = "deko3d") and the uam it compiles shader variants with on
    # the console.
    set(PLUME_SWITCH_UAM_DIR "${CMAKE_SOURCE_DIR}/thirdparty/uam" CACHE PATH "" FORCE)
    set(PLUME_DEKO3D ON CACHE BOOL "deko3d back end (Switch)" FORCE)
    # The host shaders' deko3d blobs (gpu.cmake renut_host_shader) need the PC tools tools/deko3d_build_tools.sh builds.
    set(BANJO_DEKO3D_HOST_SHADERS ON)
    set(BANJO_DEKO3D_SPIRV_CROSS "${CMAKE_SOURCE_DIR}/../out/deko3d_tools/spirv-cross-build/spirv-cross.exe" CACHE FILEPATH
        "SPIRV-Cross for the deko3d host shaders (tools/deko3d_build_tools.sh)")
    set(BANJO_DEKO3D_UAM "${CMAKE_SOURCE_DIR}/../out/deko3d_tools/uam-build/uam.exe" CACHE FILEPATH
        "uam (thirdparty/uam built for the PC) for the deko3d host shaders (tools/deko3d_build_tools.sh)")
    foreach(_tt_tool BANJO_DEKO3D_SPIRV_CROSS BANJO_DEKO3D_UAM)
        if(NOT EXISTS "${${_tt_tool}}")
            message(FATAL_ERROR "No ${${_tt_tool}}: run tools\\win\\build_deko3d_shaders.ps1 first (docs/building.md, 8b)")
        endif()
    endforeach()
    # The game shaders, made from your own game: the build tree and the NRO only, never committed or shared.
    set(BANJO_DEKO3D_GLSL_CPP "${CMAKE_SOURCE_DIR}/out/renut_switch/deko3d_glsl_switch.cpp" CACHE FILEPATH
        "The deko3d GLSL package's source (tools/deko3d_shader_package.py)" FORCE)
    set(BANJO_RENUT_SHADER_CACHE_CPP "${CMAKE_SOURCE_DIR}/out/renut_switch/shader_cache_switch.cpp" CACHE FILEPATH
        "Renut's shader cache for the Switch build (from the PC build: tools/renut_switch_shader_cache.py)" FORCE)
    function(banjo_renut_shader_cache_override TARGET)
        if(NOT EXISTS "${BANJO_RENUT_SHADER_CACHE_CPP}")
            message(FATAL_ERROR "No ${BANJO_RENUT_SHADER_CACHE_CPP}: run tools\\win\\build_deko3d_shaders.ps1 first "
                                "(it needs the PC build with TT_RENUT_RENDERER=ON; docs/building.md, 8b)")
        endif()
        target_sources(${TARGET} PRIVATE "${BANJO_RENUT_SHADER_CACHE_CPP}")
        set_source_files_properties("${BANJO_RENUT_SHADER_CACHE_CPP}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    endfunction()
endif()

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
if(REXGLUE_PLATFORM_SWITCH)
    # banjo-nx: the deko3d back end's glue and the game shaders' GLSL package.
    target_sources(tt_renut_gpu PRIVATE "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_deko3d.cpp")
    if(NOT EXISTS "${BANJO_DEKO3D_GLSL_CPP}")
        message(FATAL_ERROR "No ${BANJO_DEKO3D_GLSL_CPP}: run tools\\win\\build_deko3d_shaders.ps1 first "
                            "(docs/building.md, 8b)")
    endif()
    target_sources(tt_renut_gpu PRIVATE "${BANJO_DEKO3D_GLSL_CPP}")
    set_source_files_properties("${BANJO_DEKO3D_GLSL_CPP}" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endif()
renut_gpu_setup(tt_renut_gpu)
target_compile_definitions(tt_renut_gpu PRIVATE TT_RENUT_RENDERER=1)
if(REXGLUE_PLATFORM_SWITCH AND REXGLUE_SWITCH_NO_NVK)
    # sa2-nx: no Vulkan driver in this build: Renut on deko3d whatever tt_renderer / renut_gpu_backend say. The sources
    # keep sa2-nx's macro name.
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/renut_engine/gpu/banjo_renut_select.cpp"
                        "${RENUT_GPU_DIR}/backend/backend.cpp"
                 APPEND PROPERTY COMPILE_DEFINITIONS SA2_SWITCH_NO_NVK=1)
endif()

# The app's wiring (tt_app.h).
target_link_libraries(tabletennis PRIVATE tt_renut_gpu)
target_compile_definitions(tabletennis PRIVATE TT_RENUT_RENDERER=1)
