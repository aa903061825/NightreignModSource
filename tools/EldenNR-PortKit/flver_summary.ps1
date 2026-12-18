# Read-only FLVER summary for model_gates.py: skinning, dummies in model space, geometry identity.
# -RequestFile JSON: {"binders": ["<abs path to *.partsbnd.dcx>", ...]}. Writes one JSON keyed by binder path.
param(
    [Parameter(Mandatory=$true)][string]$RequestFile,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $projectRoot 'tools\EldenNR-ComponentReplay\owner_common.ps1')
$request = @{projectRoot = $projectRoot}; Binder-Library
# Character skeleton bone names; rigid weapon nodes are named after the model or dummy holders.
$skeleton = '^(?:[LR]_(?:Hand|Fore[Aa]rm|Finger|UpperArm|Clavicle|Thigh|Calf|Foot|Toe)|Pelvis|Spine\d*|Neck|Head|Master|RootPos)'

function World-Matrices($flver) {
    $n = $flver.Nodes.Count
    $world = New-Object 'object[]' $n
    for ($pass = 0; $pass -lt $n + 1; $pass++) {
        $done = $true
        for ($i = 0; $i -lt $n; $i++) {
            if ($null -ne $world[$i]) { continue }
            $node = $flver.Nodes[$i]
            $local = $node.ComputeLocalTransform()
            if ($node.ParentIndex -lt 0) { $world[$i] = $local; continue }
            $parent = $world[$node.ParentIndex]
            if ($null -eq $parent) { $done = $false; continue }
            $world[$i] = [System.Numerics.Matrix4x4]::Multiply($local, $parent)
        }
        if ($done) { break }
    }
    return $world
}

$req = Get-Content -LiteralPath $RequestFile -Raw | ConvertFrom-Json
$result = [ordered]@{}
foreach ($path in $req.binders) {
    $models = [Collections.Generic.List[object]]::new()
    foreach ($member in [SoulsFormats.BND4]::Read($path).Files) {
        if ($member.Name -notmatch '\.flver$') { continue }
        $flver = [SoulsFormats.FLVER2]::Read($member.Bytes)
        $world = World-Matrices $flver
        $meshes = [Collections.Generic.List[object]]::new()
        $skinned = $false
        $min = @([double]::MaxValue, [double]::MaxValue, [double]::MaxValue)
        $max = @([double]::MinValue, [double]::MinValue, [double]::MinValue)
        foreach ($mesh in $flver.Meshes) {
            $bones = @{}
            foreach ($v in $mesh.Vertices) {
                $p = $v.Position
                if ($p.X -lt $min[0]) { $min[0] = $p.X }; if ($p.X -gt $max[0]) { $max[0] = $p.X }
                if ($p.Y -lt $min[1]) { $min[1] = $p.Y }; if ($p.Y -gt $max[1]) { $max[1] = $p.Y }
                if ($p.Z -lt $min[2]) { $min[2] = $p.Z }; if ($p.Z -gt $max[2]) { $max[2] = $p.Z }
                if ($mesh.Dynamic -eq 0) { continue }
                for ($k = 0; $k -lt 4; $k++) {
                    if ($v.BoneWeights[$k] -le 0) { continue }
                    $index = $v.BoneIndices[$k]
                    if ($mesh.BoneIndices.Count -gt 0 -and $index -lt $mesh.BoneIndices.Count) { $index = $mesh.BoneIndices[$index] }
                    $bones[$index] = $true
                }
            }
            $names = @($bones.Keys | Where-Object { $_ -ge 0 -and $_ -lt $flver.Nodes.Count } | ForEach-Object { $flver.Nodes[$_].Name } | Sort-Object -Unique)
            $skeletal = @($names | Where-Object { $_ -match $skeleton })
            if ($mesh.Dynamic -ne 0 -and $skeletal.Count -ge 2) { $skinned = $true }
            $meshes.Add([ordered]@{node = $mesh.NodeIndex; dynamic = [int]$mesh.Dynamic; vertices = $mesh.Vertices.Count; skinBones = $names})
        }
        $dummies = [Collections.Generic.List[object]]::new()
        foreach ($d in $flver.Dummies) {
            $pos = $d.Position
            if ($d.ParentBoneIndex -ge 0 -and $d.ParentBoneIndex -lt $world.Count -and $null -ne $world[$d.ParentBoneIndex]) {
                $pos = [System.Numerics.Vector3]::Transform($d.Position, $world[$d.ParentBoneIndex])
            }
            $dummies.Add([ordered]@{ref = [int]$d.ReferenceID; parent = [int]$d.ParentBoneIndex; attach = [int]$d.AttachBoneIndex;
                pos = @([math]::Round($pos.X, 5), [math]::Round($pos.Y, 5), [math]::Round($pos.Z, 5))})
        }
        # texture slots per material (model-texture-parity): ParamName -> path as the FLVER names it
        $materials = @($flver.Materials | ForEach-Object { $tex = [ordered]@{}; foreach ($t in $_.Textures) { if ($t.ParamName) { $tex[$t.ParamName] = [string]$t.Path } }
            [ordered]@{name = $_.Name; mtd = $_.MTD; textures = $tex} })
        # model-node-order: index of the first node flagged Disabled (-1 = none)
        $firstDisabled = -1
        for ($i = 0; $i -lt $flver.Nodes.Count; $i++) { if ($flver.Nodes[$i].Flags.ToString() -match 'Disabled') { $firstDisabled = $i; break } }
        $models.Add([ordered]@{member = $member.Name.Replace('/', '\').Split('\')[-1]; id = $member.ID; nodes = $flver.Nodes.Count; firstDisabled = $firstDisabled;
            skinnedToSkeleton = $skinned; meshes = $meshes; dummies = $dummies; materials = $materials;
            bounds = @{min = $min; max = $max}})
    }
    $result[$path] = $models
}
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Out -Encoding utf8
