# Winding vs stored normal, vertex layout, NormalW: vanilla SFX FLVERs vs ours.
# pwsh -File winding.ps1 <flver>...
$lib = "$PSScriptRoot/../../../tools/TpfMergeTool/bin/Release/net8.0" 
Add-Type -LiteralPath "$lib\SoulsFormats.dll"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll")
foreach ($p in $args) {
  $f = [SoulsFormats.FLVER2]::Read([string]$p)
  "== $([IO.Path]::GetFileName($p))  ver=0x{0:X} meshes={1} mats={2}" -f $f.Header.Version, $f.Meshes.Count, (($f.Materials | ForEach-Object { $_.MTD }) -join ',')
  foreach ($l in $f.BufferLayouts) { '  layout: ' + (($l | ForEach-Object { "$($_.Semantic)/$($_.Type)" }) -join ' ') }
  foreach ($m in $f.Meshes) {
    $v = $m.Vertices; $pos = 0; $neg = 0; $zero = 0
    foreach ($fs in $m.FaceSets) {
      if ($fs.Flags -ne 0) { continue }
      $ix = $fs.Triangulate($v.Count -lt 65536)
      for ($i = 0; $i + 2 -lt $ix.Count; $i += 3) {
        $a = $v[$ix[$i]]; $b = $v[$ix[$i + 1]]; $c = $v[$ix[$i + 2]]
        $g = [Numerics.Vector3]::Cross($b.Position - $a.Position, $c.Position - $a.Position)
        $n = $a.Normal + $b.Normal + $c.Normal
        $d = [Numerics.Vector3]::Dot($g, [Numerics.Vector3]::new($n.X, $n.Y, $n.Z))
        if ([Math]::Abs($d) -lt 1e-12) { $zero++ } elseif ($d -gt 0) { $pos++ } else { $neg++ }
      }
      "  mesh verts={0} cull={1} tris: cross·N>0 {2}  <0 {3}  ~0 {4}" -f $v.Count, $fs.CullBackfaces, $pos, $neg, $zero
      break
    }
    $v0 = $v[0]; "  v0 N=({0:F3},{1:F3},{2:F3}) W={3} col={4}" -f $v0.Normal.X, $v0.Normal.Y, $v0.Normal.Z, $v0.NormalW, ($(if ($v0.Colors.Count) { "$($v0.Colors[0].R),$($v0.Colors[0].G),$($v0.Colors[0].B),$($v0.Colors[0].A)" } else { 'none' }))
    $nw = $v | Group-Object NormalW | ForEach-Object { "$($_.Name):$($_.Count)" }; '  NormalW ' + ($nw -join ' ')
  }
}
