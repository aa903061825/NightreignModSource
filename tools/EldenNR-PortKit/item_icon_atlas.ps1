param([Parameter(Mandatory)][string]$Request,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Request -Raw -Encoding utf8|ConvertFrom-Json
[Reflection.Assembly]::LoadFrom((Join-Path $c.project 'tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll'))|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $c.project 'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll'))
$result=@()
foreach($q in $c.qualities){
 $wanted=@{}
 foreach($id in $c.icons){$wanted['MENU_ItemIcon_'+([int]$id).ToString('00000')+'.png']=[string]$id}
 $hits=@{}
 foreach($file in [SoulsFormats.BND4]::Read($q.layout).Files){
  $xml=[xml][Text.Encoding]::UTF8.GetString($file.Bytes)
  $atlas=$xml.TextureAtlas
  foreach($sub in @($atlas.SubTexture)){
   if(-not $sub -or -not $wanted.ContainsKey($sub.name)){continue}
   $hits[$wanted[$sub.name]]=@{layout=$file.Name;imagePath=$atlas.imagePath;width=$atlas.width;height=$atlas.height;
    x=[int]$sub.x;y=[int]$sub.y;w=[int]$sub.width;h=[int]$sub.height}
  }
 }
 $textures=@{}
 foreach($t in [SoulsFormats.TPF]::Read($q.tpf).Textures){
  $dds=[SoulsFormats.DDS]::new($t.Bytes)
  $textures[$t.Name.ToLowerInvariant()]=@($dds.dwWidth,$dds.dwHeight)
 }
 foreach($hit in $hits.Values){
  $name=[IO.Path]::GetFileNameWithoutExtension(($hit.imagePath -replace '\\','/').Split('/')[-1]).ToLowerInvariant()
  $hit.texture=$textures[$name]
 }
 $result+=@{quality=$q.quality;layout=$q.layout;icons=$hits}
}
ConvertTo-Json -InputObject $result -Depth 8|Set-Content -LiteralPath $Output -Encoding utf8
