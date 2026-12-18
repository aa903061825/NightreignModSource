param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Out)
$src=$Source=[IO.Path]::GetFullPath($Source)
$out=[IO.Path]::GetFullPath($Out)
if(Test-Path "$out/chr/c4962.anibnd.dcx"){ throw "Choose a new output path" }
[void][IO.Directory]::CreateDirectory($out)
$ErrorActionPreference='Stop'
[Environment]::CurrentDirectory=$out
$tools=[IO.Path]::GetFullPath("$PSScriptRoot/../../../tools")
$lib="$tools/TaeEventDump/bin/Release/net8.0"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib/oo2core_9_win64.dll")
Get-ChildItem $lib -File -Filter *.dll | Where-Object Name -ne 'oo2core_9_win64.dll' | ForEach-Object {[void][Reflection.Assembly]::LoadFrom($_.FullName)}
$bank=[SoulsFormats.BND4]::Read($source)
$member=$bank.Files | Where-Object ID -eq 3000000
$tae=[SoulsFormats.TAE]::Read($member.Bytes)
Write-Output "TAE $($tae.ID) $($tae.SkeletonName) $($tae.SibName)"
if($tae.ID -ne 204960){throw 'source ID'}
$tae.ID=204962
foreach($key in 'SkeletonName','SibName'){if($tae.$key){$tae.$key=$tae.$key.Replace('c4960','c4962')}}
$eyes=@{461320=89121520;461321=89121521;649600=89121524;649601=89121525}
$judges=@{810=970;820=971;830=972;962=973;963=974;964=975;965=976;966=977;4910=978;4920=979;4930=980}
$changes=@()
foreach($anim in $tae.Animations){
 foreach($event in $anim.Events){
  if($event.Type -notin 2,96){continue}
  $raw=$event.GetParameterBytes($false)
  $off=if($event.Type -eq 96){0}else{8}
  $old=[BitConverter]::ToInt32($raw,$off)
  $new=if($event.Type -eq 96){$eyes[$old]}else{$judges[$old]}
  if(!$new){continue}
  if([BitConverter]::ToInt32($raw,8-$off) -ne 30 -and $off -eq 8){throw 'Unexpected dummy'}
  if($off -eq 0 -and [BitConverter]::ToInt32($raw,4) -ne 30){throw 'Unexpected eye dummy'}
  [BitConverter]::GetBytes([int]$new).CopyTo($raw,$off)
  $event.SetParameterBytes($false,$raw,$false)
  $changes+=@([ordered]@{animation=$anim.ID;type=$event.Type;start=$event.StartTime;end=$event.EndTime;offset=$off;old=$old;new=$new})
 }
}
$changes | ConvertTo-Json -Depth 5 | Set-Content "$out/animation-plan.json" -Encoding utf8
$member.Bytes=$tae.Write()
foreach($m in $bank.Files){$m.Name=$m.Name.Replace('c4960','c4962')}
[IO.Directory]::CreateDirectory("$out/chr")|Out-Null
$bank.Write("$out/chr/c4962.anibnd.dcx")
"TAE events $($changes.Count) Files $($bank.Files.Count)"
