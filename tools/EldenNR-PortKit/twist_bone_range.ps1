# Member dump for twist_bone_range.py (read-only on the binders; no Havok parsing here, ).
# behbnd: Behaviors\*.hkx, Characters\*.hkx and any .compendium; anibnd: every ...\skeleton.hkx (any case, any ID:
# NR layout 1000000, ER layout 4000000, some binders carry skeleton.hkx + Skeleton.hkx) and any .compendium.
# -RequestFile JSON: {"pairs": [{"character": "c1310", "behbnd": "<abs>", "anibnd": "<abs>"}, ...]}
# Member bytes go to <OutDir>\blobs\<sha256>.bin (deduplicated); the manifest at -Out is keyed by character.
param(
    [Parameter(Mandatory=$true)][string]$RequestFile,
    [Parameter(Mandatory=$true)][string]$OutDir,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $projectRoot 'tools\EldenNR-ComponentReplay\owner_common.ps1')
$request = @{projectRoot = $projectRoot}; Binder-Library
$blobs = Join-Path $OutDir 'blobs'
New-Item -ItemType Directory -Force $blobs | Out-Null
$sha = [Security.Cryptography.SHA256]::Create()

function Save-Member($file) {
    $bytes = [byte[]]$file.Bytes
    $hash = [Convert]::ToHexString($sha.ComputeHash($bytes)).ToLowerInvariant()
    $path = Join-Path $blobs "$hash.bin"
    if (-not (Test-Path -LiteralPath $path)) { [IO.File]::WriteAllBytes($path, $bytes) }
    return [ordered]@{ member = [string]$file.Name; id = [int]$file.ID; sha256 = $hash; file = $path }
}

$result = [ordered]@{}
foreach ($pair in (Get-Content -LiteralPath $RequestFile -Raw -Encoding utf8 | ConvertFrom-Json).pairs) {
    $entry = [ordered]@{ behbnd = [string]$pair.behbnd; anibnd = [string]$pair.anibnd }
    try {
        $beh = [Collections.Generic.List[object]]::new()
        foreach ($file in [SoulsFormats.BND4]::Read([string]$pair.behbnd).Files) {
            if ($file.Name -match '\\(Behaviors|Characters)\\[^\\]+\.hkx$' -or $file.Name -match '\.compendium$') { $beh.Add((Save-Member $file)) }
        }
        $ani = [Collections.Generic.List[object]]::new()
        foreach ($file in [SoulsFormats.BND4]::Read([string]$pair.anibnd).Files) {
            if ($file.Name -match '\\skeleton\.hkx$' -or $file.Name -match '\.compendium$') { $ani.Add((Save-Member $file)) }
        }
        $entry.behMembers = @($beh); $entry.aniMembers = @($ani)
    } catch {
        $entry.error = $_.Exception.Message
    }
    $result[[string]$pair.character] = $entry
}
[IO.File]::WriteAllText($Out, ($result | ConvertTo-Json -Depth 6), [Text.UTF8Encoding]::new($false))
