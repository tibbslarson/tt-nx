#!/usr/bin/env bash
# banjo-nx (deko3d renderer, docs/deko3d-renderer.md): the PC tools the deko3d shader chain needs, built into
# out/deko3d_tools: SPIRV-Cross (from UnleashedRecomp-NX's MoltenVK copy, Apache-2.0; a PC tool only) and uam
# (app/thirdparty/uam, SwitchWakerHD's patched 1.1.0) with devkitPro's MSYS2 clang (MinGW).
#   bash tools/deko3d_build_tools.sh [SPIRV-Cross source]
# tt-nx: without a source folder, SPIRV-Cross is cloned into out/deko3d_tools/SPIRV-Cross at a fixed tag (sa2-nx built
# it from UnleashedRecomp-NX's MoltenVK copy). Needs devkitPro's MSYS2 with mingw-w64-clang-x86_64-{clang,cmake,ninja}
# and git (docs/building.md, 8a).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/out/deko3d_tools"
export PATH="/c/devkitPro/msys2/clang64/bin:/c/devkitPro/msys2/usr/bin:$PATH"
SPIRV_CROSS_TAG="vulkan-sdk-1.3.290.0"
SPIRV_CROSS_SRC="${1:-$OUT/SPIRV-Cross}"
if [ ! -f "$SPIRV_CROSS_SRC/CMakeLists.txt" ]; then
    git clone --depth 1 --branch "$SPIRV_CROSS_TAG" https://github.com/KhronosGroup/SPIRV-Cross.git "$SPIRV_CROSS_SRC"
fi

mkdir -p "$OUT/spirv-cross-build" "$OUT/uam-build"
cmake -S "$SPIRV_CROSS_SRC" -B "$OUT/spirv-cross-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSPIRV_CROSS_ENABLE_TESTS=OFF -DSPIRV_CROSS_SHARED=OFF \
    -DSPIRV_CROSS_ENABLE_C_API=OFF -DCMAKE_EXE_LINKER_FLAGS=-static
ninja -C "$OUT/spirv-cross-build" spirv-cross
cmake -S "$ROOT/app/thirdparty/uam" -B "$OUT/uam-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_EXE_LINKER_FLAGS=-static
ninja -C "$OUT/uam-build" uam_tool
"$OUT/uam-build/uam.exe" --version
