[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$BaseBinder,
    [Parameter(Mandatory)][string]$AcceptedBinder,
    [Parameter(Mandatory)][string]$BaseSha256,
    [Parameter(Mandatory)][string]$AcceptedSha256,
    [string]$OwnerPath = 'chr/c0000.anibnd.dcx'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

function Resolve-OverlayRoot([string]$Root) {
    $full = [IO.Path]::GetFullPath($Root)
    $overlay = Join-Path $full 'overlay'
    if (Test-Path -LiteralPath $overlay -PathType Container) { return $overlay }
    return $full
}
function Need-File([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf) -or (Get-Item -LiteralPath $Path).Length -le 0) {
        throw "Required TAE replay input is missing or empty: $Path"
    }
}
function Hash([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Copy-UnlessSame([string]$Source,[string]$Destination) {
    $sourceFull = [IO.Path]::GetFullPath($Source)
    $destinationFull = [IO.Path]::GetFullPath($Destination)
    if (-not $sourceFull.Equals($destinationFull,[StringComparison]::OrdinalIgnoreCase)) {
        [IO.File]::Copy($sourceFull,$destinationFull,$true)
    }
}
function Invoke-BinderTool([object[]]$Arguments,[string]$Label) {
    & $script:BinderTool @Arguments | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$Label failed with exit code $LASTEXITCODE" }
}
function Time-Bits([object]$Value) {
    return [BitConverter]::SingleToInt32Bits([single]$Value)
}
function Group-Signature([object]$Group) {
    if ($null -eq $Group) { return '<none>' }
    $data = $Group.GroupData
    return '{0}|{1}|{2}|{3}|{4}|{5}|{6}' -f [int]$Group.GroupType,[string]$data.DataType,[string]$data.CutsceneEntityType,[int]$data.CutsceneEntityIDPart1,[int]$data.CutsceneEntityIDPart2,[int]$data.Area,[int]$data.Block
}
function MiniHeader-Signature([object]$Animation) {
    if ($null -eq $Animation.MiniHeader) { return '<none>' }
    return '{0}|{1}' -f $Animation.MiniHeader.GetType().FullName,(@($Animation.MiniHeader.PSObject.Properties | Sort-Object Name | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ';')
}
function Animation-Signature([object]$Tae,[AllowNull()][object]$Animation) {
    if ($null -eq $Animation) { return '<absent>' }
    $groups = @($Animation.EventGroups)
    $events = @(
        foreach ($event in @($Animation.Events)) {
            $groupIndex = if ($null -eq $event.Group) { -1 } else { [Array]::IndexOf($groups, $event.Group) }
            $bytes = [byte[]]$event.GetParameterBytes([bool]$Tae.BigEndian)
            [ordered]@{
                type = [int]$event.Type
                startBits = Time-Bits $event.StartTime
                endBits = Time-Bits $event.EndTime
                unk04 = [int]$event.Unk04
                groupIndex = $groupIndex
                group = Group-Signature $event.Group
                parameters = [Convert]::ToHexString($bytes)
            }
        }
    )
    return ([ordered]@{
        id = [long]$Animation.ID
        file = [string]$Animation.AnimFileName
        mini = MiniHeader-Signature $Animation
        groups = @($groups | ForEach-Object { Group-Signature $_ })
        events = $events
    } | ConvertTo-Json -Depth 20 -Compress)
}
function Get-Animations([object]$Tae,[long]$Id) {
    return @($Tae.Animations | Where-Object { [long]$_.ID -eq $Id })
}
function Clone-Animation([object]$SourceTae,[object]$SourceAnimation) {
    $clone = [SoulsFormats.TAE+Animation]::new([long]$SourceAnimation.ID,$SourceAnimation.MiniHeader.GetClone(),[string]$SourceAnimation.AnimFileName)
    $groupMap = [Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance)
    foreach ($group in @($SourceAnimation.EventGroups)) {
        $copy = $group.GetClone()
        $clone.EventGroups.Add($copy)
        $groupMap.Add($group,$copy)
    }
    foreach ($event in @($SourceAnimation.Events)) {
        $copy = $event.GetClone([bool]$SourceTae.BigEndian)
        if ($null -ne $event.Group) {
            if (-not $groupMap.ContainsKey($event.Group)) { throw "TAE event group clone failed for animation $($SourceAnimation.ID)" }
            $copy.Group = $groupMap[$event.Group]
        }
        else { $copy.Group = $null }
        $clone.Events.Add($copy)
    }
    return $clone
}
function Replace-Animation([object]$TargetTae,[AllowNull()][object]$Current,[AllowNull()][object]$Accepted,[object]$AcceptedTae) {
    if ($null -eq $Accepted) {
        if ($null -ne $Current) { [void]$TargetTae.Animations.Remove($Current) }
        return
    }
    $clone = Clone-Animation $AcceptedTae $Accepted
    if ($null -ne $Current) {
        $index = $TargetTae.Animations.IndexOf($Current)
        if ($index -lt 0) { throw "Target animation index disappeared: $($Accepted.ID)" }
        $TargetTae.Animations[$index] = $clone
        return
    }
    $insert = 0
    while ($insert -lt $TargetTae.Animations.Count -and [long]$TargetTae.Animations[$insert].ID -lt [long]$clone.ID) { $insert++ }
    $TargetTae.Animations.Insert($insert,$clone)
}

$project = [IO.Path]::GetFullPath($ProjectRoot)
$targetOverlay = Resolve-OverlayRoot $TargetRoot
$output = [IO.Path]::GetFullPath($OutputRoot)
$base = [IO.Path]::GetFullPath($BaseBinder)
$accepted = [IO.Path]::GetFullPath($AcceptedBinder)
$ownerNative = $OwnerPath.Replace('/',[IO.Path]::DirectorySeparatorChar).TrimStart('\')
$destination = Join-Path $output $ownerNative
$current = if (Test-Path -LiteralPath $destination -PathType Leaf) { $destination } else { Join-Path $targetOverlay $ownerNative }
$script:BinderTool = Join-Path $project 'tools\BinderMergeTool\bin\Release\net8.0\BinderMergeTool.exe'
foreach ($path in @($base,$accepted,$current,$script:BinderTool)) { Need-File $path }
if ((Hash $base) -cne $BaseSha256.ToLowerInvariant()) { throw 'TAE Source Base Binder hash mismatch.' }
if ((Hash $accepted) -cne $AcceptedSha256.ToLowerInvariant()) { throw 'TAE accepted Binder hash mismatch.' }

[IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
$currentHash = Hash $current
if ($currentHash -ceq $AcceptedSha256.ToLowerInvariant()) {
    Copy-UnlessSame $current $destination
    [pscustomobject]@{status='ALREADY_APPLIED';adapter='TAE action three-way';owner=$OwnerPath;output=$destination;sha256=(Hash $destination)} | ConvertTo-Json -Compress
    exit 0
}
if ($currentHash -ceq $BaseSha256.ToLowerInvariant()) {
    Copy-UnlessSame $accepted $destination
    [pscustomobject]@{status='APPLIED_EXACT_SOURCE_FAST_PATH';adapter='TAE action three-way';owner=$OwnerPath;output=$destination;sha256=(Hash $destination)} | ConvertTo-Json -Compress
    exit 0
}

$soulsBin = Split-Path $script:BinderTool -Parent
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $soulsBin 'oo2core_9_win64.dll'))
Add-Type -Path (Join-Path $soulsBin 'SoulsFormats.dll')

$runRoot = Join-Path $output ('.replay-work\malenia-tae-' + [Guid]::NewGuid().ToString('N'))
$baseDir = Join-Path $runRoot 'base'
$acceptedDir = Join-Path $runRoot 'accepted'
$targetDir = Join-Path $runRoot 'target'
$patchedDir = Join-Path $runRoot 'patched'
$readbackDir = Join-Path $runRoot 'readback'
[IO.Directory]::CreateDirectory($baseDir) | Out-Null
[IO.Directory]::CreateDirectory($acceptedDir) | Out-Null
[IO.Directory]::CreateDirectory($targetDir) | Out-Null
[IO.Directory]::CreateDirectory($patchedDir) | Out-Null
[IO.Directory]::CreateDirectory($readbackDir) | Out-Null

$members = @((20..52 | ForEach-Object { "a$_.tae" }) + @('a00.tae','a277.tae','a907.tae')) | Sort-Object -Unique
Invoke-BinderTool (@('extractmembers',$base,$baseDir,(Join-Path $runRoot 'extract-base.json')) + $members) 'TAE base extraction'
Invoke-BinderTool (@('extractmembers',$accepted,$acceptedDir,(Join-Path $runRoot 'extract-accepted.json')) + $members) 'TAE accepted extraction'
Invoke-BinderTool (@('extractmembers',$current,$targetDir,(Join-Path $runRoot 'extract-target.json')) + $members) 'TAE target extraction'

$changedMembers = [Collections.Generic.List[object]]::new()
$changedActions = [Collections.Generic.List[object]]::new()
foreach ($member in $members) {
    $basePath = Join-Path $baseDir $member
    $acceptedPath = Join-Path $acceptedDir $member
    $targetPath = Join-Path $targetDir $member
    foreach ($path in @($basePath,$acceptedPath,$targetPath)) { Need-File $path }
    if ((Hash $basePath) -ceq (Hash $acceptedPath)) { continue }

    $baseTae = [SoulsFormats.TAE]::Read($basePath)
    $acceptedTae = [SoulsFormats.TAE]::Read($acceptedPath)
    $targetTae = [SoulsFormats.TAE]::Read($targetPath)
    $ids = @($baseTae.Animations.ID + $acceptedTae.Animations.ID | ForEach-Object { [long]$_ } | Sort-Object -Unique)
    $memberChanged = $false
    foreach ($id in $ids) {
        $baseAnimations = @(Get-Animations $baseTae $id)
        $acceptedAnimations = @(Get-Animations $acceptedTae $id)
        if ($baseAnimations.Count -ne $acceptedAnimations.Count) {
            throw "STOP_NARROW_SCOPE: component changes the occurrence count for $member/Animation$id; occurrence-safe replay is not available for that action."
        }

        $changedOccurrences = [Collections.Generic.List[int]]::new()
        for ($occurrence = 0; $occurrence -lt $baseAnimations.Count; $occurrence++) {
            $baseSignature = Animation-Signature $baseTae $baseAnimations[$occurrence]
            $acceptedSignature = Animation-Signature $acceptedTae $acceptedAnimations[$occurrence]
            if ($baseSignature -cne $acceptedSignature) { $changedOccurrences.Add($occurrence) }
        }
        if ($changedOccurrences.Count -eq 0) { continue }

        $targetAnimations = @(Get-Animations $targetTae $id)
        if ($targetAnimations.Count -ne $baseAnimations.Count) {
            throw "STOP_NARROW_SCOPE: target changed the occurrence count for component-owned TAE action $member/Animation$id."
        }
        foreach ($occurrence in $changedOccurrences) {
            $baseAnimation = $baseAnimations[$occurrence]
            $acceptedAnimation = $acceptedAnimations[$occurrence]
            $targetAnimation = $targetAnimations[$occurrence]
            $baseSignature = Animation-Signature $baseTae $baseAnimation
            $acceptedSignature = Animation-Signature $acceptedTae $acceptedAnimation
            $targetSignature = Animation-Signature $targetTae $targetAnimation
            if ($targetSignature -ceq $acceptedSignature) {
                $changedActions.Add([ordered]@{member=$member;animation=$id;occurrence=$occurrence;status='ALREADY_APPLIED'})
                continue
            }
            if ($targetSignature -cne $baseSignature) {
                throw "STOP_NARROW_SCOPE: target changed component-owned TAE action $member/Animation$id occurrence $occurrence."
            }
            Replace-Animation $targetTae $targetAnimation $acceptedAnimation $acceptedTae
            $changedActions.Add([ordered]@{member=$member;animation=$id;occurrence=$occurrence;status='APPLIED'})
            $memberChanged = $true
        }
    }
    if (-not $memberChanged) { continue }
    $patchedPath = Join-Path $patchedDir $member
    $targetTae.Write($patchedPath)
    Need-File $patchedPath
    $changedMembers.Add([ordered]@{
        SourcePath = $patchedPath
        FullName = "W:\CL\data\Target\INTERROOT_win64\chr\c0000\tae\$member"
        ExpectedSourceSha256 = (Hash $patchedPath).ToUpperInvariant()
        Id = 5000000L + [long]([regex]::Match($member,'\d+').Value)
        RequireExactId = $true
        ReplaceExisting = $true
    })
}

if ($changedMembers.Count -eq 0) {
    Copy-UnlessSame $current $destination
}
else {
    $manifest = [ordered]@{Entries=@($changedMembers | Sort-Object Id)}
    $manifestPath = Join-Path $runRoot 'upsert.json'
    [IO.File]::WriteAllText($manifestPath,($manifest | ConvertTo-Json -Depth 20) + [Environment]::NewLine,[Text.UTF8Encoding]::new($false))
    $temporary = "$destination.replay-$([Guid]::NewGuid().ToString('N')).tmp"
    try {
        Invoke-BinderTool @('upsertmembers',$current,$manifestPath,$temporary,(Join-Path $runRoot 'upsert-report.json')) 'TAE target Binder upsert'
        Need-File $temporary
        [IO.File]::Move($temporary,$destination,$true)
    }
    finally {
        if (Test-Path -LiteralPath $temporary -PathType Leaf) { Remove-Item -LiteralPath $temporary -Force }
    }
}

$report = [ordered]@{
    status = 'APPLIED'
    adapter = 'TAE action three-way'
    owner = $OwnerPath.Replace('\','/')
    input = $current
    output = $destination
    outputSha256 = Hash $destination
    changedMemberCount = $changedMembers.Count
    actions = @($changedActions)
    conflictPolicy = 'STOP_NARROW_SCOPE'
}
[IO.File]::WriteAllText((Join-Path $runRoot 'report.json'),($report | ConvertTo-Json -Depth 30) + [Environment]::NewLine,[Text.UTF8Encoding]::new($false))
$report | ConvertTo-Json -Depth 30 -Compress
