# Builds the Nintendo Switch NRO: out\nx\tabletennis.nro (devkitA64 GCC + libnx; Renut's renderer on deko3d, no Vulkan
# driver). From sa2-nx's tools\win\build_switch.ps1. Needs, first (docs/building.md, section 8):
#   - the generated code (tools\win\tt_codegen.ps1 with the PC SDK): a cross build cannot run rexglue;
#   - the PC build with TT_RENUT_RENDERER=ON (out\pc), then tools\win\build_deko3d_shaders.ps1 (the PC tools, the game
#     shaders for deko3d and Renut's shader cache for the Switch, in app\out\renut_switch).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_switch.ps1 [-Jobs 8] [-Reconfigure] [-Lto]
param(
    [int]$Jobs = 8,
    [switch]$Reconfigure,
    [switch]$Lto,
    [switch]$NoStoreCards,
    [int]$LtoJobs = 4
)
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'env.ps1')  # VS CMake and Ninja on PATH (the compilers come from the toolchain file)
# devkitPro's installer exports DEVKITPRO as an MSYS path (/opt/devkitpro) that Windows CMake cannot open.
$devkitpro = if ($env:DEVKITPRO -and (Test-Path $env:DEVKITPRO)) { $env:DEVKITPRO } else { 'C:/devkitPro' }
# The toolchain file reads $env:DEVKITPRO for libnx's switch.specs, so hand it the Windows path too.
$env:DEVKITPRO = $devkitpro
$build = Join-Path $root 'out\nx'

# tt-nx builds without Mesa's NVK driver (REXGLUE_SWITCH_NO_NVK): the SDK and plume still want an "NVK SDK" folder for
# its Vulkan headers and check that lib\libvulkan.a exists, but link nothing from it. A stand-in: plume's Vulkan headers
# and an empty archive.
$nvk = Join-Path $root 'out\nvk_none'
if (-not (Test-Path (Join-Path $nvk 'lib\libvulkan.a'))) {
    New-Item -ItemType Directory -Force (Join-Path $nvk 'lib') | Out-Null
    Copy-Item -Recurse -Force (Join-Path $root 'app\thirdparty\plume\contrib\Vulkan-Headers\include') $nvk
    [System.IO.File]::WriteAllBytes((Join-Path $nvk 'lib\libvulkan.a'), [System.Text.Encoding]::ASCII.GetBytes("!<arch>`n"))
}
$nvk = $nvk -replace '\\', '/'

if ($Reconfigure -or -not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    & cmake -S (Join-Path $root 'app') -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_TOOLCHAIN_FILE=$root\tools\switch\cmake\switch-devkitA64.cmake" `
        "-DREXGLUE_SWITCH_NVK_SDK=$nvk" "-DREXGLUE_SWITCH_NO_NVK=ON" "-DDEVKITPRO=$devkitpro" `
        "-DCMAKE_MAKE_PROGRAM=$((Get-Command ninja).Source)"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
# GCC's lto-wrapper compiles the LTRANS partitions in parallel only through GNU make: without a make on PATH it runs
# them one after another. env.ps1 keeps MSYS2's usr\bin off PATH (its own cmd, link and find), so make.exe and the
# DLLs it needs get a folder of their own.
$make = Join-Path $root 'out\tools\make'
if (-not (Test-Path (Join-Path $make 'make.exe'))) {
    New-Item -ItemType Directory -Force $make | Out-Null
    foreach ($f in 'make.exe', 'msys-2.0.dll', 'msys-iconv-2.dll', 'msys-intl-8.dll') {
        $src = Join-Path $devkitpro "msys2\usr\bin\$f"
        if (Test-Path $src) { Copy-Item -Force $src $make }
    }
}
$env:PATH = "$make;$env:PATH"
& cmake $build "-DTT_SWITCH_LTO=$(if ($Lto) { 'ON' } else { 'OFF' })" "-DTT_SWITCH_LTO_JOBS=$LtoJobs" `
    "-DTT_STORE_CARDS=$(if ($NoStoreCards) { 'OFF' } else { 'ON' })" | Out-Null
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build $build -j $Jobs
exit $LASTEXITCODE
