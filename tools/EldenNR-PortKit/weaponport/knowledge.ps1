# Knowledge (training-ground medium) icons MENU_Knowledge_<icon>.tpf.dcx out of ER's 00_solo tpfbhd/tpfbdt.
# Job: {"out": dir, "items": [{"quality": "h", "bhd": path, "bdt": path, "loose": [dir]?, "ids": [12246, ...]}]} -> <out>/knowledge-members.json
# Lifted from melee-a  knowledge.ps1 (paths and icon IDs became inputs).
param([string]$Job)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false)
$P="$PSScriptRoot/../../.." 
[Reflection.Assembly]::LoadFrom("$P/tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll")|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load("$P/tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll")
$spec=Get-Content -LiteralPath $Job -Raw -Encoding utf8|ConvertFrom-Json
New-Item -ItemType Directory $spec.out -Force|Out-Null
$results=@()
foreach($item in $spec.items){
 $reader=$null
 try{
  foreach($id in $item.ids){
   $name='MENU_Knowledge_'+([int]$id).ToString('00000')+'.tpf.dcx'
   # a mod whose setup tool deploys the pictures (ERTE menu/deploy/projects/*/solo) ships them loose: `loose` dirs first
   $loose=@(@($item.loose)|Where-Object {$_}|ForEach-Object {Join-Path $_ $name}|Where-Object {Test-Path -LiteralPath $_})
   if($loose.Count){$bytes=[IO.File]::ReadAllBytes($loose[0])}else{
    if($null -eq $reader){$reader=[SoulsFormats.BXF4Reader]::new($item.bhd,$item.bdt)}
    $found=@($reader.Files|Where-Object {[IO.Path]::GetFileName($_.Name) -ieq $name})
    if($found.Count -ne 1){throw "Knowledge source is not unique: $name ($($found.Count))"}
    $bytes=$reader.ReadFile($found[0])}
   $path="$($spec.out)/$($item.quality)-$name";[IO.File]::WriteAllBytes($path,$bytes)
   $tpf=[SoulsFormats.TPF]::Read($bytes)
   if(@($tpf.Textures|Where-Object {$_.Name -ieq $name.Replace('.tpf.dcx','') -and $_.Bytes.Length}).Count -ne 1){throw "Knowledge texture is not closed: $name"}
   $results+=@{quality=$item.quality;iconId=[int]$id;name=$name;payload=$path;sha256=(Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant();status='PASS'}
  }
 }finally{if($reader){$reader.Dispose()}}
}
ConvertTo-Json -InputObject @($results) -Depth 8|Set-Content -Encoding utf8 "$($spec.out)/knowledge-members.json"
Write-Output "KNOWLEDGE $($results.Count)"
