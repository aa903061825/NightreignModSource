[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$ComponentRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$ConfigPath,
    [string]$OwnerPath = 'regulation.bin'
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

$project = [System.IO.Path]::GetFullPath($ProjectRoot)
$component = [System.IO.Path]::GetFullPath($ComponentRoot)
$targetOverlay = Resolve-OverlayRoot $TargetRoot
$output = [System.IO.Path]::GetFullPath($OutputRoot)
$relativeOwner = $OwnerPath.Replace('/', [System.IO.Path]::DirectorySeparatorChar).TrimStart('\')
$destination = Join-Path $output $relativeOwner
$current = if (Test-Path -LiteralPath $destination -PathType Leaf) {
    $destination
}
else {
    Join-Path $targetOverlay $relativeOwner
}
if (-not (Test-Path -LiteralPath $current -PathType Leaf)) {
    throw "PARAM owner is missing from both composed output and target: $OwnerPath"
}

$templatePath = Resolve-From $ConfigPath $component
if (-not (Test-Path -LiteralPath $templatePath -PathType Leaf)) {
    throw "PatchParamCells template is missing: $templatePath"
}
$tool = Join-Path $project 'tools\PatchParamCells\bin\Release\net8.0\PatchParamCells.exe'
if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
    throw "PatchParamCells tool is missing: $tool"
}

$runId = [Guid]::NewGuid().ToString('N')
$runRoot = Join-Path $output ".replay-work\patch-param-$runId"
[System.IO.Directory]::CreateDirectory($runRoot) | Out-Null
[System.IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
$temporaryOutput = "$destination.replay-$runId.tmp"
$runtimeConfig = Join-Path $runRoot 'config.json'
$report = Join-Path $runRoot 'report.json'

$config = Get-Content -LiteralPath $templatePath -Raw -Encoding UTF8 | ConvertFrom-Json -Depth 100
$config.input = [System.IO.Path]::GetFullPath($current)
$config.output = $temporaryOutput
$config.paramdefDir = Join-Path $project 'tools\Nightreign-Regulation-CLI\dist\win-x64\schemas\NR\Defs'
$config | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $runtimeConfig -Encoding UTF8

try {
    & $tool $runtimeConfig $report
    if ($LASTEXITCODE -ne 0) {
        throw "PatchParamCells failed with exit code $LASTEXITCODE. Report: $report"
    }
    if (-not (Test-Path -LiteralPath $temporaryOutput -PathType Leaf)) {
        throw "PatchParamCells did not create its declared output: $temporaryOutput"
    }
    [System.IO.File]::Move($temporaryOutput, $destination, $true)
}
finally {
    if (Test-Path -LiteralPath $temporaryOutput -PathType Leaf) {
        Remove-Item -LiteralPath $temporaryOutput -Force
    }
}

[pscustomobject]@{
    status = 'APPLIED'
    adapter = 'PatchParamCells'
    owner = $OwnerPath.Replace('\', '/')
    input = $current
    output = $destination
    report = $report
} | ConvertTo-Json -Compress

