# Rockstar Games presents Table Tennis (Xbox 360): static recompilation host application.
#
# The game code is not in this repository: run the code generator first (tools\win\tt_codegen.ps1), which writes
# generated/ from your own default.xex together with the CMake glue (generated/rexglue.cmake, made by `rexglue codegen`).
#
# Windows PC (steps 4-5 of the plan), from the repository root inside tools\win\env.ps1:
#   cmake --preset win-pc -S app
#   cmake --build out/pc
# Nintendo Switch (step 9) comes later, with sa2-nx's toolchain file tools/switch/cmake/switch-devkitA64.cmake.
#
# Structure from sa2-nx (app/CMakeLists.txt), cut down to the emulated-GPU build.

cmake_minimum_required(VERSION 3.25)
project(tabletennis LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# sa2-nx: devkitA64 GCC's AArch64 early register allocation pass miscompiled guest code (Peggle 2, SA2); every
# sa2-nx-family port builds the console code with it off. Set before the SDK is added so its libraries get it too.
if(REXGLUE_PLATFORM_SWITCH)
    add_compile_options(-mearly-ra=none)
    add_link_options(-mearly-ra=none)
endif()

# The SDK (sa2-nx's ReXGlue v0.10.0 fork with the Switch layer) is built from source in this repository.
set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" CACHE PATH "Path to the ReXGlue SDK source tree")

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    message(FATAL_ERROR "app/generated/rexglue.cmake is missing: run tools\\win\\tt_codegen.ps1 first")
endif()
include(generated/rexglue.cmake)

# The PC build re-runs the generator by itself when an input changes (manifest, a toml, the xex, the generator). That
# rewrites app/generated, so the post-codegen step is appended to the same command; otherwise the hooks it adds to the
# generated pch would silently disappear. The Switch cross build has no generator target.
if(TARGET tabletennis_codegen)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_custom_command(OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/generated/default/codegen.build.stamp" APPEND
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/tt_post_codegen.py")
endif()

set(TT_SOURCES
    src/main.cpp
    # XAM sign-in hooks from the PC recomp: offline profile for player 1, no Xbox Live sign-in screen.
    src/tt_xam_hooks.cpp
)

# Step 6's census build (diagnostic only): every function of Direct3D's block counts its calls and the counts go to
# out/tt_d3d_census.csv while the game runs (src/tt_d3d_census.cpp). Turn it on in the normal build folder
# (cmake -S app -B out/pc -DTT_D3D_CENSUS=ON): only two files are added and the program relinked, nothing else is
# recompiled. -DTT_D3D_CENSUS=OFF goes back.
option(TT_D3D_CENSUS "Count the calls of every Direct3D function (step 6 diagnostic)" OFF)
if(TT_D3D_CENSUS)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(TT_CENSUS_HOOKS "${CMAKE_CURRENT_BINARY_DIR}/tt_d3d_census_hooks.cpp")
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/tt_d3d_census_gen.py"
                --gen "${CMAKE_CURRENT_SOURCE_DIR}/generated/default" --out "${TT_CENSUS_HOOKS}"
        RESULT_VARIABLE TT_CENSUS_RESULT)
    if(NOT TT_CENSUS_RESULT EQUAL 0)
        message(FATAL_ERROR "tools/tt_d3d_census_gen.py failed")
    endif()
    list(APPEND TT_SOURCES src/tt_d3d_census.cpp "${TT_CENSUS_HOOKS}")
endif()

# Step 7's shader capture build (diagnostic only): every shader blob and vertex declaration the game hands Direct3D,
# and four snapshots of the device, go to out/tt_shader_capture (src/tt_shader_capture.cpp). Same folder, same quick
# relink as the census. It hooks four of the census's functions, so the two cannot be on together.
option(TT_SHADER_CAPTURE "Write every shader the game creates to out/tt_shader_capture (step 7 diagnostic)" OFF)
if(TT_SHADER_CAPTURE)
    if(TT_D3D_CENSUS)
        message(FATAL_ERROR "TT_SHADER_CAPTURE and TT_D3D_CENSUS hook the same functions: turn one off")
    endif()
    list(APPEND TT_SOURCES src/tt_shader_capture.cpp)
endif()

if(WIN32)
    add_executable(tabletennis WIN32 ${TT_SOURCES})
else()
    add_executable(tabletennis ${TT_SOURCES})
endif()

# Link the SDK. For now the game draws with ReXGlue's Xenos GPU emulation; Renut's renderer replaces it in step 7.
rexglue_setup_target(tabletennis GPU_PLUGINS xenos)
# An emulator (Ryujinx) starts NROs without argv[0]: the SDK then uses the NRO's usual place on the SD card.
if(REXGLUE_PLATFORM_SWITCH AND TARGET rexcore)
    target_compile_definitions(rexcore PRIVATE REX_SWITCH_FALLBACK_EXE="/switch/tt-nx/tabletennis.nro")
endif()

target_include_directories(tabletennis PRIVATE src)

# Step 7: Renut's Direct3D-level renderer (reNut by masterspike52, through banjo-nx and sa2-nx;
# cmake/tt_renut_gpu.cmake), chosen at boot with tt_renderer = "renut"; the emulated GPU stays the default. Off by
# default while it is brought up (docs/tt-renut.md, step 7f).
option(TT_RENUT_RENDERER "Link Renut's Direct3D-level renderer (tt_renderer = renut)" OFF)
if(TT_RENUT_RENDERER)
    if(TT_SHADER_CAPTURE OR TT_D3D_CENSUS)
        message(FATAL_ERROR "TT_RENUT_RENDERER hooks the functions TT_SHADER_CAPTURE and TT_D3D_CENSUS hook: turn those off")
    endif()
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/tt_renut_gpu.cmake")
endif()

if(NOT REXGLUE_PLATFORM_SWITCH)
    add_custom_command(TARGET tabletennis POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/tabletennis.toml
                -DDST=$<TARGET_FILE_DIR:tabletennis>/tabletennis.toml
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_missing.cmake"
        VERBATIM)
endif()

# The guest's floating point: no fused multiply-adds the guest did not write (sa2-nx docs/porting-guide.md, 14).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach(target tabletennis tabletennis_recomp)
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE -ffp-contract=off -fno-strict-aliasing)
        endif()
    endforeach()
endif()
