param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Out)
$src=$Source=[IO.Path]::GetFullPath($Source)
$out=[IO.Path]::GetFullPath($Out)
if(Test-Path "$out/chr/c4962.anibnd.dcx"){ throw "Choose a new output path" }
[void][IO.Directory]::CreateDirectory($out)
$ErrorActionPreference='Stop'
$v=$out
[Environment]::CurrentDirectory=$v
$tools=[IO.Path]::GetFullPath("$PSScriptRoot/../../../tools")
$lib="$tools/TaeEventDump/bin/Release/net8.0"
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib/oo2core_9_win64.dll")
Get-ChildItem $lib -File -Filter *.dll | Where-Object Name -ne 'oo2core_9_win64.dll' | ForEach-Object {[void][Reflection.Assembly]::LoadFrom($_.FullName)}
$name='chr/c4962.anibnd.dcx'
$bank=[SoulsFormats.BND4]::Read($src)
$member=$bank.Files | Where-Object ID -eq 3000000
$tae=[SoulsFormats.TAE]::Read($member.Bytes)
if($tae.ID -ne 204962){throw 'source ID'}
$changes=@()
foreach($anim in $tae.Animations){
 foreach($event in $anim.Events){
  if($event.Type -ne 96){continue}
  $raw=$event.GetParameterBytes($false)
  if([BitConverter]::ToInt32($raw,0) -ne 89121521){continue}
  if($anim.ID -notin 4003026,4020006 -or [BitConverter]::ToInt32($raw,4) -ne 30 -or $event.StartTime -ne 2.5 -or $event.EndTime -ne 7.5){throw 'Unexpected action'}
  [BitConverter]::GetBytes([int]89121526).CopyTo($raw,0)
  $event.SetParameterBytes($false,$raw,$false)
  $changes+=$anim.ID
 }
}
if(($changes -join ',') -ne '4003026,4020006'){throw 'Expected two complete beam calls'}
$member.Bytes=$tae.Write()
[void][IO.Directory]::CreateDirectory("$v/chr")
$bank.Write("$v/$name")
