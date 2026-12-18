# sfx-model-convert.ps1 -Source <ER sfx flver> -Template <NR S[AMSN] sfx flver> -Tpf <source weapon tpf> -Number <n> -OutDir <dir>
# An ER effect model drawn with a weapon parts material (ERR s88240, the thrown Smithscript hammer: version 131098,
# P[WP_A_0880]_Metal with no texture list) shows nothing in NR (melee-b ). Rebuilt as an NR effect model: the
# template's header, vertex layouts and S[AMSN] material (NR s84006), the first UV only, no vertex colors; albedo and
# normal maps copied out of the weapon's own TPF as s<n>_a / s<n>_n (the metallic slot keeps NR's shared s00003_m).
# Writes s<n>.flver, s<n>_a.tpf, s<n>_n.tpf and convert-report.json in OutDir.
param([Parameter(Mandatory = $true)][string]$Source, [Parameter(Mandatory = $true)][string]$Template,
      [Parameter(Mandatory = $true)][string]$Tpf, [Parameter(Mandatory = $true)][int]$Number,
      [Parameter(Mandatory = $true)][string]$OutDir)
$ErrorActionPreference = 'Stop'
$P = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
[Reflection.Assembly]::LoadFrom("$P/tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll") | Out-Null
New-Item -ItemType Directory $OutDir -Force | Out-Null
$stem = 's{0:D5}' -f $Number
$s = [SoulsFormats.FLVER2]::Read($Source)
$t = [SoulsFormats.FLVER2]::Read($Template)
if ($t.Header.Version -ne 0x20021 -or $t.Meshes.Count -ne 1 -or $t.Materials.Count -ne 1) { throw 'Template must be a one-mesh NR 131105 effect model' }
$tm = $t.Meshes[0]
$members = @($tm.VertexBuffers | ForEach-Object { $t.BufferLayouts[$_.LayoutIndex] } | ForEach-Object { $_ } | ForEach-Object { "$($_.Semantic)/$($_.Type)" })
if (($members | Where-Object { $_ -like 'UV/*' }).Count -ne 1 -or ($members | Where-Object { $_ -like 'VertexColor/*' }).Count -ne 0 -or
    -not ($members -contains 'BoneIndices/UShort2')) { throw "Unexpected template layout: $($members -join ' ')" }
$before = @($s.Meshes | ForEach-Object { , @($_.Vertices | ForEach-Object { $_.Position }) })
foreach ($m in $s.Meshes) {
    if ($m.UseBoneWeights) { throw 'Weighted effect meshes are not handled' }
    foreach ($v in $m.Vertices) {
        if ($v.UVs.Count -lt 1 -or $v.Tangents.Count -ne 1) { throw 'Source vertex needs one UV and one tangent' }
        if ($v.UVs.Count -gt 1) { $v.UVs.RemoveRange(1, $v.UVs.Count - 1) }
        $v.Colors.Clear()
        $v.BoneIndices[0] = $v.NormalW; $v.BoneIndices[1] = $v.NormalW; $v.BoneIndices[2] = 0; $v.BoneIndices[3] = 0
    }
    $m.VertexBuffers = [Collections.Generic.List[SoulsFormats.FLVER2+VertexBuffer]]::new()
    $k = 0
    foreach ($vb in $tm.VertexBuffers) { $nb = [SoulsFormats.FLVER2+VertexBuffer]::new($vb.LayoutIndex); $nb.BufferIndex = $k++; $m.VertexBuffers.Add($nb) }
    $m.MaterialIndex = 0
}
$s.BufferLayouts = $t.BufferLayouts
foreach ($f in 'Version', 'Unk68', 'SpecialModifier', 'Unk74') { $s.Header.$f = $t.Header.$f }
$mat = $t.Materials[0]
$mat.Name = $stem
$from = [IO.Path]::GetFileNameWithoutExtension(($mat.Textures | Where-Object { $_.ParamName -like '*AlbedoMap*' }).Path) -replace '_a$', ''
$textures = @()
foreach ($x in $mat.Textures) {
    if ($x.ParamName -like '*AlbedoMap*') { $x.Path = "${stem}_a.tif" } elseif ($x.ParamName -like '*NormalMap*') { $x.Path = "${stem}_n.tif" }
    $textures += $x.Path
}
$s.Materials = [Collections.Generic.List[SoulsFormats.FLVER2+Material]]::new(); $s.Materials.Add($mat)
$s.GXLists = $t.GXLists
if ($s.Nodes.Count -eq 1) { $s.Nodes[0].Name = $stem }  # NR effect models name their one node after the model
$out = Join-Path $OutDir "$stem.flver"
Remove-Item -LiteralPath $out -ErrorAction SilentlyContinue  # an earlier round hard-linked the raw source here
$s.Write($out)
$back = [SoulsFormats.FLVER2]::Read($out)
for ($i = 0; $i -lt $back.Meshes.Count; $i++) {
    $bv = $back.Meshes[$i].Vertices
    if ($bv.Count -ne $before[$i].Count) { throw "Readback vertex count mesh $i" }
    for ($j = 0; $j -lt $bv.Count; $j++) { if (($bv[$j].Position - $before[$i][$j]).Length() -gt 1e-5) { throw "Readback position mesh $i vertex $j" } }
}
# albedo / normal of the weapon TPF (the parts material's samplers), detail maps excluded
$src = [SoulsFormats.TPF]::Read($Tpf)
$made = @()
foreach ($suffix in '_a', '_n') {
    $tex = @($src.Textures | Where-Object { $_.Name -match "^WP_.*$suffix$" })
    if ($tex.Count -ne 1) { throw "Weapon TPF has $($tex.Count) textures ending $suffix" }
    $one = [SoulsFormats.TPF]::Read($Tpf)
    $keep = $one.Textures | Where-Object { $_.Name -eq $tex[0].Name }
    $one.Textures.Clear(); $keep.Name = "$stem$suffix"; $one.Textures.Add($keep)
    $path = Join-Path $OutDir "$stem$suffix.tpf"
    Remove-Item -LiteralPath $path -ErrorAction SilentlyContinue
    $one.Write($path)
    $made += [ordered]@{ name = "$stem$suffix.tpf"; path = $path; source = $tex[0].Name; format = $keep.Format }
}
[ordered]@{ model = $out; vertices = ($back.Meshes | ForEach-Object { $_.Vertices.Count }); material = $mat.MTD; templateTextureStem = $from
            reslist = $textures; tpfs = $made } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $OutDir "$stem-convert-report.json") -Encoding utf8
"SFX_MODEL_CONVERTED $out $($textures -join ',')"
