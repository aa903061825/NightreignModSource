# sfx-model-layout.ps1 -Source <ER sfx flver> -Template <NR sfx flver, same vertex semantics> -Out <flver>
# An ER-only effect model shipped with a port (NR has no model of that number, so fxr.py lists it in resource-missing)
# stays in ER's packed single-stream layout with a full ER matxml path, which NR effect models never use (assets
# flver-layout / flver-material; Friede scythe ER s80120 of FXR 440506). Rebuilt with FlverMergeTool
# convert-sfx-layout onto the template's native multi-stream layout (rigid BoneIndices from NormalW, as NR effect
# models store them), or, for a one-stream template of the source's own material, onto that stream minus Tangent;
# then each material takes NR's basename matxml (ER's _GXFlver suffix dropped when NR's own allmaterial has only
# the plain name), the template's samplers by file name, the template's GX list and header/node fields. Writes
# <Out> and <Out>-report.json.
param([Parameter(Mandatory = $true)][string]$Source, [Parameter(Mandatory = $true)][string]$Template,
      [Parameter(Mandatory = $true)][string]$Out, [Parameter(Mandatory = $true)][string]$MaterialInventory)
$ErrorActionPreference = 'Stop'
$P = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
[Reflection.Assembly]::LoadFrom("$P/tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll") | Out-Null
$tool = "$P/tools/FlverMergeTool/bin/Release/net8.0/FlverMergeTool.exe"
function Sha($f) { (Get-FileHash $f -Algorithm SHA256).Hash.ToLowerInvariant() }
$s = [SoulsFormats.FLVER2]::Read($Source)
$t = [SoulsFormats.FLVER2]::Read($Template)
if ($t.Header.Version -ne 0x20021 -or $t.Meshes.Count -ne 1) { throw 'Template must be a one-mesh NR 131105 effect model' }
$sig = { param($f, $m) @($m.VertexBuffers | ForEach-Object { $f.BufferLayouts[$_.LayoutIndex] } | ForEach-Object { $_ } |
         Where-Object { $_.Semantic -ne 'BoneIndices' } | ForEach-Object { "$($_.Semantic)/$($_.Type)" }) -join ',' }
$want = & $sig $t $t.Meshes[0]
# A template with the source's material is one packed stream without BoneIndices or Tangent (NR S[A]_add_GXFlver
# models such as s83011: Position, Normal, VertexColor1, UV); the source then keeps its stream and only loses the
# semantics the template lacks (fxr.py picks it). convert-sfx-layout protects Tangent, so this path relays directly.
$direct = $t.Meshes[0].VertexBuffers.Count -eq 1 -and $want -notmatch 'BoneIndices'
$meshes = @()
for ($i = 0; $i -lt $s.Meshes.Count; $i++) {
    if ($s.Meshes[$i].UseBoneWeights) { throw "Mesh $i is weighted" }
    $have = & $sig $s $s.Meshes[$i]
    if ($direct) { $have = (@($have -split ',') | Where-Object { $_ -notmatch '^(Tangent|Bitangent)/' }) -join ',' }
    if ($have -ne $want) { throw "Mesh $i layout $have differs from template $want" }
    $meshes += @{SourceMeshIndex = $i; TemplateMeshIndex = 0; AllowedDroppedSemantics = @(); AllowedIntroducedSemantics = @('BoneIndices'); RigidBoneIndicesFromNormalW = $true}
}
$stage = "$Out.stage"
New-Item -ItemType Directory $stage -Force | Out-Null
# Older ER effect models (version 0x20014) carry no skeleton set, which convert-sfx-layout preserves; a one-node
# model takes the one-node template's set (both are the single root node)
if ($null -eq $s.Skeletons) {
    if ($s.Nodes.Count -ne 1 -or $t.Nodes.Count -ne 1 -or $null -eq $t.Skeletons) { throw 'No skeleton set and not a one-node model' }
    $s.Skeletons = $t.Skeletons
    # the writer emits the skeleton section only from 0x2001A on; UV quantization is the same for both (>= 0x2000E)
    if ($s.Header.Version -lt 0x2000E) { throw 'Source older than 0x2000E quantizes UVs differently' }
    $s.Header.Version = $t.Header.Version
    $s.Write("$stage/source-skeleton.flver")
    $Source = "$stage/source-skeleton.flver"
    $s = [SoulsFormats.FLVER2]::Read($Source)
}
$policy = @{Schema = 'EldenNR.FlverMergeTool.SfxLayoutConvertPolicy.v1'; ExpectedSourceSha256 = (Sha $Source); ExpectedTemplateSha256 = (Sha $Template)
    ExpectedSourceVersion = $s.Header.Version; ExpectedTemplateVersion = $t.Header.Version; ExpectedSourceNodeCount = $s.Nodes.Count
    ExpectedSourceMeshCount = $s.Meshes.Count; ExpectedSourceLayoutCount = $s.BufferLayouts.Count; ExpectedTemplateNodeCount = $t.Nodes.Count
    ExpectedTemplateMeshCount = $t.Meshes.Count; ExpectedTemplateLayoutCount = $t.BufferLayouts.Count; Meshes = $meshes; MeshLayoutProviders = @()}
