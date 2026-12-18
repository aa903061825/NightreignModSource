[CmdletBinding()]
param(
    [switch]$Publish
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = [System.IO.Path]::GetFullPath($PSScriptRoot)
$project = Join-Path $root 'src\Nightreign.Regulation.Cli\Nightreign.Regulation.Cli.csproj'
$localDotNet = Join-Path $root 'deps\dotnet\dotnet.exe'
$dotnet = if (Test-Path -LiteralPath $localDotNet -PathType Leaf) {
    $localDotNet
}
else {
    (Get-Command dotnet -ErrorAction Stop).Source
}

$sdkVersion = (& $dotnet --version).Trim()
if ($sdkVersion -notmatch '^10\.') {
    throw "Smithbox 2.2.4 targets .NET 10; found SDK $sdkVersion at $dotnet"
}

$commit = (& git -C (Join-Path $root 'upstream\Smithbox') rev-parse HEAD).Trim()
$expectedCommit = '1b46d2c9f82d1c3635ff7c12c526e05a8ba4208f'
if ($commit -ne $expectedCommit) {
    throw "Smithbox checkout mismatch: $commit != $expectedCommit"
}
$gitStatus = @(& git -C (Join-Path $root 'upstream\Smithbox') status --porcelain)
if ($gitStatus.Count -ne 0) {
    throw "Smithbox checkout has worktree changes: $($gitStatus -join '; ')"
}

& $dotnet clean $project -c Release --nologo
if ($LASTEXITCODE -ne 0) { throw "dotnet clean failed with exit code $LASTEXITCODE" }
& $dotnet build $project -c Release --nologo
if ($LASTEXITCODE -ne 0) { throw "dotnet build failed with exit code $LASTEXITCODE" }
$zstdAssembly = Join-Path $root 'src\Nightreign.Regulation.Cli\bin\Release\net10.0\ZstdNet.dll'
$zstdVersion = (Get-Item -LiteralPath $zstdAssembly).VersionInfo.FileVersion
if ($zstdVersion -ne '1.4.5.0') {
    throw "Nightreign-compatible ZstdNet pin not applied: expected 1.4.5.0, found $zstdVersion"
}
$assetsPath = Join-Path $root 'src\Nightreign.Regulation.Cli\obj\project.assets.json'
$assets = Get-Content -LiteralPath $assetsPath -Raw -Encoding UTF8 | ConvertFrom-Json
$zstdPackageRoots = @(
    $assets.packageFolders.PSObject.Properties.Name |
        ForEach-Object { Join-Path $_ 'zstdnet\1.4.5' } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Container } |
        Sort-Object -Unique
)
if ($zstdPackageRoots.Count -ne 1) {
    throw "Expected exactly one resolved ZstdNet 1.4.5 package root; found $($zstdPackageRoots.Count)."
}
$zstdPackageRoot = $zstdPackageRoots[0]

if (-not $Publish) {
    Write-Host "Clean Release build passed with .NET SDK $sdkVersion."
    exit 0
}

$dist = [System.IO.Path]::GetFullPath((Join-Path $root 'dist\win-x64'))
$allowedDistParent = [System.IO.Path]::GetFullPath((Join-Path $root 'dist')).TrimEnd('\') + '\'
if (-not ($dist + '\').StartsWith($allowedDistParent, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to replace publish output outside $allowedDistParent"
}
if (Test-Path -LiteralPath $dist) {
    Remove-Item -LiteralPath $dist -Recurse -Force
}

& $dotnet publish $project -c Release -r win-x64 --self-contained true --nologo `
    -p:PublishSingleFile=true `
    -p:IncludeNativeLibrariesForSelfExtract=true `
    -p:PublishTrimmed=false `
    -p:DebugType=None `
    -o $dist
if ($LASTEXITCODE -ne 0) { throw "dotnet publish failed with exit code $LASTEXITCODE" }

$zstdNative = Join-Path $zstdPackageRoot 'build\x64\libzstd.dll'
if (-not (Test-Path -LiteralPath $zstdNative -PathType Leaf)) {
    throw "Missing ZstdNet 1.4.5 x64 native library: $zstdNative"
}
# ZstdNet 1.4.5 uses a direct libzstd P/Invoke name. Single-file extraction keeps
# the NuGet architecture subdirectory, so place the exact x64 package binary next
# to the stable win-x64 entry point where Windows native resolution can find it.
Copy-Item -LiteralPath $zstdNative -Destination (Join-Path $dist 'libzstd.dll') -Force

$schemasSource = Join-Path $root 'upstream\Smithbox\src\Smithbox.Data\Assets\PARAM\NR\Defs'
$schemasTarget = Join-Path $dist 'schemas\NR\Defs'
New-Item -ItemType Directory -Path $schemasTarget -Force | Out-Null
Copy-Item -Path (Join-Path $schemasSource '*') -Destination $schemasTarget -Recurse -Force

$licenses = Join-Path $dist 'licenses'
New-Item -ItemType Directory -Path $licenses -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination (Join-Path $dist 'LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $root 'THIRD-PARTY-NOTICES.md') -Destination $dist -Force
Copy-Item -LiteralPath (Join-Path $root 'USAGE.md') -Destination $dist -Force
Copy-Item -LiteralPath (Join-Path $root 'upstream\Smithbox\LICENSE') -Destination (Join-Path $licenses 'Smithbox-MIT.txt') -Force
$zstdLicense = Join-Path $zstdPackageRoot 'lib\LICENSE'
if (-not (Test-Path -LiteralPath $zstdLicense -PathType Leaf)) {
    throw "Missing ZstdNet 1.4.5 package license: $zstdLicense"
}
Copy-Item -LiteralPath $zstdLicense -Destination (Join-Path $licenses 'ZstdNet-1.4.5-BSD.txt') -Force

$files = @(
    Get-ChildItem -LiteralPath $dist -Recurse -File |
        Where-Object { $_.Name -ne 'manifest.json' } |
        Sort-Object FullName |
        ForEach-Object {
            [ordered]@{
                path = $_.FullName.Substring($dist.Length + 1).Replace('\', '/')
                length = $_.Length
                sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash.ToLowerInvariant()
            }
        }
)
$manifest = [ordered]@{
    schemaVersion = 1
    toolVersion = '0.3.0'
    builtAt = [DateTimeOffset]::Now.ToString('o')
    sdkVersion = $sdkVersion
    runtimeIdentifier = 'win-x64'
    selfContained = $true
    smithboxRepository = 'https://github.com/vawser/Smithbox'
    smithboxTag = '2.2.4'
    smithboxCommit = $commit
    zstdNetVersion = $zstdVersion
    zstdCompatibilityBasis = 'Byte-identical reproduction of immutable GAMEPLAY_PASS DCX_ZSTD stream; Smithbox 2.2.4 ZstdNet 1.5.7 no-op failed gameplay.'
    files = $files
}
$utf8NoBom = [System.Text.UTF8Encoding]::new($false)
[System.IO.File]::WriteAllText(
    (Join-Path $dist 'manifest.json'),
    ($manifest | ConvertTo-Json -Depth 6) + [Environment]::NewLine,
    $utf8NoBom)

Write-Host "Published self-contained CLI: $(Join-Path $dist 'nr-regulation.exe')"
