[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$ComponentRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$ProviderPath,
    [Parameter(Mandatory)][string]$EventIds,
    [string]$ExpectedBaseSha256,
    [string]$ExpectedProviderSha256,
    [string]$OwnerPath = 'event/common.emevd.dcx'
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
    if ([System.IO.Path]::IsPathFullyQualified($Path)) { return [System.IO.Path]::GetFullPath($Path) }
    return [System.IO.Path]::GetFullPath((Join-Path $Base $Path))
}
function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Copy-UnlessSame([string]$Source,[string]$Destination) {
    $sourceFull = [System.IO.Path]::GetFullPath($Source)
    $destinationFull = [System.IO.Path]::GetFullPath($Destination)
    if (-not $sourceFull.Equals($destinationFull,[System.StringComparison]::OrdinalIgnoreCase)) {
        [System.IO.File]::Copy($sourceFull,$destinationFull,$true)
    }
}

$project = [System.IO.Path]::GetFullPath($ProjectRoot)
$component = [System.IO.Path]::GetFullPath($ComponentRoot)
$targetOverlay = Resolve-OverlayRoot $TargetRoot
$output = [System.IO.Path]::GetFullPath($OutputRoot)
$ownerNative = $OwnerPath.Replace('/', [System.IO.Path]::DirectorySeparatorChar).TrimStart('\')
$destination = Join-Path $output $ownerNative
$current = if (Test-Path -LiteralPath $destination -PathType Leaf) { $destination } else { Join-Path $targetOverlay $ownerNative }
$provider = Resolve-From $ProviderPath $component
$tool = Join-Path $project 'tools\EldenNR-FiveHero-ComponentKit\EmevdThreeWay\bin\Release\net8.0\EmevdThreeWay.exe'
foreach ($required in @($current, $provider, $tool)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) { throw "Required EMEVD replay input is missing: $required" }
}
if ($EventIds -notmatch '^\d+(,\d+)*$') { throw "EventIds must be an exact comma-separated integer list: $EventIds" }
[System.IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
$providerHash = Get-Sha256 $provider
if (-not [string]::IsNullOrWhiteSpace($ExpectedProviderSha256) -and $providerHash -cne $ExpectedProviderSha256.ToLowerInvariant()) {
    throw 'EMEVD provider hash mismatch.'
}
$currentHash = Get-Sha256 $current
if (-not [string]::IsNullOrWhiteSpace($ExpectedProviderSha256) -and $currentHash -ceq $ExpectedProviderSha256.ToLowerInvariant()) {
    Copy-UnlessSame $current $destination
    [pscustomobject]@{status='ALREADY_APPLIED_EXACT';adapter='EmevdThreeWay.add-closure';owner=$OwnerPath.Replace('\','/');eventIds=$EventIds;input=$current;output=$destination;sha256=(Get-Sha256 $destination)} | ConvertTo-Json -Compress
    exit 0
}
if (-not [string]::IsNullOrWhiteSpace($ExpectedBaseSha256) -and $currentHash -ceq $ExpectedBaseSha256.ToLowerInvariant()) {
    Copy-UnlessSame $provider $destination
    [pscustomobject]@{status='APPLIED_EXACT_SOURCE_FAST_PATH';adapter='EmevdThreeWay.add-closure';owner=$OwnerPath.Replace('\','/');eventIds=$EventIds;input=$current;output=$destination;sha256=(Get-Sha256 $destination)} | ConvertTo-Json -Compress
    exit 0
}

$runId = [Guid]::NewGuid().ToString('N')
$runRoot = Join-Path $output ".replay-work\emevd-$runId"
[System.IO.Directory]::CreateDirectory($runRoot) | Out-Null
$report = Join-Path $runRoot 'report.json'
$temporaryOutput = "$destination.replay-$runId.tmp"
try {
    & $tool add-closure $provider $current $EventIds $report $temporaryOutput
    if ($LASTEXITCODE -ne 0) { throw "EMEVD closure merge failed with exit code $LASTEXITCODE. Report: $report" }
    if (-not (Test-Path -LiteralPath $temporaryOutput -PathType Leaf)) { throw "EMEVD closure merge did not create its output." }
    [System.IO.File]::Move($temporaryOutput, $destination, $true)
}
finally {
    if (Test-Path -LiteralPath $temporaryOutput -PathType Leaf) { Remove-Item -LiteralPath $temporaryOutput -Force }
}

[pscustomobject]@{
    status = 'APPLIED'
    adapter = 'EmevdThreeWay.add-closure'
    owner = $OwnerPath.Replace('\', '/')
    eventIds = $EventIds
    input = $current
    output = $destination
    report = $report
} | ConvertTo-Json -Compress
