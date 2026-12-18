[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$ComponentRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$DescriptorPath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Resolve-OverlayRoot([string]$Root) {
    $full = [System.IO.Path]::GetFullPath($Root)
    $overlay = Join-Path $full 'overlay'
    if (Test-Path -LiteralPath $overlay -PathType Container) { return $overlay }
    return $full
}

function Resolve-From([string]$Path, [string]$Base) {
    if ([System.IO.Path]::IsPathFullyQualified($Path)) {
        return [System.IO.Path]::GetFullPath($Path)
    }
    return [System.IO.Path]::GetFullPath((Join-Path $Base $Path))
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToUpperInvariant()
}

function Get-OwnerFromDeclaredCurrent([string]$Path) {
    $normalized = $Path.Replace('\', '/')
    $marker = '/overlay/'
    $index = $normalized.IndexOf($marker, [System.StringComparison]::OrdinalIgnoreCase)
    if ($index -ge 0) { return $normalized.Substring($index + $marker.Length) }
    $msgIndex = $normalized.IndexOf('msg/', [System.StringComparison]::OrdinalIgnoreCase)
    if ($msgIndex -ge 0) { return $normalized.Substring($msgIndex) }
    throw "Cannot infer an overlay owner from descriptor current path: $Path"
}

$project = [System.IO.Path]::GetFullPath($ProjectRoot)
$component = [System.IO.Path]::GetFullPath($ComponentRoot)
$targetOverlay = Resolve-OverlayRoot $TargetRoot
$output = [System.IO.Path]::GetFullPath($OutputRoot)
$descriptorFile = Resolve-From $DescriptorPath $component
if (-not (Test-Path -LiteralPath $descriptorFile -PathType Leaf)) {
    throw "FMG replay descriptor is missing: $descriptorFile"
}
$descriptor = Get-Content -LiteralPath $descriptorFile -Raw -Encoding UTF8 | ConvertFrom-Json -Depth 100
if ([int]$descriptor.schemaVersion -ne 1 -or [string]$descriptor.mode -ne 'selectedmerge') {
    throw "Unsupported FMG replay descriptor: $descriptorFile"
}
$tool = Resolve-From ([string]$descriptor.tool) $project
if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
    throw "FmgThreeWay tool is missing: $tool"
}

$results = [System.Collections.Generic.List[object]]::new()
foreach ($language in @($descriptor.languages)) {
    $name = [string]$language.language
    $base = Resolve-From ([string]$language.base) $project
    $modBase = if ($language.PSObject.Properties['modRowCarrierBase'] -and [string]$language.modRowCarrierBase -eq 'project') { $project } else { $component }
    $manifestBase = if ($language.PSObject.Properties['selectedManifestBase'] -and [string]$language.selectedManifestBase -eq 'project') { $project } else { $component }
    $mod = Resolve-From ([string]$language.modRowCarrier) $modBase
    $manifestPath = Resolve-From ([string]$language.selectedManifest) $manifestBase
    foreach ($required in @($base, $mod, $manifestPath)) {
        if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
            throw "Required FMG replay input is missing for '$name': $required"
        }
    }

    $owner = Get-OwnerFromDeclaredCurrent ([string]$language.current)
    $ownerNative = $owner.Replace('/', [System.IO.Path]::DirectorySeparatorChar)
    $destination = Join-Path $output $ownerNative
    $current = if (Test-Path -LiteralPath $destination -PathType Leaf) {
        $destination
    }
    else {
        Join-Path $targetOverlay $ownerNative
    }
    if (-not (Test-Path -LiteralPath $current -PathType Leaf)) {
        if ([bool](Get-Member -InputObject $language -Name 'useBaseWhenOwnerMissing' -MemberType NoteProperty) -and [bool]$language.useBaseWhenOwnerMissing) {
            $current = $base
        }
        else {
            throw "FMG owner is missing from both composed output and target: $owner"
        }
    }

    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json -Depth 100
    $baseHash = Get-Sha256 $base
    $modHash = Get-Sha256 $mod
    if ($baseHash -ne ([string]$manifest.ExpectedBaseSha256).ToUpperInvariant()) {
        throw "FMG base hash mismatch for '$name'."
    }
    if ($modHash -ne ([string]$manifest.ExpectedModSha256).ToUpperInvariant()) {
        throw "FMG row-carrier hash mismatch for '$name'."
    }
    # The selected-merge tool still performs the row-level three-way conflict
    # check.  Only its whole-current-file lock is rebound to the actual layer so
    # unrelated rows from earlier components may pass through unchanged.
    $manifest.ExpectedCurrentSha256 = Get-Sha256 $current

    $runId = [Guid]::NewGuid().ToString('N')
    $runRoot = Join-Path $output ".replay-work\fmg-$name-$runId"
    [System.IO.Directory]::CreateDirectory($runRoot) | Out-Null
    [System.IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
    $runtimeManifest = Join-Path $runRoot 'selected-rows.json'
    $report = Join-Path $runRoot 'report.json'
    $temporaryOutput = "$destination.replay-$runId.tmp"
    $manifest | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $runtimeManifest -Encoding UTF8

    try {
        & $tool selectedmerge $base $mod $current $runtimeManifest $report $temporaryOutput
        if ($LASTEXITCODE -ne 0) {
            throw "FmgThreeWay selected merge failed for '$name' with exit code $LASTEXITCODE. Report: $report"
        }
        if (-not (Test-Path -LiteralPath $temporaryOutput -PathType Leaf)) {
            throw "FmgThreeWay did not create its declared output for '$name'."
        }
        [System.IO.File]::Move($temporaryOutput, $destination, $true)
    }
    finally {
        if (Test-Path -LiteralPath $temporaryOutput -PathType Leaf) {
            Remove-Item -LiteralPath $temporaryOutput -Force
        }
    }
    $results.Add([pscustomobject]@{
        language = $name
        owner = $owner
        input = $current
        output = $destination
        report = $report
    })
}

[pscustomobject]@{
    status = 'APPLIED'
    adapter = 'FmgThreeWay.selectedmerge'
    languages = @($results)
} | ConvertTo-Json -Depth 20 -Compress
