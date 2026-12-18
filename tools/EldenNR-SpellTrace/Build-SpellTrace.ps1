[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$job=Get-Content -LiteralPath $RequestPath -Raw|ConvertFrom-Json
if(-not$job.effectIds.Count-or$job.effectIds.Count-gt64){throw 'Supply 1 to 64 exact effect IDs'}
foreach($id in $job.effectIds){if($id-lt1-or$id-gt[uint32]::MaxValue){throw 'Invalid effect ID'}}
[void][IO.Directory]::CreateDirectory($OutputDirectory);$OutputDirectory=(Resolve-Path -LiteralPath $OutputDirectory).Path
$iconNames=$false
if($job.PSObject.Properties['traceIconNames']){if($job.traceIconNames-isnot[bool]){throw 'traceIconNames must be a boolean'};$iconNames=$job.traceIconNames}
$iconLiteral=if($iconNames){'true'}else{'false'}
$iconIds=@(30005..30010)
if($job.PSObject.Properties['iconIds']){
 $iconIds=@($job.iconIds)
 if($iconIds.Count-lt1-or$iconIds.Count-gt64-or@($iconIds|Sort-Object -Unique).Count-ne$iconIds.Count){throw 'Supply 1 to 64 distinct icon IDs'}
 foreach($id in $iconIds){if(($id-isnot[int]-and$id-isnot[long])-or$id-lt0-or$id-gt65535){throw 'Invalid icon ID'}}
}
$iconPreimage=$null
if($iconNames){
 $gamePath=Join-Path $project 'inputs/nr/nightreign.exe'
 $bytes=[IO.File]::ReadAllBytes($gamePath);$pe=[BitConverter]::ToInt32($bytes,0x3c)
 if([BitConverter]::ToUInt32($bytes,$pe)-ne0x4550-or[BitConverter]::ToUInt32($bytes,$pe+8)-ne[uint32]$job.imageTimestamp-or[BitConverter]::ToUInt32($bytes,$pe+80)-ne[uint32]$job.imageSize){throw 'Icon trace game identity mismatch'}
 $sections=[BitConverter]::ToUInt16($bytes,$pe+6);$sectionStart=$pe+24+[BitConverter]::ToUInt16($bytes,$pe+20);$raw=-1
 for($i=0;$i-lt$sections;$i++){$s=$sectionStart+40*$i;$rva=[BitConverter]::ToUInt32($bytes,$s+12);$size=[BitConverter]::ToUInt32($bytes,$s+16);if(0x7863c0-ge$rva-and0x7863c0-lt($rva+$size)){$raw=[int](0x7863c0-$rva+[BitConverter]::ToUInt32($bytes,$s+20));break}}
 if($raw-lt0){throw 'Icon entry is outside executable raw sections'}
 $source=Get-Content "$PSScriptRoot/source/SpellTrace.cpp" -Raw
 $match=[regex]::Match($source,'IconBytes\[\]=\{([^}]+)\}')
 if(-not$match.Success){throw 'Icon source preimage declaration missing'}
 $expected=[byte[]]@([regex]::Matches($match.Groups[1].Value,'0x([a-fA-F0-9]{2})')|ForEach-Object {[Convert]::ToByte($_.Groups[1].Value,16)})
 $actual=[byte[]]$bytes[$raw..($raw+$expected.Length-1)]
 if([Convert]::ToHexString($actual)-cne[Convert]::ToHexString($expected)){throw 'Icon source guard differs from actual game bytes'}
 $iconPreimage=@{path=$gamePath;sha256=(Get-FileHash $gamePath).Hash.ToLowerInvariant();rva='0x7863c0';length=$expected.Length;bytes=[Convert]::ToHexString($actual).ToLowerInvariant();actualImageMatch=$true};$bytes=$null
}
$bulletTrace=$false;$bulletAttacks=@()
if($job.PSObject.Properties['traceBulletLifecycle']){
 if($job.traceBulletLifecycle-isnot[bool]){throw 'traceBulletLifecycle must be a boolean'}
 $bulletTrace=$job.traceBulletLifecycle
}
$rowIds=@();$rowLiterals=@();$nativeEntry=$false
if($job.PSObject.Properties['allowNativeBulletEntry']){if($job.allowNativeBulletEntry-isnot[bool]){throw 'Native entry flag must be bool'};$nativeEntry=$job.allowNativeBulletEntry}
if($bulletTrace){
 if($job.PSObject.Properties['bulletAttackIds']){$bulletAttacks=@($job.bulletAttackIds)}
 if($bulletAttacks.Count-gt16-or@($bulletAttacks|Sort-Object -Unique).Count-ne$bulletAttacks.Count){throw 'Invalid exact attack filters'}
 foreach($id in $bulletAttacks){if(($id-isnot[int]-and$id-isnot[long])-or$id-lt1-or$id-gt[int]::MaxValue){throw 'Invalid attack ID'}}
 foreach($row in @($job.bulletParameterRows)){
  if(!$row){continue}
  if(($row.rowId-isnot[int]-and$row.rowId-isnot[long])-or$row.rowId-lt1-or$row.rowId-gt[int]::MaxValue){throw 'Invalid parameter row ID'}
  $bytes=[IO.File]::ReadAllBytes($row.path)
  if($bytes.Length-ne348-or(Get-FileHash $row.path).Hash.ToLowerInvariant()-cne$row.sha256){throw 'Exact parameter row bytes mismatch'}
  $rowIds+=@($row.rowId);$rowLiterals+=@('{'+(($bytes|ForEach-Object{'0x{0:x2}'-f$_})-join',')+'}')
 }
 if($rowIds.Count-gt16-or@($rowIds|Sort-Object -Unique).Count-ne$rowIds.Count-or($rowIds.Count+$bulletAttacks.Count)-eq0){throw 'Supply exact bounded Bullet row or attack filters'}
 if([uint32]$job.imageTimestamp-ne1776344106-or[uint32]$job.imageSize-ne130405888){throw 'Bullet ABI image mismatch'}
 $game="$project/inputs/nr/nightreign.exe";$image=[IO.File]::ReadAllBytes($game);$pe=[BitConverter]::ToInt32($image,0x3c)
 if([BitConverter]::ToUInt32($image,$pe)-ne0x4550-or[BitConverter]::ToUInt32($image,$pe+8)-ne[uint32]$job.imageTimestamp-or[BitConverter]::ToUInt32($image,$pe+80)-ne[uint32]$job.imageSize){throw 'Actual Bullet image identity mismatch'}
 $sections=[BitConverter]::ToUInt16($image,$pe+6);$ss=$pe+24+[BitConverter]::ToUInt16($image,$pe+20);$guards=@()
 $header=Get-Content "$PSScriptRoot/source/BulletTrace.h" -Raw
 foreach($item in @(@{name='FlightBytes';rva=0x34ad90},@{name='GateBytes';rva=0x353df0})){
  $m=[regex]::Match($header,$item.name+'\[\]=\{([^}]+)\}')
  if(!$m.Success){throw 'Native source guard absent'}
  $wanted=[byte[]]@([regex]::Matches($m.Groups[1].Value,'0x([a-fA-F0-9]{2})')|ForEach-Object{[Convert]::ToByte($_.Groups[1].Value,16)})
  $raw=-1
  for($n=0;$n-lt$sections;$n++){$at=$ss+40*$n;$rva=[BitConverter]::ToUInt32($image,$at+12);$size=[BitConverter]::ToUInt32($image,$at+16);if($item.rva-ge$rva-and$item.rva-lt$rva+$size){$raw=[int]($item.rva-$rva+[BitConverter]::ToUInt32($image,$at+20));break}}
  if($raw-lt0){throw 'Guard outside image sections'};$actual=[byte[]]$image[$raw..($raw+$wanted.Length-1)]
  if([Convert]::ToHexString($actual)-cne[Convert]::ToHexString($wanted)){throw 'Native guard differs from measured executable'}
  $guards+=@{name=$item.name;rva=$item.rva;hex=[Convert]::ToHexString($actual).ToLowerInvariant();actualImageMatch=$true}
 }
 [IO.File]::WriteAllText("$OutputDirectory/native-preimage-readback.json",(@{status='PASS';gameSha256=(Get-FileHash $game).Hash.ToLowerInvariant();guards=$guards}|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false));$image=$null
}
$bulletLiteral=if($bulletTrace){'true'}else{'false'}
$wwiseTrace=$false;$wwisePositions=$false;$wwiseIds=@();$wwiseMax=128;$wwisePreimage=$null
if($job.PSObject.Properties['traceWwiseEvents']){if($job.traceWwiseEvents-isnot[bool]){throw 'traceWwiseEvents must be a boolean'};$wwiseTrace=$job.traceWwiseEvents}
if($job.PSObject.Properties['traceWwisePositions']){if($job.traceWwisePositions-isnot[bool]){throw 'traceWwisePositions must be a boolean'};$wwisePositions=$job.traceWwisePositions}
if($wwisePositions-and-not$wwiseTrace){throw 'Position observation requires selected Wwise Events'}
if($wwiseTrace){
 $wwiseIds=@($job.wwiseEventIds)
 if($wwiseIds.Count-lt1-or$wwiseIds.Count-gt64-or@($wwiseIds|Sort-Object -Unique).Count-ne$wwiseIds.Count){throw 'Supply 1 to 64 distinct Wwise Event IDs'}
 foreach($id in $wwiseIds){if(($id-isnot[int]-and$id-isnot[long])-or$id-lt1-or$id-gt[uint32]::MaxValue){throw 'Invalid Wwise Event ID'}}
 if($job.PSObject.Properties['wwiseMaxRecords']){$wwiseMax=$job.wwiseMaxRecords;if(($wwiseMax-isnot[int]-and$wwiseMax-isnot[long])-or$wwiseMax-lt40-or$wwiseMax-gt512){throw 'Wwise record cap must be 40 to 512'}}
 if([uint32]$job.imageTimestamp-ne1776344106-or[uint32]$job.imageSize-ne130405888){throw 'Wwise ABI image mismatch'}
 $game=Join-Path $project 'inputs/nr/nightreign.exe'
 if($job.PSObject.Properties['wwiseGameImagePath']){$game=[IO.Path]::GetFullPath([string]$job.wwiseGameImagePath)}
 $gameHash=(Get-FileHash -LiteralPath $game -Algorithm SHA256).Hash.ToLowerInvariant()
 if($gameHash-cne'9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'){throw 'Wwise observation requires the measured NR 9545 executable'}
 $image=[IO.File]::ReadAllBytes($game);$pe=[BitConverter]::ToInt32($image,0x3c)
 if([BitConverter]::ToUInt32($image,$pe)-ne0x4550-or[BitConverter]::ToUInt32($image,$pe+8)-ne[uint32]$job.imageTimestamp-or[BitConverter]::ToUInt32($image,$pe+80)-ne[uint32]$job.imageSize){throw 'Actual Wwise image identity mismatch'}
 $sections=[BitConverter]::ToUInt16($image,$pe+6);$ss=$pe+24+[BitConverter]::ToUInt16($image,$pe+20);$guards=@();$header=Get-Content "$PSScriptRoot/source/WwiseTrace.h" -Raw
 $points=@(@{name='PostBytes';rva=0x23c75a0});if($wwisePositions){$points+=@{name='PositionBytes';rva=0x23cc910}}
 foreach($item in $points){
  $m=[regex]::Match($header,$item.name+'\[\]=\{([^}]+)\}');if(!$m.Success){throw 'Wwise source guard absent'}
  $wanted=[byte[]]@([regex]::Matches($m.Groups[1].Value,'0x([a-fA-F0-9]{2})')|ForEach-Object{[Convert]::ToByte($_.Groups[1].Value,16)})
  $raw=-1
  for($n=0;$n-lt$sections;$n++){$at=$ss+40*$n;$rva=[BitConverter]::ToUInt32($image,$at+12);$size=[BitConverter]::ToUInt32($image,$at+16);if($item.rva-ge$rva-and$item.rva+$wanted.Length-le$rva+$size){$raw=[int]($item.rva-$rva+[BitConverter]::ToUInt32($image,$at+20));break}}
  if($raw-lt0){throw 'Wwise guard outside image sections'};$actual=[byte[]]$image[$raw..($raw+$wanted.Length-1)]
  if([Convert]::ToHexString($actual)-cne[Convert]::ToHexString($wanted)){throw 'Wwise native guard differs from measured executable'}
  $guards+=@{name=$item.name;rva=$item.rva;hex=[Convert]::ToHexString($actual).ToLowerInvariant();actualImageMatch=$true}
 }
 $wwisePreimage=@{status='PASS';game=$game;gameSha256=$gameHash;guards=$guards};$image=$null
 [IO.File]::WriteAllText("$OutputDirectory/wwise-preimage-readback.json",($wwisePreimage|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
}
$wwiseLiteral=if($wwiseTrace){'true'}else{'false'};$positionLiteral=if($wwisePositions){'true'}else{'false'}
$config="#pragma once`n#include <cstdint>`n#include <array>`nnamespace trace_config { constexpr std::uint32_t ImageTimestamp=$($job.imageTimestamp)U; constexpr std::uint32_t ImageSize=$($job.imageSize)U; constexpr bool IconNames=$iconLiteral; constexpr std::array<int,$($iconIds.Count)> IconIds={"+($iconIds-join',')+"}; constexpr bool BulletLifecycle=$bulletLiteral; constexpr std::array<std::uint32_t,$($bulletAttacks.Count)> BulletAttacks={"+($bulletAttacks-join',')+"}; constexpr std::uint32_t Effects[]={"+($job.effectIds-join',')+"}; }`n"
$traceEffects=$true;if($job.PSObject.Properties['traceEffects']){if($job.traceEffects-isnot[bool]){throw 'Effect observer flag must be bool'};$traceEffects=$job.traceEffects}
$nativeLiteral=if($nativeEntry){'true'}else{'false'};$effectLiteral=if($traceEffects){'true'}else{'false'}
$extra="constexpr bool TraceEffects=$effectLiteral; constexpr bool BulletNativeEntry=$nativeLiteral; constexpr std::size_t BulletRowBytes=348; constexpr std::array<int,$($rowIds.Count)> BulletRowIds={"+($rowIds-join',')+"}; constexpr std::array<std::array<unsigned char,348>,$($rowIds.Count)> BulletRows={{"+($rowLiterals-join',')+"}}; "
$config=$config.Replace('namespace trace_config {','namespace trace_config { '+$extra)
$wwiseExtra="constexpr bool WwiseEvents=$wwiseLiteral; constexpr bool WwisePositions=$positionLiteral; constexpr unsigned WwiseMaxRecords=$($wwiseMax)U; constexpr std::array<std::uint32_t,$($wwiseIds.Count)> WwiseEventIds={"+($wwiseIds-join',')+"}; "
$config=$config.Replace('namespace trace_config {','namespace trace_config { '+$wwiseExtra)

[IO.File]::WriteAllText("$OutputDirectory/TraceConfig.generated.h",$config,[Text.UTF8Encoding]::new($false))
$vs = & (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe') -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc = Get-ChildItem "$vs/VC/tools/MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sv = Get-ChildItem "$sdk/Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$vendor = Join-Path $PSScriptRoot '../deps/minhook'
$env:INCLUDE=@("$vc/include","$sdk/Include/$sv/ucrt","$sdk/Include/$sv/shared","$sdk/Include/$sv/um","$vendor/include","$project/tools/deps/native-headers",$OutputDirectory)-join';'
$env:LIB=@("$vc/lib/x64","$sdk/Lib/$sv/ucrt/x64","$sdk/Lib/$sv/um/x64")-join';'
$cl="$vc/bin/Hostx64/x64/cl.exe";$objects=@()
foreach($name in @('buffer','hook','trampoline','hde/hde64')){
 $obj="$OutputDirectory/"+$name.Replace('/','_')+'.obj';$objects+=$obj
 & $cl /nologo /O2 /MT /c /TC "/Fo$obj" "$vendor/src/$name.c" *> "$obj.log";if($LASTEXITCODE){throw "MinHook compilation failed: $name"}
}
& $cl /nologo /std:c++20 /EHsc /MT /W4 /WX /O2 /utf-8 /DTRACE_TEST "/Fe$OutputDirectory/trace-tests.exe" "/Fo$OutputDirectory/trace-tests.obj" "$PSScriptRoot/source/SpellTrace.cpp" $objects *> "$OutputDirectory/test-build.log"
if($LASTEXITCODE){throw 'Trace fixture compilation failed'}
& "$OutputDirectory/trace-tests.exe" *> "$OutputDirectory/test-results.log";if($LASTEXITCODE){throw "Trace fixture failed: $LASTEXITCODE"}
& $cl /nologo /std:c++20 /EHsc /MT /W4 /WX /O2 /utf-8 /LD "/Fe$OutputDirectory/NightreignSpellTrace.dll" "/Fo$OutputDirectory/SpellTrace.obj" "$PSScriptRoot/source/SpellTrace.cpp" $objects *> "$OutputDirectory/build.log"
if($LASTEXITCODE){throw 'Trace DLL compilation failed'}
@{status='PASS';request=$RequestPath;requestSha256=(Get-FileHash $RequestPath).Hash.ToLowerInvariant();sourceSha256=(Get-FileHash "$PSScriptRoot/source/SpellTrace.cpp").Hash.ToLowerInvariant();bulletSourceSha256=(Get-FileHash "$PSScriptRoot/source/BulletTrace.h").Hash.ToLowerInvariant();wwiseSourceSha256=(Get-FileHash "$PSScriptRoot/source/WwiseTrace.h").Hash.ToLowerInvariant();wwiseEvents=$wwiseTrace;wwisePositions=$wwisePositions;wwiseEventIds=$wwiseIds;wwiseMaxRecords=$wwiseMax;wwisePreimage=$wwisePreimage;bulletLifecycle=$bulletTrace;iconIds=$iconIds;iconPreimage=$iconPreimage;output="$OutputDirectory/NightreignSpellTrace.dll";sha256=(Get-FileHash "$OutputDirectory/NightreignSpellTrace.dll").Hash.ToLowerInvariant();fixture=(Get-Content "$OutputDirectory/test-results.log" -Raw);gameplayVerified=$false}|ConvertTo-Json -Depth 6|Set-Content "$OutputDirectory/report.json" -Encoding utf8
Get-Content "$OutputDirectory/test-results.log"
