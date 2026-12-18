# Vertex-layout signature of every mesh in every FLVER of the given parts binders (layout_library.py).
param([string]$Root,[string]$Out)
$ErrorActionPreference='Stop'
[Reflection.Assembly]::LoadFrom("$PSScriptRoot/../../../tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll" )|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load("$PSScriptRoot/../../../tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll" )
$models=@()
foreach($p in Get-ChildItem -LiteralPath $Root -Filter 'wp_a_*.partsbnd.dcx'|Sort-Object Name){
 if($p.Name -like '*_l.partsbnd.dcx'){continue}
 try{$b=[SoulsFormats.BND4]::Read($p.FullName)}catch{continue}
 foreach($f in $b.Files){if(-not $f.Name.ToLowerInvariant().EndsWith('.flver')){continue}
  $fl=[SoulsFormats.FLVER2]::Read($f.Bytes);$meshes=@()
  for($i=0;$i -lt $fl.Meshes.Count;$i++){$m=$fl.Meshes[$i]
   $sig=@($m.VertexBuffers|%{$fl.BufferLayouts[$_.LayoutIndex]}|%{$_}|%{"$($_.Semantic)/$($_.Type)"}) -join ','
   $meshes+=@{index=$i;mtd=$fl.Materials[$m.MaterialIndex].MTD;weights=$m.UseBoneWeights;layout=$sig}}
  $models+=@{binder=$p.Name;member=[IO.Path]::GetFileName($f.Name.Replace('\','/'));version=$fl.Header.Version;meshes=$meshes}}
}
@{schema='EldenNR.WeaponPort.NrWeaponLayouts.v1';models=$models}|ConvertTo-Json -Depth 10|Set-Content -Encoding utf8 -LiteralPath $Out
