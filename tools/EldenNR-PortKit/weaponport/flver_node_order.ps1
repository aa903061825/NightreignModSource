# Move-FlverDisabledNodesLast: NR does not resolve FLVER nodes that come after a node flagged Disabled. Dummies parented
# there sit at garbage positions (weaponport appended the source's missing nodes such as 'dymmy' after the NR
# donor container's trailing Disabled node; 死骑士长柄斧 wp_a_1024 attack capsules at 1.8e31, no damage, repels, a crash
# in a dual jump attack). Moves every Disabled node behind the others and remaps node links, dummy parent/attach, mesh
# NodeIndex/BoneIndices, rigid vertex NormalW and skeleton NodeIndex. Throws unless every dummy keeps its model-space
# position and parent/attach node names. Returns $true when the order changed (the FLVER2 object is edited in place).
function Get-FlverNodeWorld($fl) {
    $n = $fl.Nodes.Count; $w = New-Object 'object[]' $n
    for ($pass = 0; $pass -le $n; $pass++) {
        for ($i = 0; $i -lt $n; $i++) {
            if ($null -ne $w[$i]) { continue }
            $node = $fl.Nodes[$i]; $local = $node.ComputeLocalTransform()
            if ($node.ParentIndex -lt 0) { $w[$i] = $local; continue }
            if ($null -ne $w[$node.ParentIndex]) { $w[$i] = [Numerics.Matrix4x4]::Multiply($local, $w[$node.ParentIndex]) }
        }
    }
    return $w
}
function Get-FlverDummyKey($fl) {
    $w = Get-FlverNodeWorld $fl
    @($fl.Dummies | ForEach-Object {
        $m = if ($_.ParentBoneIndex -ge 0) { $w[$_.ParentBoneIndex] } else { [Numerics.Matrix4x4]::Identity }
        $p = [Numerics.Vector3]::Transform($_.Position, $m)
        '{0}|{1:F5},{2:F5},{3:F5}|{4}|{5}' -f $_.ReferenceID, $p.X, $p.Y, $p.Z,
            $(if ($_.ParentBoneIndex -ge 0) { $fl.Nodes[$_.ParentBoneIndex].Name } else { '<none>' }),
            $(if ($_.AttachBoneIndex -ge 0) { $fl.Nodes[$_.AttachBoneIndex].Name } else { '<none>' })
    }) -join "`n"
}
function Move-FlverDisabledNodesLast($fl) {
    $n = $fl.Nodes.Count
    $dis = @(for ($i = 0; $i -lt $n; $i++) { if ($fl.Nodes[$i].Flags.ToString() -match 'Disabled') { $i } })
    if (-not $dis.Count) { return $false }
    $order = @(@(for ($i = 0; $i -lt $n; $i++) { if ($i -notin $dis) { $i } }) + $dis)
    $same = $true; for ($i = 0; $i -lt $n; $i++) { if ($order[$i] -ne $i) { $same = $false } }
    if ($same) { return $false }
    $before = Get-FlverDummyKey $fl
    $map = @{}; for ($i = 0; $i -lt $n; $i++) { $map[[int]$order[$i]] = $i }
    $remap = { param([int]$x) if ($x -lt 0) { $x } else { $map[$x] } }
    $nodes = @($order | ForEach-Object { $fl.Nodes[$_] })
    foreach ($node in $nodes) {
        $node.ParentIndex = [int16](& $remap $node.ParentIndex); $node.FirstChildIndex = [int16](& $remap $node.FirstChildIndex)
        $node.NextSiblingIndex = [int16](& $remap $node.NextSiblingIndex); $node.PreviousSiblingIndex = [int16](& $remap $node.PreviousSiblingIndex)
    }
    $fl.Nodes.Clear(); foreach ($node in $nodes) { $fl.Nodes.Add($node) }
    foreach ($d in $fl.Dummies) { $d.ParentBoneIndex = [int16](& $remap $d.ParentBoneIndex); $d.AttachBoneIndex = [int16](& $remap $d.AttachBoneIndex) }
    foreach ($m in $fl.Meshes) {
        $m.NodeIndex = & $remap $m.NodeIndex
        for ($k = 0; $k -lt $m.BoneIndices.Count; $k++) { $m.BoneIndices[$k] = & $remap $m.BoneIndices[$k] }
        if ($m.BoneIndices.Count -eq 0) { foreach ($v in $m.Vertices) { if ($v.NormalW -ge 0 -and $v.NormalW -lt $n) { $v.NormalW = & $remap $v.NormalW } } }
    }
    if ($null -ne $fl.Skeletons) {
        foreach ($set in @($fl.Skeletons.BaseSkeleton, $fl.Skeletons.AllSkeletons)) {
            if ($null -eq $set) { continue }; foreach ($b in $set) { $b.NodeIndex = & $remap $b.NodeIndex }
        }
    }
    $re = [SoulsFormats.FLVER2]::Read($fl.Write())
    if ((Get-FlverDummyKey $re) -ne $before) { throw 'Disabled-node reorder changed a dummy position or parent' }
    $first = @(for ($i = 0; $i -lt $re.Nodes.Count; $i++) { if ($re.Nodes[$i].Flags.ToString() -match 'Disabled') { $i } })[0]
    $refs = @($re.Dummies | ForEach-Object { $_.ParentBoneIndex; $_.AttachBoneIndex }) + @($re.Meshes | ForEach-Object { $_.NodeIndex })
    if (@($refs | Where-Object { $_ -ge $first }).Count) { throw 'Disabled-node reorder left a reference past the first Disabled node' }
    return $true
}
