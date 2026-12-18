[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config,[Parameter(Mandatory)][string]$Report)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$c=Get-Content -LiteralPath $Config -Raw -Encoding UTF8|ConvertFrom-Json
foreach($k in $c.PSObject.Properties.Name){if($k -notin @('source','output','expectedSourceSha256','entries')){throw "Unknown config field $k"}}
$source=[IO.Path]::GetFullPath([string]$c.source);$output=[IO.Path]::GetFullPath([string]$c.output)
if($source -eq $output -or (Test-Path -LiteralPath $output)){throw 'Output must be new and distinct'}
$inputHash=(Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
if($inputHash -ine [string]$c.expectedSourceSha256){throw 'Stale source hash'}
$asm=Join-Path $PSScriptRoot 'bin/Release/net10.0/Andre.SoulsFormats.dll'
Add-Type -Path $asm
[Environment]::CurrentDirectory=Join-Path (Split-Path $PSScriptRoot -Parent) 'WitchyBND-3.0.1.0'
if(-not ('NRFlagAllocationCodecV1' -as [type])){
 Add-Type -ReferencedAssemblies $asm -TypeDefinition @'
using System;
using SoulsFormats;
public static class NRFlagAllocationCodecV1 {
 public static byte[] Decode(byte[] source,out string compression) { DCX.Type type; byte[] b=DCX.Decompress(source,out type);compression=type.ToString();return b; }
 public static byte[] Encode(byte[] source,string compression) {return DCX.Compress(source,Enum.Parse<DCX.Type>(compression));}
}
'@
}
$compression='';$original=[NRFlagAllocationCodecV1]::Decode([IO.File]::ReadAllBytes($source),[ref]$compression)
if(@($original|Where-Object {$_ -gt 127}).Count){throw 'Expected ASCII CSV allocation list'}
$text=[Text.Encoding]::ASCII.GetString($original);$records=@();$slots=@{};$maps=@{}
foreach($line in ($text -split '\r?\n')){
 if([string]::IsNullOrWhiteSpace($line)){continue}
 if($line -notmatch '^(\d+),(m\d{2}_\d{2}_\d{2}_\d{2}),(\d+)$'){throw "Unsupported native record: $line"}
 $slot=[int]$Matches[1];$map=$Matches[2];$mode=[int]$Matches[3]
 if($slots.ContainsKey($slot) -or $maps.ContainsKey($map)){throw 'Ambiguous native allocation list'}
 $slots[$slot]=$true;$maps[$map]=$true;$records+=@{slot=$slot;map=$map;mode=$mode}
}
$new=@()
foreach($e in @($c.entries)){
 foreach($k in $e.PSObject.Properties.Name){if($k -notin @('slot','map','mode')){throw "Unknown entry field $k"}}
 $slot=[int]$e.slot;$map=[string]$e.map;$mode=[int]$e.mode
 if($slot -lt 0 -or $map -notmatch '^m\d{2}_\d{2}_00_00$' -or $mode -ne 0){throw 'Only explicit legacy-map slot, block, and native mode 0 are supported'}
 if($slots.ContainsKey($slot) -or $maps.ContainsKey($map)){throw 'Allocation slot/map already exists'}
 $slots[$slot]=$true;$maps[$map]=$true;$new+=@{slot=$slot;map=$map;mode=$mode}
}
if($new.Count -eq 0){throw 'No requested allocation entries'}
if(-not $text.EndsWith("`n")){$text+="`r`n"}
foreach($e in $new){$text+="$($e.slot),$($e.map),$($e.mode)`r`n"}
$desired=[Text.Encoding]::ASCII.GetBytes($text);$encoded=[NRFlagAllocationCodecV1]::Encode($desired,$compression)
$checkType='';$decoded=[NRFlagAllocationCodecV1]::Decode($encoded,[ref]$checkType)
if($checkType -cne $compression -or [Convert]::ToBase64String($decoded) -cne [Convert]::ToBase64String($desired)){throw 'Compression roundtrip mismatch'}
if(-not $text.StartsWith([Text.Encoding]::ASCII.GetString($original))){throw 'Native records changed'}
[void][IO.Directory]::CreateDirectory((Split-Path $output -Parent));[IO.File]::WriteAllBytes($output,$encoded)
$againType='';$again=[NRFlagAllocationCodecV1]::Decode([IO.File]::ReadAllBytes($output),[ref]$againType)
if([Convert]::ToBase64String($again) -cne [Convert]::ToBase64String($desired)){throw 'File readback mismatch'}
$result=[ordered]@{status='PASS';source=$source;sourceSha256=$inputHash;output=$output;outputSha256=(Get-FileHash $output -Algorithm SHA256).Hash;compression=$compression;nativeRecordsPreserved=$records.Count;addedEntries=$new;rawPrefixPreserved=$true;freshFileReadback=$true;gameplayVerified=$false}
[void][IO.Directory]::CreateDirectory((Split-Path ([IO.Path]::GetFullPath($Report)) -Parent));[IO.File]::WriteAllText($Report,($result|ConvertTo-Json -Depth 15),[Text.UTF8Encoding]::new($false))
Write-Output "FLAG_ALLOCATION_READBACK_PASS native=$($records.Count) added=$($new.Count)"
