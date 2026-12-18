[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$ComponentRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$PlanPath,
    [string]$OwnerPath = 'regulation.bin',
    [string]$CacheSeedSource,
    [string]$CacheSeedExpectedSha256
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
function Get-Sha256Text([string]$Text) {
    $bytes = [Text.Encoding]::UTF8.GetBytes($Text)
    return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
}

$project = [System.IO.Path]::GetFullPath($ProjectRoot)
$component = [System.IO.Path]::GetFullPath($ComponentRoot)
$targetOverlay = Resolve-OverlayRoot $TargetRoot
$output = [System.IO.Path]::GetFullPath($OutputRoot)
$relativeOwner = $OwnerPath.Replace('/', [System.IO.Path]::DirectorySeparatorChar).TrimStart('\')
$destination = Join-Path $output $relativeOwner
$current = if (Test-Path -LiteralPath $destination -PathType Leaf) { $destination } else { Join-Path $targetOverlay $relativeOwner }
if (-not (Test-Path -LiteralPath $current -PathType Leaf)) {
    throw "Regulation owner is missing from both composed output and target: $OwnerPath"
}

$planFile = Resolve-From $PlanPath $component
if (-not (Test-Path -LiteralPath $planFile -PathType Leaf)) { throw "Regulation plan is missing: $planFile" }
$cli = Join-Path $project 'tools\Nightreign-Regulation-CLI\nr-regulation.cmd'
$schemaDirectory = Join-Path $project 'tools\Nightreign-Regulation-CLI\dist\win-x64\schemas\NR\Defs'
if (-not (Test-Path -LiteralPath $cli -PathType Leaf)) { throw "Nightreign Regulation CLI is missing: $cli" }
if (-not (Test-Path -LiteralPath $schemaDirectory -PathType Container)) { throw "Nightreign PARAM schema is missing: $schemaDirectory" }

$plan = Get-Content -LiteralPath $planFile -Raw -Encoding UTF8 | ConvertFrom-Json -Depth 100
if ([int]$plan.schemaVersion -ne 2) { throw "Unsupported regulation plan schema: $planFile" }
$plan.expectedInputSha256 = (Get-FileHash -LiteralPath $current -Algorithm SHA256).Hash.ToLowerInvariant()
$donorPaths = [Collections.Generic.List[string]]::new()
foreach ($operation in @($plan.operations)) {
    $property = $operation.PSObject.Properties['sourceRegulation']
    if ($null -eq $property -or [string]::IsNullOrWhiteSpace([string]$property.Value)) { continue }
    $declared = [string]$property.Value
    if ([System.IO.Path]::IsPathFullyQualified($declared)) {
        $resolved = [System.IO.Path]::GetFullPath($declared)
    }
    else {
        $componentCandidate = Resolve-From $declared $component
        $planCandidate = Resolve-From $declared (Split-Path $planFile -Parent)
        $resolved = if (Test-Path -LiteralPath $componentCandidate -PathType Leaf) { $componentCandidate } else { $planCandidate }
    }
    if (-not (Test-Path -LiteralPath $resolved -PathType Leaf)) { throw "Regulation donor is missing: $declared" }
    $property.Value = $resolved
    $donorPaths.Add($resolved)
}

$engineBinary = Join-Path $project 'tools\Nightreign-Regulation-CLI\dist\win-x64\nr-regulation.exe'
if (-not (Test-Path -LiteralPath $engineBinary -PathType Leaf)) { throw "Nightreign Regulation engine is missing: $engineBinary" }
$schemaFingerprint = @(
    Get-ChildItem -LiteralPath $schemaDirectory -File -Recurse | Sort-Object FullName | ForEach-Object {
        [ordered]@{
            path = [IO.Path]::GetRelativePath($schemaDirectory, $_.FullName).Replace('\', '/')
            sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    }
)
$cacheDescriptor = [ordered]@{
    schemaVersion = 1
    adapterSha256 = (Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant()
    planSha256 = (Get-FileHash -LiteralPath $planFile -Algorithm SHA256).Hash.ToLowerInvariant()
    currentSha256 = $plan.expectedInputSha256
    engineSha256 = (Get-FileHash -LiteralPath $engineBinary -Algorithm SHA256).Hash.ToLowerInvariant()
    donors = @($donorPaths | Sort-Object -Unique | ForEach-Object { [ordered]@{ path = $_; sha256 = (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() } })
    schemas = $schemaFingerprint
}
$cacheKey = Get-Sha256Text ($cacheDescriptor | ConvertTo-Json -Depth 20 -Compress)
$cacheEntry = Join-Path $project "cache\EldenNR-ComponentReplay\semantic-regulation\$cacheKey"
$cacheFile = Join-Path $cacheEntry 'regulation.bin'
$cacheManifest = Join-Path $cacheEntry 'cache-entry.json'
if ((Test-Path -LiteralPath $cacheFile -PathType Leaf) -and (Test-Path -LiteralPath $cacheManifest -PathType Leaf)) {
    $cached = Get-Content -LiteralPath $cacheManifest -Raw -Encoding UTF8 | ConvertFrom-Json
    $cachedHash = (Get-FileHash -LiteralPath $cacheFile -Algorithm SHA256).Hash.ToLowerInvariant()
    if ([string]$cached.status -eq 'PASS' -and [string]$cached.cacheKey -eq $cacheKey -and [string]$cached.outputSha256 -eq $cachedHash) {
        [IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
        [IO.File]::Copy($cacheFile, $destination, $true)
        [pscustomobject]@{ status='CACHE_HIT'; adapter='Nightreign-Regulation-CLI.apply'; owner=$OwnerPath.Replace('\','/'); input=$current; output=$destination; sha256=$cachedHash; cacheKey=$cacheKey } | ConvertTo-Json -Compress
        return
    }
}
if (-not [string]::IsNullOrWhiteSpace($CacheSeedSource)) {
    $seed = [IO.Path]::GetFullPath($CacheSeedSource)
    if (-not (Test-Path -LiteralPath $seed -PathType Leaf)) { throw "Regulation cache seed is missing: $seed" }
    if ($CacheSeedExpectedSha256 -notmatch '^[0-9a-fA-F]{64}$') { throw 'Regulation cache seeding requires an exact expected SHA-256.' }
    $seedHash = (Get-FileHash -LiteralPath $seed -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($seedHash -ne $CacheSeedExpectedSha256.ToLowerInvariant()) { throw "Regulation cache seed hash mismatch: $seedHash" }
    [IO.Directory]::CreateDirectory($cacheEntry) | Out-Null
    [IO.File]::Copy($seed, $cacheFile, $true)
    $seedRecord = [ordered]@{ schemaVersion=1; status='PASS'; cacheKey=$cacheKey; outputSha256=$seedHash; descriptor=$cacheDescriptor; seededAtUtc=[DateTimeOffset]::UtcNow.ToString('o') }
    [IO.File]::WriteAllText($cacheManifest, ($seedRecord | ConvertTo-Json -Depth 30) + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))
    [IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
    [IO.File]::Copy($seed, $destination, $true)
    [pscustomobject]@{ status='CACHE_SEEDED'; adapter='Nightreign-Regulation-CLI.apply'; owner=$OwnerPath.Replace('\','/'); output=$destination; sha256=$seedHash; cacheKey=$cacheKey } | ConvertTo-Json -Compress
    return
}

$runId = [Guid]::NewGuid().ToString('N')
$runRoot = Join-Path $output ".replay-work\regulation-$runId"
[System.IO.Directory]::CreateDirectory($runRoot) | Out-Null
[System.IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
$runtimePlan = Join-Path $runRoot 'plan.json'
$report = Join-Path $runRoot 'report.json'
$temporaryOutput = "$destination.replay-$runId.tmp"
[System.IO.File]::WriteAllText($runtimePlan, ($plan | ConvertTo-Json -Depth 100) + [Environment]::NewLine, [System.Text.UTF8Encoding]::new($false))

try {
    & $cli apply --input $current --output $temporaryOutput --config $runtimePlan --schema-dir $schemaDirectory --report $report --force
    if ($LASTEXITCODE -ne 0) { throw "Regulation semantic replay failed with exit code $LASTEXITCODE. Report: $report" }
    if (-not (Test-Path -LiteralPath $temporaryOutput -PathType Leaf)) { throw "Regulation replay did not create its output: $temporaryOutput" }
    [System.IO.File]::Move($temporaryOutput, $destination, $true)
}
finally {
    if (Test-Path -LiteralPath $temporaryOutput -PathType Leaf) { Remove-Item -LiteralPath $temporaryOutput -Force }
}

$outputHash = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.Directory]::CreateDirectory($cacheEntry) | Out-Null
$cacheTemporary = Join-Path $cacheEntry ('.regulation-' + [Guid]::NewGuid().ToString('N') + '.tmp')
[IO.File]::Copy($destination, $cacheTemporary, $true)
[IO.File]::Move($cacheTemporary, $cacheFile, $true)
$cacheRecord = [ordered]@{ schemaVersion=1; status='PASS'; cacheKey=$cacheKey; outputSha256=$outputHash; descriptor=$cacheDescriptor; createdAtUtc=[DateTimeOffset]::UtcNow.ToString('o') }
[IO.File]::WriteAllText($cacheManifest, ($cacheRecord | ConvertTo-Json -Depth 30) + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))

[pscustomobject]@{
    status = 'CACHE_MISS_BUILT'
    adapter = 'Nightreign-Regulation-CLI.apply'
    owner = $OwnerPath.Replace('\', '/')
    input = $current
    output = $destination
    sha256 = $outputHash
    cacheKey = $cacheKey
    report = $report
} | ConvertTo-Json -Compress
