[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Root,

    [Parameter(Mandatory = $true)]
    [string[]]$TextureName,

    [Parameter(Mandatory = $true)]
    [string]$Report,

    [string[]]$BinderPattern = @('*.partsbnd.dcx', '*.chrbnd.dcx', '*.objbnd.dcx', '*.geombnd.dcx', '*.ffxbnd.dcx', '*.matbinbnd.dcx'),

    [switch]$DirectTpf,

    [switch]$Recurse
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$rootPath = [IO.Path]::GetFullPath($Root)
$reportPath = [IO.Path]::GetFullPath($Report)
if (-not (Test-Path -LiteralPath $rootPath)) {
    throw "Root does not exist: $rootPath"
}

$soulsBin = "$PSScriptRoot/../../tools/BinderMergeTool/bin/Release/net8.0" 
foreach ($dll in Get-ChildItem -LiteralPath $soulsBin -File -Filter '*.dll') {
    try { [Reflection.Assembly]::LoadFrom($dll.FullName) | Out-Null } catch { }
}

$oodlePath = "$PSScriptRoot/../../tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll" 
if (Test-Path -LiteralPath $oodlePath -PathType Leaf) {
    try { [Runtime.InteropServices.NativeLibrary]::Load($oodlePath) | Out-Null } catch { }
}

$wanted = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($name in $TextureName) {
    $normalized = [IO.Path]::GetFileNameWithoutExtension($name.Trim())
    if (-not [string]::IsNullOrWhiteSpace($normalized)) {
        [void]$wanted.Add($normalized)
    }
}
if ($wanted.Count -eq 0) { throw 'At least one non-empty texture name is required.' }

$searchOption = if ($Recurse) { [IO.SearchOption]::AllDirectories } else { [IO.SearchOption]::TopDirectoryOnly }
$foundMatches = [Collections.Generic.List[object]]::new()
$failures = [Collections.Generic.List[object]]::new()
$scannedBinders = 0
$scannedTpfMembers = 0
$scannedDirectTpfs = 0

function Test-Tpf([SoulsFormats.TPF]$Tpf, [string]$OwnerPath, [string]$MemberName, [Nullable[int]]$MemberId, [string]$MemberSha256) {
    $script:scannedTpfMembers++
    foreach ($texture in $Tpf.Textures) {
        $textureName = [IO.Path]::GetFileNameWithoutExtension([string]$texture.Name)
        if ($wanted.Contains($textureName)) {
            $foundMatches.Add([pscustomobject]@{
                ownerPath = $OwnerPath
                memberName = $MemberName
                memberId = $MemberId
                memberSha256 = $MemberSha256
                textureName = [string]$texture.Name
                textureFormat = [int]$texture.Format
                textureFlags = [int]$texture.Flags
                textureLength = $texture.Bytes.Length
                textureSha256 = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($texture.Bytes)).ToLowerInvariant()
                tpfPlatform = [string]$Tpf.Platform
                tpfEncoding = [int]$Tpf.Encoding
                tpfFlag2 = [int]$Tpf.Flag2
            })
        }
    }
}

$binderPaths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($pattern in $BinderPattern) {
    foreach ($path in [IO.Directory]::EnumerateFiles($rootPath, $pattern, $searchOption)) {
        [void]$binderPaths.Add($path)
    }
}

foreach ($path in $binderPaths | Sort-Object) {
    $scannedBinders++
    try {
        $binder = [SoulsFormats.BND4]::Read($path)
        foreach ($file in $binder.Files) {
            $shortName = [IO.Path]::GetFileName([string]$file.Name)
            if ($shortName -notmatch '(?i)\.tpf(\.dcx)?$') { continue }
            try {
                $bytes = [byte[]]$file.Bytes
                $tpf = [SoulsFormats.TPF]::Read($bytes)
                $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
                Test-Tpf $tpf $path ([string]$file.Name) ([Nullable[int]]$file.ID) $sha
            }
            catch {
                $failures.Add([pscustomobject]@{ ownerPath = $path; memberName = [string]$file.Name; error = $_.Exception.Message })
            }
        }
    }
    catch {
        $failures.Add([pscustomobject]@{ ownerPath = $path; memberName = $null; error = $_.Exception.Message })
    }
}

if ($DirectTpf) {
    $directPaths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($pattern in @('*.tpf', '*.tpf.dcx')) {
        foreach ($path in [IO.Directory]::EnumerateFiles($rootPath, $pattern, $searchOption)) {
            [void]$directPaths.Add($path)
        }
    }
    foreach ($path in $directPaths | Sort-Object) {
        $scannedDirectTpfs++
        try {
            $bytes = [IO.File]::ReadAllBytes($path)
            $tpf = [SoulsFormats.TPF]::Read($bytes)
            $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
            Test-Tpf $tpf $path ([IO.Path]::GetFileName($path)) $null $sha
        }
        catch {
            $failures.Add([pscustomobject]@{ ownerPath = $path; memberName = [IO.Path]::GetFileName($path); error = $_.Exception.Message })
        }
    }
}

$result = [pscustomobject]@{
    schema = 'EldenNR.TpfTextureLocator.v1'
    root = $rootPath
    requestedTextureNames = @($wanted.GetEnumerator() | ForEach-Object { [string]$_ } | Sort-Object)
    scannedBinders = $scannedBinders
    scannedTpfMembers = $scannedTpfMembers
    scannedDirectTpfs = $scannedDirectTpfs
    matchCount = $foundMatches.Count
    matches = @($foundMatches | ForEach-Object { [pscustomobject]$_ })
    failureCount = $failures.Count
    failures = @($failures | ForEach-Object { [pscustomobject]$_ })
}
$parent = Split-Path -Parent $reportPath
if ($parent) { New-Item -ItemType Directory -Path $parent -Force | Out-Null }
[IO.File]::WriteAllText($reportPath, ($result | ConvertTo-Json -Depth 10) + [Environment]::NewLine, [Text.UTF8Encoding]::new($false))
Write-Output "TPF_TEXTURE_LOCATOR|Binders=$scannedBinders|TpfMembers=$scannedTpfMembers|DirectTpfs=$scannedDirectTpfs|Matches=$($foundMatches.Count)|Failures=$($failures.Count)|Report=$reportPath"
if ($foundMatches.Count -gt 0) {
    $foundMatches | ForEach-Object { Write-Output ("MATCH|{0}|{1}|{2}|{3}" -f $_.ownerPath, $_.memberName, $_.textureName, $_.textureSha256) }
}
