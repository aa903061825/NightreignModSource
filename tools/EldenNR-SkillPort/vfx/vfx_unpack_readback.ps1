param(
  [Parameter(Mandatory)][string]$Work,
  [Parameter(Mandatory)][string]$PackageRoot,
  [string]$TemplatesDir = (Join-Path $PSScriptRoot 'templates')
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path -LiteralPath $Work).Path
$lib = "$PSScriptRoot/../../../tools/TpfMergeTool/bin/Release/net8.0" 
Add-Type -LiteralPath "$lib\SoulsFormats.dll"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll")

$plan = Get-Content "$W/pack/plan.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
$outDir = "$W/pack/unpacked"
if (Test-Path -LiteralPath $outDir) { Remove-Item -LiteralPath $outDir -Recurse -Force }
New-Item -ItemType Directory -Force $outDir, "$W/analysis" | Out-Null

function Sha($bytes) { [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$bytes)).ToLowerInvariant() }
function Need($c, $m) { if (!$c) { throw $m } }

$sfxPath = Join-Path $PackageRoot 'overlay\sfx\sfxbnd_commoneffects_dlc01.ffxbnd.dcx'
$matPath = Join-Path $PackageRoot 'overlay\material\allmaterial.matbinbnd.dcx'
Need (Test-Path -LiteralPath $sfxPath) "Missing packed SFX bank: $sfxPath"
Need (Test-Path -LiteralPath $matPath) "Missing packed MATBIN bank: $matPath"

$sfxBnd = [SoulsFormats.BND4]::Read($sfxPath)
$matBnd = [SoulsFormats.BND4]::Read($matPath)

$sfxById = @{}
foreach ($f in $sfxBnd.Files) { $sfxById[[int]$f.ID] = $f }
$matById = @{}
foreach ($f in $matBnd.Files) { $matById[[int]$f.ID] = $f }

$memberChecks = @()
foreach ($m in $plan.members) {
    $isMat = $m.bank -like 'material/*'
    $midInt = [int]$m.memberId
    $entry = if ($isMat) { $matById[$midInt] } else { $sfxById[$midInt] }
    Need ($null -ne $entry) "Missing packed member $($m.memberId) ($($m.leaf)) in $($m.bank)"
    $expected = Sha ([IO.File]::ReadAllBytes("$W/payload/$($m.leaf)"))
    $actual = Sha $entry.Bytes
    Need ($expected -ceq $actual) "Packed byte drift for $($m.leaf): expected $expected got $actual"
    [IO.File]::WriteAllBytes("$outDir/$($m.leaf)", $entry.Bytes)
    $memberChecks += @{ leaf = $m.leaf; id = $m.memberId; bank = $m.bank; bytes = $entry.Bytes.Length; sha256 = $actual }
}

$models = @{}
foreach ($kv in $plan.models.GetEnumerator()) {
    $leaf = "s$($kv.Value).flver"
    $f = [SoulsFormats.FLVER2]::Read("$outDir/$leaf")
    $mesh = $f.Meshes[0]
    $pos = [Collections.Generic.List[double]]::new()
    $nrm = [Collections.Generic.List[double]]::new()
    $tan = [Collections.Generic.List[double]]::new()
    $uv  = [Collections.Generic.List[double]]::new()
    $col = [Collections.Generic.List[double]]::new()
    foreach ($v in $mesh.Vertices) {
        $pos.Add($v.Position.X); $pos.Add($v.Position.Y); $pos.Add($v.Position.Z)
        $nrm.Add($v.Normal.X); $nrm.Add($v.Normal.Y); $nrm.Add($v.Normal.Z)
        $tan.Add($v.Tangents[0].X); $tan.Add($v.Tangents[0].Y); $tan.Add($v.Tangents[0].Z); $tan.Add($v.Tangents[0].W)
        $uv.Add($v.UVs[0].X); $uv.Add($v.UVs[0].Y)
        $col.Add($v.Colors[0].R); $col.Add($v.Colors[0].G); $col.Add($v.Colors[0].B); $col.Add($v.Colors[0].A)
    }
    $ix = @($mesh.FaceSets[0].Indices | ForEach-Object { [int]$_ })
    $tiling = @($f.Materials[0].Textures | ForEach-Object { @{ type = $_.ParamName; path = $_.Path; scale = @([double]$_.TilingScale.X, [double]$_.TilingScale.Y) } })
    $models[$leaf] = @{
        material = $f.Materials[0].MTD
        cullBackfaces = [bool]$mesh.FaceSets[0].CullBackfaces
        position = $pos.ToArray()
        normal = $nrm.ToArray()
        tangent = $tan.ToArray()
        uv = $uv.ToArray()
        color = $col.ToArray()
        index = $ix
        tiling = $tiling
    }
}

$materials = @{}
foreach ($m in $plan.members) {
    if ($m.bank -notlike 'material/*') { continue }
    $mb = [SoulsFormats.MATBIN]::Read("$outDir/$($m.leaf)")
    $params = @{}
    foreach ($p in $mb.Params) {
        $val = $p.Value
        if ($val -is [Array]) { $params[$p.Name] = @($val | ForEach-Object { [double]$_ }) }
        elseif ($val -is [bool]) { $params[$p.Name] = $val }
        else { $params[$p.Name] = [double]$val }
    }
    $samplers = @($mb.Samplers | ForEach-Object { @{ type = $_.Type; path = $_.Path } })
    $materials[$m.leaf] = @{ shader = $mb.ShaderPath; sourcePath = $mb.SourcePath; params = $params; samplers = $samplers }
}

@{ models = $models; materials = $materials; members = $memberChecks } | ConvertTo-Json -Depth 12 -Compress | Set-Content "$outDir/assets.json" -Encoding utf8

# Winding gate on ALL unpacked FLVERs + vanilla s83280.flver
$flverPaths = @("$TemplatesDir/s83280.flver") + @(Get-ChildItem "$outDir/*.flver" | Sort-Object Name | ForEach-Object { $_.FullName })
$windLines = @(& "$PSScriptRoot/vfx_check_winding.ps1" @flverPaths)
$windLines | Set-Content "$W/analysis/winding-packed.txt" -Encoding utf8
$windRows = @()
$cur = ''
$totalNeg = 0
foreach ($line in $windLines) {
    if ($line -match '^== (\S+\.flver) ') { $cur = $Matches[1] }
    if ($line -match 'cross.*N>0 (\d+)\s+<0 (\d+)\s+~0 (\d+)') {
        $p = [int]$Matches[1]; $n = [int]$Matches[2]; $z = [int]$Matches[3]
        Need ($p -eq 0 -and $z -eq 0 -and $n -gt 0) "Winding gate failed on ${cur}: pos=$p neg=$n zero=$z"
        if ($cur -ne 's83280.flver') { $totalNeg += $n }
        $windRows += @{ file = $cur; positive = $p; negative = $n; zero = $z }
    }
}
Need ($windRows.Count -eq ($plan.models.Count + 1)) "Unexpected winding count: $($windRows.Count)"
@{ status = 'PASS'; totalTriangles = $totalNeg; positive = 0; zero = 0; models = $windRows } | ConvertTo-Json -Depth 8 | Set-Content "$W/analysis/winding-packed.json" -Encoding utf8
Write-Output "UNPACK_AND_WINDING_PASS: members=$($memberChecks.Count) models=$($plan.models.Count) tris=$totalNeg pos=0 zero=0 sfxTotal=$($sfxBnd.Files.Count) matTotal=$($matBnd.Files.Count)"
