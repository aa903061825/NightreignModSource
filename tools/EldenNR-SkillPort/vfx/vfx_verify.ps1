param(
  [Parameter(Mandatory)][string]$Work,
  [string]$PackageRoot,
  [string]$BaseRoot,
  [switch]$SkipStrictGates
)
$ErrorActionPreference = 'Stop'
$ToolDir = $PSScriptRoot
$TaskRoot = (Resolve-Path -LiteralPath $Work).Path
$W = Join-Path $TaskRoot 'vfx'
$cfg = Get-Content "$W/vfx.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
$plan = Get-Content "$W/pack/plan.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable

$pkgId = [string]$plan.packageId
if (!$PackageRoot) { $PackageRoot = Join-Path $W "output/$pkgId" }
if (!$BaseRoot) {
  $BaseRoot = if ($cfg.basePackage) { [string]$cfg.basePackage } else {
    $skill = Get-Content "$TaskRoot/skill.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
    [string]$skill.base
  }
}
$prepWork = Join-Path $W "pack\prepare-work-$pkgId"

function Step($label, $sb) {
  Write-Output ">>> $label"
  & $sb
  if ($LASTEXITCODE -ne 0) { throw "$label failed with exit $LASTEXITCODE" }
}

Step "1. Unpack & Winding Gate from $pkgId" {
  pwsh -NoProfile -File "$ToolDir\vfx_unpack_readback.ps1" -Work $W -PackageRoot $PackageRoot -TemplatesDir "$ToolDir\templates"
}
Step "2. Independent BC7 Mip Decode from $pkgId" {
  & py -3.11 "$ToolDir\vfx_decode_textures.py" --work $W
}
Step "3. Readback Reconstruction + RichModel Contract + Zero-Source-Blend Gate + Negative Checks" {
  node "$ToolDir\vfx_readback.mjs" --work $W
}
Step "4. Spec vs Packed Readback PSNR (Calibrated Real-Game NR Mode)" {
  node "$ToolDir\vfx_psnr.mjs" --work $W
}
Step "5. PortKit Assets Gate (SFX/MATBIN delta)" {
  $effectiveBaseOverlay = Join-Path $BaseRoot 'overlay'
  $probeRel = 'sfx\sfxbnd_commoneffects_dlc01.ffxbnd.dcx'
  if (!(Test-Path -LiteralPath (Join-Path $effectiveBaseOverlay $probeRel))) {
    $pkgManifest = Join-Path $BaseRoot 'package.json'
    if (Test-Path -LiteralPath $pkgManifest) {
      $pm = Get-Content -LiteralPath $pkgManifest -Raw -Encoding UTF8 | ConvertFrom-Json
      $preloads = @($pm.preloadPackages)
      for ($i = $preloads.Count - 1; $i -ge 0; $i--) {
        $cand = Join-Path "$PSScriptRoot/../../.."  ([string]$preloads[$i].sourceProjectRelative)
        if (Test-Path -LiteralPath (Join-Path $cand $probeRel)) {
          $effectiveBaseOverlay = $cand
          break
        }
      }
    }
  }
  Write-Output "  PortKit effective base overlay: $effectiveBaseOverlay"
  & py -3.11 "$PSScriptRoot/../../../tools/EldenNR-PortKit/portkit.py" assets `
    --candidate "$prepWork\candidate-output" `
    --base $effectiveBaseOverlay `
    --out "$W\analysis\portkit-assets-sfx.json"
}
Step "6. Packed TAE Readback against vfx/sfx.json" {
  $sfxJsonPath = Join-Path $W 'sfx.json'
  if (Test-Path -LiteralPath $sfxJsonPath) {
    $lib = "$PSScriptRoot/../../../tools/TpfMergeTool/bin/Release/net8.0" 
    Add-Type -LiteralPath "$lib\SoulsFormats.dll"
    [void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll")
    $skill = Get-Content "$TaskRoot/skill.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
    $sfxAll = Get-Content $sfxJsonPath -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
    $bnd = [SoulsFormats.BND4]::Read("$PackageRoot\overlay\chr\c0000.anibnd.dcx")
    $totalFound = 0
    $totalExpected = 0
    foreach ($mv in $skill.moves) {
      $tname = "a{0:D3}.tae" -f [int]$mv.tae
      $f = $bnd.Files | Where-Object { $_.Name -like "*$tname" } | Select-Object -First 1
      if (!$f) { throw "Missing $tname in packed c0000.anibnd.dcx" }
      $tae = [SoulsFormats.TAE]::Read($f.Bytes)
      $expectedEvs = @($sfxAll[$mv.name])
      foreach ($aid in $mv.anims) {
        $anim = $tae.Animations | Where-Object { $_.ID -eq [int]$aid } | Select-Object -First 1
        if (!$anim) { throw "Missing anim $aid in $tname" }
        $t96 = @($anim.Events | Where-Object { $_.Type -eq 96 })
        foreach ($ev in $t96) {
          $b = $ev.GetParameterBytes($false)
          Write-Output ("PACKED_TAE move={0} anim={1} t={2:F3}..{3:F3} ffx={4} dmy={5} follow={6} restrict={7}" -f $mv.name, $aid, $ev.StartTime, $ev.EndTime, [BitConverter]::ToInt32($b,0), [BitConverter]::ToInt32($b,4), $b[13], $b[14])
        }
        $totalExpected += $expectedEvs.Count
        $totalFound += $t96.Count
        foreach ($exp in $expectedEvs) {
          $hit = $t96 | Where-Object {
            $b = $_.GetParameterBytes($false)
            ([BitConverter]::ToInt32($b, 0) -eq [int]$exp.ffx) -and ([Math]::Abs($_.StartTime - [double]$exp.start) -lt 0.03)
          }
          if (!$hit) { throw "Missing expected TAE Type 96 ffx=$($exp.ffx) @ $($exp.start)s in anim $aid" }
        }
      }
    }
    Write-Output "PACKED_TAE_PASS found=$totalFound expected_at_least=$totalExpected"
  } else {
    Write-Output "SKIPPED TAE readback (no vfx/sfx.json)"
  }
}
Step "7. Bundle Standalone Single-File HTML from Packed Readback Spec" {
  node "$ToolDir\vfx_make_standalone.mjs" --work $W --plan=readback
}
Step "8. Verify Standalone HTML via file://" {
  node "$ToolDir\vfx_verify_standalone.mjs" --work $W
}
if (!$SkipStrictGates) {
  Step "9. Packed-Readback Round 8 Strict Gates (All Moves)" {
    node "$ToolDir\vfx_gates.mjs" --work $W --plan=readback --mode=realgame --out=packed-readback-gates --strict
  }
}

Write-Output "=== ALL_VERIFY_GATES_PASS ($pkgId) ==="
