param(
  [Parameter(Mandatory)][string]$Work,
  [string]$TemplatesDir = (Join-Path $PSScriptRoot 'templates'),
  [switch]$TexturesOnly
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path -LiteralPath $Work).Path
$lib = "$PSScriptRoot/../../../tools/TpfMergeTool/bin/Release/net8.0" 
Add-Type -LiteralPath "$lib\SoulsFormats.dll"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll")

$s = Get-Content "$W/preview/spec/v1/spec.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable -Depth 100
$plan = Get-Content "$W/pack/plan.json" -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
$matPrefix = if ($plan.ContainsKey('matPrefix') -and $plan.matPrefix) { [string]$plan.matPrefix } else { 'nrm_sp_' }
New-Item -ItemType Directory -Force "$W/payload", "$W/analysis" | Out-Null

function V3($a) { [Numerics.Vector3]::new([single]$a[0], [single]$a[1], [single]$a[2]) }
function Need($c, $m) { if (!$c) { throw $m } }

$rows = @()
if (!$TexturesOnly) {
    foreach ($g in $s.groups) {
        if ($g.native.type -ne 'model' -or $g.modelKey) { continue }
        $id = $plan.models[$g.key]
        Need ($null -ne $id) "Missing model ID in plan.models for group $($g.key)"
        $f = [SoulsFormats.FLVER2]::Read("$TemplatesDir/s83280.flver")
        $mesh = $f.Meshes[0]
        $geo = $s.meshes[$g.mesh]
        $mesh.Vertices.Clear()
        $lo = [Numerics.Vector3]::new([single]::PositiveInfinity)
        $hi = [Numerics.Vector3]::new([single]::NegativeInfinity)
        $vcount = [int]($geo.position.Count / 3)
        for ($i = 0; $i -lt $vcount; $i++) {
            $v = [SoulsFormats.FLVER+Vertex]::new()
            $v.Position = V3 $geo.position[($i * 3)..($i * 3 + 2)]
            $v.Normal = V3 $geo.normal[($i * 3)..($i * 3 + 2)]
            $v.NormalW = 0
            $v.UVs.Add([Numerics.Vector3]::new([single]$geo.uv[$i * 2], [single]$geo.uv[$i * 2 + 1], 0))
            $v.Tangents.Add([Numerics.Vector4]::new([single]$geo.tangent[$i * 4], [single]$geo.tangent[$i * 4 + 1], [single]$geo.tangent[$i * 4 + 2], [single]$geo.tangent[$i * 4 + 3]))
            $v.Colors.Add([SoulsFormats.FLVER+VertexColor]::new([single]$geo.color[$i * 4 + 3], 1, 1, 1))
            $mesh.Vertices.Add($v)
            $lo = [Numerics.Vector3]::Min($lo, $v.Position)
            $hi = [Numerics.Vector3]::Max($hi, $v.Position)
        }
        $fs = $mesh.FaceSets[0]
        $fs.TriangleStrip = $false
        $fs.CullBackfaces = [bool]($g.cullBack)
        $fs.Flags = 0
        $fs.Indices.Clear()
        # Swap i1/i2 so WebGL positive (cr.N > 0) becomes native NR FLVER winding (cr.N < 0)!
        for ($i = 0; $i -lt $geo.index.Count; $i += 3) {
            $fs.Indices.Add([int]$geo.index[$i])
            $fs.Indices.Add([int]$geo.index[$i + 2])
            $fs.Indices.Add([int]$geo.index[$i + 1])
        }
        $mesh.FaceSets.Clear()
        $mesh.FaceSets.Add($fs)
        $mesh.UseBoneWeights = $false
        $mesh.NodeIndex = 0
        $mesh.BoneIndices.Clear()
        $lo -= [Numerics.Vector3]::new(0.03)
        $hi += [Numerics.Vector3]::new(0.03)
        $mesh.BoundingBox.Min = ($hi - $lo) * 0.5
        $mesh.BoundingBox.Max = [Numerics.Vector3]::Zero
        $mesh.BoundingBox.Unk = ($hi + $lo) * 0.5
        $f.Header.BoundingBoxMin = $lo
        $f.Header.BoundingBoxMax = $hi
        foreach ($node in $f.Nodes) {
            $node.Translation = [Numerics.Vector3]::Zero
            $node.Rotation = [Numerics.Vector3]::Zero
            $node.Scale = [Numerics.Vector3]::One
            $node.BoundingBoxMin = $lo
            $node.BoundingBoxMax = $hi
        }

        $leaf = "${matPrefix}$($g.key)_s$id"
        $f.Materials[0].MTD = "$leaf.matxml"
        $f.Materials[0].Textures.Clear()

        $prog = if ($g.ContainsKey('program') -and $g.program) { [string]$g.program } else { 'magic_dagger' }
        $values = if ($g.ContainsKey('statics') -and $g.statics) { $g.statics } else { @{} }
        if ($prog -eq 'soft_nolight') {
            $tplMat = if ($g.blend -eq 'add') { "$TemplatesDir/S[A]_Soft_NoLight_add.matbin" } else { "$TemplatesDir/S[A]_Soft_NoLight_al.matbin" }
            $m = [SoulsFormats.MATBIN]::Read($tplMat)
            $prefix = 'S_A__Soft_NoLight_snp_0_'
        } elseif ($prog -eq 'nolight') {
            Need ($g.blend -eq 'add') "S[A]_NoLight only supports vanilla g_BlendMode=4 (add); use soft_nolight for alpha on $($g.key)"
            $m = [SoulsFormats.MATBIN]::Read("$TemplatesDir/S[A]_NoLight_add.matbin")
            $prefix = 'S_A__NoLight_snp_0_'
        } else {
            $m = [SoulsFormats.MATBIN]::Read("$TemplatesDir/s83280_S[Magic_Dagger].matbin")
            $prefix = 'S_Magic_Dagger__snp_0_'
        }
        $m.SourcePath = "$leaf.matxml"
        ($m.Params | Where-Object Name -CEQ 'g_BlendMode').Value = [int]$(if ($g.blend -eq 'add') { 4 } else { 2 })
        $dwp = @($m.Params | Where-Object Name -CEQ 'g_GX_bDisableDepthWrite')
        if ($dwp.Count) { $dwp[0].Value = $true }
        $ddp = @($m.Params | Where-Object Name -CEQ 'g_GX_bDisableDecal')
        if ($ddp.Count) { $ddp[0].Value = $true }
        $arp = @($m.Params | Where-Object Name -CEQ 'g_AlphaRef')
        if ($arp.Count) { $arp[0].Value = [int[]]@(0, 0) }
        if ($g.ContainsKey('diffuseMapColor') -and $g.diffuseMapColor) {
            $dmp = @($m.Params | Where-Object Name -CEQ 'g_DiffuseMapColor')
            if ($dmp.Count) {
                $dm = $g.diffuseMapColor
                $dmp[0].Value = [single[]]@([single]$dm[0], [single]$dm[1], [single]$dm[2])
            }
        }
        foreach ($uvName in @('group_1_CommonUV-UVParam', 'group_10_CommonUV-UVParam')) {
            $uvp = @($m.Params | Where-Object Name -CEQ $uvName)
            if ($uvp.Count) { $uvp[0].Value = [single[]]@(1, 1) }
        }
        foreach ($k in $values.Keys) {
            $pp = @($m.Params | Where-Object Name -CEQ "$prefix$k")
            if (!$pp.Count) { continue }
            $val = $values[$k]
            if ($val -is [System.Collections.IList]) {
                $arr = [single[]]@($val | ForEach-Object { [single]$_ })
                if ($pp[0].Value.Length -eq 5 -and $arr.Count -eq 4) {
                    $arr = [single[]]@($arr[0], $arr[1], $arr[2], $arr[3], 1)
                }
                $pp[0].Value = $arr
            } else {
                $pp[0].Value = [single]$val
            }
        }
        foreach ($sam in $m.Samplers) {
            $slot = 'tex' + [regex]::Match($sam.Type, 'Texture2D_(\d)').Groups[1].Value
            $tkey = if ($g.textures.ContainsKey($slot)) { $g.textures[$slot] } else { $g.textures['tex1'] }
            Need ($null -ne $tkey) "Missing texture slot $slot for group $($g.key)"
            $tid = $plan.textures[$tkey]
            Need ($null -ne $tid) "Missing texture ID in plan.textures for $tkey"
            $suf = if ($s.textures[$tkey].normal) { 'n' } else { 'a' }
            $sam.Path = "s${tid}_${suf}.tif"
            $t = [SoulsFormats.FLVER2+Texture]::new()
            $t.ParamName = $sam.Type
            $t.Path = $sam.Path
            $t.TilingScale = [Numerics.Vector2]::One
            $f.Materials[0].Textures.Add($t)
        }
        $m.Write("$W/payload/$leaf.matbin")
        $f.Write("$W/payload/s$id.flver")
        $rr = [SoulsFormats.FLVER2]::Read("$W/payload/s$id.flver")
        Need ($rr.Meshes[0].Vertices.Count -eq $vcount) "FLVER vertex count mismatch $leaf"
        $rows += @{ key = $g.key; model = $id; vertices = $rr.Meshes[0].Vertices.Count; triangles = [int]($geo.index.Count / 3); shader = $m.ShaderPath; material = "$leaf.matbin"; blend = $g.blend }
    }
}

