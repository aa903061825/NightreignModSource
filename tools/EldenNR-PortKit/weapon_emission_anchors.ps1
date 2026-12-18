param(
    [Parameter(Mandatory=$true)][string]$Model,
    [Parameter(Mandatory=$true)][string]$ExpectedSha256,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $projectRoot 'tools/EldenNR-ComponentReplay/owner_common.ps1')
$request = @{projectRoot=$projectRoot}
Binder-Library
Need ((HashFile $Model) -ceq $ExpectedSha256) 'Character model hash mismatch'
$modelData = [SoulsFormats.FLVER2]::Read($Model)
$anchors = @($modelData.Dummies | ForEach-Object {
    $bone = $null
    if ($_.AttachBoneIndex -ge 0) {
        Need ($_.AttachBoneIndex -lt $modelData.Nodes.Count) 'Invalid dummy attachment index'
        $bone = $modelData.Nodes[$_.AttachBoneIndex].Name
    }
    [ordered]@{id=[int]$_.ReferenceID;bone=$bone;position=@($_.Position.X,$_.Position.Y,$_.Position.Z);forward=@($_.Forward.X,$_.Forward.Y,$_.Forward.Z)}
})
Need ((HashFile $Model) -ceq $ExpectedSha256) 'Character model changed during inspection'
[IO.File]::WriteAllText($Out, (ConvertTo-Json -InputObject @{sha256=$ExpectedSha256;anchors=$anchors} -Depth 8), [Text.UTF8Encoding]::new($false))
