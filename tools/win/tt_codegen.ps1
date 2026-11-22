# Translates Table Tennis (assets\game_root\default.xex) to C++ with the host code generator, then runs tt-nx's
# post-codegen step. It builds nothing: build the generator first (docs\building.md, step 5a).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\win\tt_codegen.ps1
#
# Input:   assets\game_root\default.xex      (tools\extract_iso.py puts it there)
#          app\tabletennis_manifest.toml     (+ overrides.toml, codegen_flavor.toml)
# Output:  app\generated\                    (the game's C++ and generated\rexglue.cmake; never committed)
#          out\codegen.log                   (the generator's log)
#
# Based on sa2-nx's tools\codegen.ps1 (GPL-3.0), without its codegen flavours.
param([string]$Rexglue = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$app = Join-Path $root 'app'
if (-not $Rexglue) {
    # The newest rexglue.exe under out\host (the host build) or sdk\out.
    $Rexglue = Get-ChildItem (Join-Path $root 'out\host'), (Join-Path $root 'sdk\out') -Recurse `
        -Include rexglue.exe, rexgluerd.exe -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $Rexglue -or -not (Test-Path $Rexglue)) { throw 'rexglue.exe not found; build it first (docs\building.md, step 5a)' }
$xex = Join-Path $root 'assets\game_root\default.xex'
if (-not (Test-Path $xex)) { throw "$xex not found; extract your ISO with tools\extract_iso.py first (docs\building.md, step 4)" }

New-Item -ItemType Directory -Force (Join-Path $root 'out') | Out-Null
$log = Join-Path $root 'out\codegen.log'
Write-Host "== codegen with $Rexglue"
Push-Location $app
try {
    # sa2-nx's setting: lets the generator follow jump tables up to 1024 entries.
    $env:REX_MAX_JUMP_TABLE_ENTRIES = '1024'
    # The loaded (decrypted, decompressed) image, for the step-6 tools that read the game's code bytes
    # (tools\d3d_match.py, tools\crt_signatures.py). Never committed: out\ is ignored by git.
    $env:REXGLUE_DUMP_IMAGE = Join-Path $root 'out\default_image.bin'
    & $env:ComSpec /c "`"$Rexglue`" codegen tabletennis_manifest.toml > `"$log`" 2>&1"
    $code = $LASTEXITCODE
} finally { Pop-Location }
Get-Content $log -Tail 30
if ($code -ne 0) { throw "codegen failed (exit $code), see out\codegen.log" }

python (Join-Path $root 'tools\tt_post_codegen.py')
if ($LASTEXITCODE -ne 0) { throw 'tools\tt_post_codegen.py failed' }
Write-Host "done: $app\generated"
