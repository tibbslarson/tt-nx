# tt-nx (step 8): everything the Switch build needs from the PC side, in order (sa2-nx's docs/renut-renderer.md,
# "Shaders for the Switch"):
#   1. the PC tools of the deko3d chain (tools/deko3d_build_tools.sh: SPIRV-Cross and uam, in out\deko3d_tools), once;
#   2. the game's shaders as SPIR-V for deko3d (Renut's XenosRecomp from the PC build, BANJO_DEKO3D_SPIRV_DIR);
#   3. SPIR-V -> uam GLSL (tools/deko3d_shaders.py), banjo-nx's GLSL passes (tools/deko3d_glsl_opt.py --check);
#   4. the GLSL package (tools/deko3d_shader_package.py) and Renut's shader cache for the Switch
#      (tools/renut_switch_shader_cache.py), both in app\out\renut_switch.
# Needs the PC build with TT_RENUT_RENDERER=ON (out\pc, docs/building.md, step 6) and its shader capture (out\renut_shader_dump).
# Everything it writes is made from your game: build folders only, never committed or shared.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\build_deko3d_shaders.ps1 [-RebuildTools]
param([switch]$RebuildTools)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Set-Location $root
$bash = 'C:\devkitPro\msys2\usr\bin\bash.exe'

function Step($name, [scriptblock]$body) {
    Write-Host "== $name"
    & $body
    if ($LASTEXITCODE) { throw "$name failed (exit $LASTEXITCODE)" }
}

$tools = Join-Path $root 'out\deko3d_tools'
if ($RebuildTools -or -not (Test-Path "$tools\uam-build\uam.exe") -or -not (Test-Path "$tools\spirv-cross-build\spirv-cross.exe")) {
    Step 'PC tools (SPIRV-Cross, uam)' { & $bash -lc "cd '$($root -replace '\\','/')' && bash tools/deko3d_build_tools.sh" }
}

$recomp = Join-Path $root 'out\pc\xenos_recomp\build\XenosRecomp\XenosRecomp.exe'
if (-not (Test-Path $recomp)) { throw "no $recomp : build the PC tree with -DTT_RENUT_RENDERER=ON first (docs/building.md, step 6)" }
$spirv = Join-Path $root 'out\deko3d_shaders\spirv'
if (Test-Path $spirv) { Remove-Item -Recurse -Force $spirv }
New-Item -ItemType Directory -Force $spirv | Out-Null
$env:BANJO_DEKO3D_SPIRV_DIR = $spirv
$earlyAlpha = Join-Path $root 'out\pc\renut_gpu\early_alpha_hlsl'
if (Test-Path $earlyAlpha) { $env:BANJO_HLSL_OVERRIDE = $earlyAlpha }
Step 'game shaders -> SPIR-V for deko3d' {
    & $recomp (Join-Path $root 'out\renut_shader_dump') (Join-Path $root 'out\deko3d_shaders\spirv_pass.cpp') `
        (Join-Path $root 'app\thirdparty\reblue-XenosRecomp\XenosRecomp\shader_common.h')
}
Remove-Item Env:BANJO_DEKO3D_SPIRV_DIR
Remove-Item Env:BANJO_HLSL_OVERRIDE -ErrorAction SilentlyContinue
Write-Host "   $((Get-ChildItem $spirv -Filter *.spv).Count) SPIR-V files"

Step 'SPIR-V -> GLSL' { python tools\deko3d_shaders.py --spirv out\deko3d_shaders\spirv --out out\deko3d_shaders\glsl --no-uam }
Step 'GLSL passes (checked with uam)' {
    python tools\deko3d_glsl_opt.py --in out\deko3d_shaders\glsl\glsl --out out\deko3d_shaders\glsl_opt --check
}
Step 'GLSL package' { python tools\deko3d_shader_package.py --glsl out\deko3d_shaders\glsl_opt --out app\out\renut_switch }
Step "Renut's shader cache for the Switch" { python tools\renut_switch_shader_cache.py --pc out\pc }
Get-ChildItem (Join-Path $root 'app\out\renut_switch') | Select-Object Name, Length