$policy | ConvertTo-Json -Depth 8 | Set-Content "$stage/layout.json" -Encoding utf8
if ($direct) {
    $s.BufferLayouts.Clear(); $s.BufferLayouts.Add($t.BufferLayouts[$t.Meshes[0].VertexBuffers[0].LayoutIndex])
    foreach ($mesh in $s.Meshes) { $mesh.VertexBuffers.Clear(); $mesh.VertexBuffers.Add([SoulsFormats.FLVER2+VertexBuffer]::new(0)) }
    $s.Write("$stage/layout.flver")
} else {
    & $tool convert-sfx-layout $Source $Template "$stage/layout.json" "$stage/layout.flver" "$stage/layout-report.json"
    if ($LASTEXITCODE) { throw 'convert-sfx-layout failed' }
}
$o = [SoulsFormats.FLVER2]::Read("$stage/layout.flver")
$names = @((Get-Content $MaterialInventory -Raw | ConvertFrom-Json).Members | ForEach-Object { $_.Name.ToLowerInvariant() })
$tm = $t.Materials[0]
$mats = @()
foreach ($m in $o.Materials) {
    $leaf = ($m.MTD -split '[\\/]')[-1] -replace '\.(matxml|mtd)$', ''
    $pick = @($leaf, ($leaf -replace '_GXFlver$', '')) | Where-Object { $names -contains ($_.ToLowerInvariant() + '.matbin') } | Select-Object -First 1
    if (!$pick) { throw "NR allmaterial has no $leaf.matbin" }
    # NR effect models name only the samplers the template uses, by file name (ER s80120: six ER samplers, the first
    # a full N:\ path; NR s83011 of the same material: g_DiffuseTexture = s34031_a.tif)
    # (a template of another material names other samplers, so that path keeps the source's list)
    $params = @($tm.Textures | ForEach-Object ParamName)
    $keep = if ($direct) { @($m.Textures | Where-Object { $_.ParamName -in $params }) } else { @($m.Textures) }
    if ($direct -and $keep.Count -ne $params.Count) { throw "Material $($m.Name) lacks template samplers $($params -join ',')" }
    $m.Textures.Clear(); foreach ($x in $keep) { $x.Path = ($x.Path -split '[\\/]')[-1]; $m.Textures.Add($x) }
    $mats += @{before = $m.MTD; after = "$pick.matxml"; textures = @($keep | ForEach-Object { "$($_.ParamName)=$($_.Path)" })}
    $m.MTD = "$pick.matxml"
    $m.GXIndex = 0
}
$o.GXLists.Clear(); foreach ($g in $t.GXLists) { $o.GXLists.Add($g) }
# Header and node fields a 0x20014 source never had: all 311 NR effect models carry Unk5D 2 and Mesh/Bone node
# flags, and 0x20021 ones Unk74 16 with Unk68 0/1; the version bump left ER s80120 at 0 / no flags / 0 / 4
$o.Header.Unk5D = $t.Header.Unk5D; $o.Header.Unk68 = $t.Header.Unk68; $o.Header.Unk74 = $t.Header.Unk74
if ($o.Nodes.Count -eq 1 -and $t.Nodes.Count -eq 1 -and -not [int]$o.Nodes[0].Flags) { $o.Nodes[0].Flags = $t.Nodes[0].Flags }
# Culling volumes from the vertices, as models.ps1 does for weapons: each mesh's oriented box (Min = half extents,
# Max = rotation, Unk = center) and the node / header bounds. A 0x20014 source keeps corner boxes that the version
# bump turns into negative half extents (ER s80120: Min <-0.023,-0.764,-0.030>), so the model was culled.
$big = [float]3.4e38; $hmin = [Numerics.Vector3]::new($big, $big, $big); $hmax = -$hmin; $nodeBox = @{}
foreach ($mesh in $o.Meshes) {
    if (!$mesh.Vertices.Count) { continue }
    $mn = [Numerics.Vector3]::new($big, $big, $big); $mx = -$mn
    foreach ($v in $mesh.Vertices) { $mn = [Numerics.Vector3]::Min($mn, $v.Position); $mx = [Numerics.Vector3]::Max($mx, $v.Position) }
    if ($mesh.BoundingBox) { $mesh.BoundingBox.Min = ($mx - $mn) * 0.5; $mesh.BoundingBox.Max = [Numerics.Vector3]::Zero; $mesh.BoundingBox.Unk = ($mx + $mn) * 0.5 }
    $k = $mesh.NodeIndex
    if ($nodeBox.ContainsKey($k)) { $nodeBox[$k] = @([Numerics.Vector3]::Min($nodeBox[$k][0], $mn), [Numerics.Vector3]::Max($nodeBox[$k][1], $mx)) } else { $nodeBox[$k] = @($mn, $mx) }
    $hmin = [Numerics.Vector3]::Min($hmin, $mn); $hmax = [Numerics.Vector3]::Max($hmax, $mx)
}
foreach ($k in $nodeBox.Keys) { if ($k -ge 0 -and $k -lt $o.Nodes.Count -and $o.Nodes[$k].ComputeLocalTransform().IsIdentity) { $o.Nodes[$k].BoundingBoxMin = $nodeBox[$k][0]; $o.Nodes[$k].BoundingBoxMax = $nodeBox[$k][1] } }
$o.Header.BoundingBoxMin = $hmin; $o.Header.BoundingBoxMax = $hmax
$o.Write($Out)
$back = [SoulsFormats.FLVER2]::Read($Out)
$layouts = @($back.Meshes | ForEach-Object { $_.VertexBuffers.Count })
@{status = 'PASS'; source = $Source; sourceSha256 = (Sha $Source); template = $Template; templateSha256 = (Sha $Template); output = $Out
  outputSha256 = (Sha $Out); version = $back.Header.Version; meshBuffers = $layouts; materials = $mats
  vertices = @($back.Meshes | ForEach-Object { $_.Vertices.Count })} | ConvertTo-Json -Depth 6 | Set-Content "$Out-report.json" -Encoding utf8