$template = [SoulsFormats.TPF]::Read("$TemplatesDir/s34080_a.tpf")
foreach ($key in $plan.textures.Keys) {
    $tid = $plan.textures[$key]
    $suf = if ($s.textures[$key].normal) { 'n' } else { 'a' }
    $name = "s${tid}_${suf}"
    $raw = [IO.File]::ReadAllBytes("$W/pack/dds/$name.dds")
    $t = [SoulsFormats.TPF]::Read("$TemplatesDir/s34080_a.tpf")
    $t.Textures.Clear()
    $t.Textures.Add([SoulsFormats.TPF+Texture]::new($name, [byte]0, $template.Textures[0].Flags1, $raw, $t.Platform))
    $t.Write("$W/payload/$name.tpf")
    $rr = [SoulsFormats.TPF]::Read("$W/payload/$name.tpf")
    Need ([Linq.Enumerable]::SequenceEqual([byte[]]$raw, [byte[]]$rr.Textures[0].Bytes)) "TPF payload drift $name"
}

@{ status = 'PASS'; models = $rows; textures = $plan.textures.Count } | ConvertTo-Json -Depth 12 | Set-Content "$W/analysis/asset-build.json" -Encoding utf8
Write-Output ("ASSETS_OK: models=$($rows.Count) textures=$($plan.textures.Count)")
