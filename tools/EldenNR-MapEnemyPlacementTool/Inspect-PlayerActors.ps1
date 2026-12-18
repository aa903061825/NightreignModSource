[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$MapDirectory,
 [Parameter(Mandatory=$true)][string]$Output,
 [int]$ProfileMinimum=0,
 [int]$ProfileMaximum=[int]::MaxValue
)
$ErrorActionPreference='Stop'
if($ProfileMinimum-lt0-or$ProfileMaximum-lt$ProfileMinimum){throw 'Invalid profile range.'}
if(Test-Path -LiteralPath $Output){throw 'Use a fresh output file.'}
$runtime=Join-Path $PSScriptRoot 'bin/Release/net10.0'
foreach($dll in @(Get-ChildItem -LiteralPath $runtime -Filter '*.dll')){
 if($dll.Name-ne'oo2core_9_win64.dll'){[Reflection.Assembly]::LoadFrom($dll.FullName)|Out-Null}
}
[Runtime.InteropServices.NativeLibrary]::Load((Join-Path $runtime 'oo2core_9_win64.dll'))|Out-Null
$rows=[Collections.Generic.List[object]]::new();$files=[Collections.Generic.List[object]]::new()
$originalDirectory=[Environment]::CurrentDirectory
try{
[Environment]::CurrentDirectory=$runtime
foreach($file in @(Get-ChildItem -LiteralPath $MapDirectory -Filter '*.msb.dcx' | Sort-Object Name)){
 $before=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
 $map=[SoulsFormats.MSB_NR]::Read($file.FullName)
 foreach($part in $map.Parts.Enemies){
  if($part.CharaInitParamId-ge$ProfileMinimum-and$part.CharaInitParamId-le$ProfileMaximum){
   $rows.Add([ordered]@{map=$file.Name;name=$part.Name;model=$part.ModelName;entity=$part.EntityData.EntityID;npc=$part.NpcParamId;think=$part.NpcThinkParamId;profile=$part.CharaInitParamId;talk=$part.TalkID})
  }
 }
 if((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()-ne$before){throw 'Source map changed during inspection.'}
 $files.Add(@{path=$file.FullName;sha256=$before})
}
}finally{[Environment]::CurrentDirectory=$originalDirectory}
if(-not$files.Count){throw 'No MSB files found.'}
$report=[ordered]@{status='PASS';schema='EldenNR.PlayerActorMapInspection.v1';profileMinimum=$ProfileMinimum;profileMaximum=$ProfileMaximum;readOnly=$true;mapCount=$files.Count;rowCount=$rows.Count;maps=$files;actors=$rows}
$absolute=[IO.Path]::GetFullPath($Output);[IO.Directory]::CreateDirectory((Split-Path -Parent $absolute))|Out-Null
[IO.File]::WriteAllText($absolute,($report|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
Write-Output ('PLAYER_ACTOR_INSPECT_PASS|maps='+$files.Count+'|actors='+$rows.Count+'|readOnly=true')
