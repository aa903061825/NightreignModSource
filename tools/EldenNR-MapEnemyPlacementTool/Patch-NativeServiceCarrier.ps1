[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Config,[Parameter(Mandatory=$true)][string]$Report)
$ErrorActionPreference='Stop'; Set-StrictMode -Version Latest
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8|ConvertFrom-Json
function Get-CarrierInputHash([string]$p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($key in @('sourceMap','donorMap','outputMap')){if(![IO.Path]::IsPathFullyQualified([string]$c.$key)){throw "Absolute path required: $key"}}
if((Get-CarrierInputHash $c.sourceMap) -ne $c.expectedSourceSha256 -or (Get-CarrierInputHash $c.donorMap) -ne $c.expectedDonorSha256){throw 'Source or native-donor identity changed'}
if(Test-Path -LiteralPath $c.outputMap){throw 'New output required; in-place overwrite forbidden'}
Add-Type -Path "$PSScriptRoot/bin/Release/net10.0/Andre.SoulsFormats.dll"
[Environment]::CurrentDirectory="$PSScriptRoot/bin/Release/net10.0"
$m=[SoulsFormats.MSB_NR]::Read([string]$c.sourceMap);$d=[SoulsFormats.MSB_NR]::Read([string]$c.donorMap)
$donors=@($d.Parts.Enemies|Where-Object {$_.EntityData.EntityID -eq $c.donorEntityId})
if($donors.Count -ne 1){throw 'Native donor must identify one enemy part'}
$donor=$donors[0]
if($donor.ModelName -ne $c.expectedDonorModel -or $donor.NpcThinkParamId -ne $c.expectedDonorThink){throw 'Unexpected donor model/Think identity'}
$dm=@($d.Models.Enemies|Where-Object Name -eq $donor.ModelName);if($dm.Count -ne 1){throw 'Native model record missing'}
$originalBytes=$m.Write();$seen=@{};$saved=@();$newExpected=@()
foreach($e in $c.edits){
 foreach($prop in $e.PSObject.Properties.Name){if($prop -notin @('entityId','expectedNpcParamId','expectedModel','expectedThink')){throw "Unsupported edit field $prop"}}
 if($seen.ContainsKey([string]$e.entityId)){throw 'Repeated entity'};$seen[[string]$e.entityId]=$true
 $parts=@($m.Parts.Enemies|Where-Object {$_.EntityData.EntityID -eq $e.entityId})
 if($parts.Count -ne 1){throw 'Missing or ambiguous target entity'};$p=$parts[0]
 if($p.NpcParamId -ne $e.expectedNpcParamId -or $p.ModelName -ne $e.expectedModel -or $p.NpcThinkParamId -ne $e.expectedThink){throw 'Stale target identity'}
 $saved+=@{id=$e.entityId;model=$p.ModelName;think=$p.NpcThinkParamId;scale=$p.Scale}
 $p.ModelName=$donor.ModelName;$p.NpcThinkParamId=$donor.NpcThinkParamId;$p.Scale=$donor.Scale
 $newExpected+=@{id=$e.entityId;json=($p|ConvertTo-Json -Depth 70 -Compress)}
}
$added=$false;$models=@($m.Models.Enemies|Where-Object Name -eq $donor.ModelName)
if($models.Count -gt 1){throw 'Ambiguous model'}
if(!$models.Count){$m.Models.Enemies.Add($dm[0].DeepCopy());$added=$true}
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $c.outputMap));$m.Write([string]$c.outputMap)
$r=[SoulsFormats.MSB_NR]::Read([string]$c.outputMap)
foreach($e in $newExpected){$p=@($r.Parts.Enemies|Where-Object {$_.EntityData.EntityID -eq $e.id})[0];if(($p|ConvertTo-Json -Depth 70 -Compress) -cne $e.json){throw 'Selected part readback differs'}}
foreach($e in $saved){$p=@($r.Parts.Enemies|Where-Object {$_.EntityData.EntityID -eq $e.id})[0];$p.ModelName=$e.model;$p.NpcThinkParamId=$e.think;$p.Scale=$e.scale}
if($added){$x=@($r.Models.Enemies|Where-Object Name -eq $donor.ModelName)[0];[void]$r.Models.Enemies.Remove($x)}
$a=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($originalBytes));$b=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($r.Write()))
if($a -cne $b){throw 'Restoring selected fields did not restore original canonical map'}
$result=@{status='PASS';source=$c.sourceMap;sourceSha256=$c.expectedSourceSha256;output=$c.outputMap;outputSha256=(Get-CarrierInputHash $c.outputMap);donorMap=$c.donorMap;donorEntityId=$c.donorEntityId;donorModel=$donor.ModelName;donorThink=$donor.NpcThinkParamId;selectedEntities=@($saved.id);changedFields=@('ModelName','NpcThinkParamId','Scale');addedNativeModelRecord=$added;allOtherCanonicalBytesPreserved=$true;gameplayVerified=$false}
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $Report));[IO.File]::WriteAllText($Report,($result|ConvertTo-Json -Depth 10),[Text.UTF8Encoding]::new($false));Write-Output "CARRIER_READBACK_PASS parts=$($saved.Count) model=$($donor.ModelName) think=$($donor.NpcThinkParamId)"
