param([Parameter(Mandatory)][string]$Request,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Request -Raw -Encoding utf8|ConvertFrom-Json
[Reflection.Assembly]::LoadFrom((Join-Path $c.project 'tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll'))|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $c.project 'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll'))
$result=@()
foreach($bank in $c.banks){
 $icons=@{}; $reader=$null
 try {
  if(-not $bank.header -or -not $bank.data){throw '缺少该菜单图档'}
  $reader=[SoulsFormats.BXF4Reader]::new($bank.header,$bank.data)
  foreach($id in $c.icons){
   $name='MENU_Knowledge_'+([int]$id).ToString('00000')
   $matches=@($reader.Files|Where-Object {[IO.Path]::GetFileName($_.Name) -ieq ($name+'.tpf.dcx')})
   $entry=@{valid=$false;reason='主图档缺少对应 Knowledge 条目'}
   if($matches.Count -gt 1){$entry.reason='对应 Knowledge 条目重复'}
   if($matches.Count -eq 1){
    $entry.member=$matches[0].Name
    try {
     $bytes=$reader.ReadFile($matches[0]);$tpf=[SoulsFormats.TPF]::Read($bytes)
     $texture=@($tpf.Textures|Where-Object Name -IEQ $name)
     if($texture.Count -eq 1 -and $texture[0].Bytes.Length -gt 0){$entry.valid=$true;$entry.reason='主图档条目与内部贴图存在'}
     else {$entry.reason='Knowledge TPF 缺少同名非空贴图'}
    } catch {$entry.reason='Knowledge TPF 读取失败：'+$_.Exception.Message}
   }
   $icons[[string]$id]=$entry
  }
 } catch {
  foreach($id in $c.icons){$icons[[string]$id]=@{valid=$false;reason=$_.Exception.Message}}
 } finally {if($reader){$reader.Dispose()}}
 $result+=@{quality=$bank.quality;header=$bank.header;data=$bank.data;icons=$icons}
}
ConvertTo-Json -InputObject $result -Depth 12|Set-Content -LiteralPath $Output -Encoding utf8
