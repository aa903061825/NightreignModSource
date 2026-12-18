[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config,[Parameter(Mandatory)][string]$Report)
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$c=Get-Content -LiteralPath $Config -Raw -Encoding UTF8|ConvertFrom-Json
foreach($k in $c.PSObject.Properties.Name){if($k -notin @('sourceMap','outputMap','expectedSourceSha256','enemies')){throw "Unknown config field $k"}}
$src=[IO.Path]::GetFullPath([string]$c.sourceMap);$out=[IO.Path]::GetFullPath([string]$c.outputMap)
if($src -eq $out -or (Test-Path -LiteralPath $out)){throw 'Output must be new and distinct'}
$hash=(Get-FileHash $src -Algorithm SHA256).Hash
if($hash -ine [string]$c.expectedSourceSha256){throw 'Stale source hash'}
Add-Type -Path (Join-Path $PSScriptRoot 'bin/Release/net10.0/Andre.SoulsFormats.dll')
[Environment]::CurrentDirectory=Join-Path (Split-Path $PSScriptRoot -Parent) 'WitchyBND-3.0.1.0'
$m=[SoulsFormats.MSB_NR]::Read($src)
# SoulsFormats resolves these absolute part indices on fresh read. Compare their
# referenced part identities, not shifted physical indices after deleting parts.
function NormalizeIndices($v,[string[]]$names,[string]$key=''){
 if($v -is [System.Collections.IDictionary]){foreach($k in @($v.Keys)){$v[$k]=NormalizeIndices $v[$k] $names ([string]$k)};return ,$v}
 if($v -is [System.Collections.IList]){for($i=0;$i -lt $v.Count;$i++){$v[$i]=NormalizeIndices $v[$i] $names $key};return ,$v}
 if($key -match '^PartIndex[2-6]$' -and $v -is [ValueType] -and [long]$v -ge 0){if([long]$v -ge $names.Count){throw "Part reference out of range $key=$v"};return 'PART:'+ $names[[int]$v]}
 return $v
}
function Snapshot($map,[string[]]$names){
 $obj=@{Models=@($map.Models.GetEntries());Events=@($map.Events.GetEntries());Regions=@($map.Regions.GetEntries());Parts=@($map.Parts.GetEntries())}
 $tree=$obj|ConvertTo-Json -Depth 90 -Compress|ConvertFrom-Json -AsHashtable
 $normalized=NormalizeIndices $tree $names
 return ($normalized|ConvertTo-Json -Depth 95 -Compress)
}
$originalNames=[string[]]@($m.Parts.GetEntries()|ForEach-Object Name);$removed=@();$seen=@{}
foreach($e in @($c.enemies)){
 foreach($k in $e.PSObject.Properties.Name){if($k -notin @('entityId','expectedNpcParamId')){throw "Unknown enemy field $k"}}
 $id=[uint32]$e.entityId;if($seen.ContainsKey($id)){throw 'Duplicate selection'};$seen[$id]=$true
 $hits=@($m.Parts.Enemies|Where-Object {$_.EntityData.EntityID -eq $id})
 if($hits.Count -ne 1 -or $hits[0].NpcParamID -ne [int]$e.expectedNpcParamId){throw "Missing, ambiguous, or stale enemy $id"}
 $part=$hits[0];$removed+=@{index=$m.Parts.Enemies.IndexOf($part);entityId=$id;name=$part.Name;npc=$part.NpcParamID}
}
if($removed.Count -eq 0){throw 'No explicit selections'}
$names=@($removed|ForEach-Object name)
$all=@($m.Events.GetEntries())+@($m.Regions.GetEntries())+@($m.Parts.GetEntries()|Where-Object {$_.Name -notin $names})
foreach($entry in $all){$j=$entry|ConvertTo-Json -Depth 80 -Compress;foreach($name in $names){$literal=ConvertTo-Json -InputObject ([string]$name) -Compress;if($j.Contains($literal)){throw "Retained MSB entry references removed part $name : $($entry.Name)"}}}
foreach($r in ($removed|Sort-Object index -Descending)){$m.Parts.Enemies.RemoveAt([int]$r.index)}
$expected=Snapshot $m $originalNames
[void][IO.Directory]::CreateDirectory((Split-Path $out -Parent));$m.Write($out)
$read=[SoulsFormats.MSB_NR]::Read($out);$actual=Snapshot $read ([string[]]@($read.Parts.GetEntries()|ForEach-Object Name))
if($actual -cne $expected){[IO.File]::WriteAllText($Report+'.expected.json',$expected);[IO.File]::WriteAllText($Report+'.actual.json',$actual);throw 'Unselected map entry/reference semantics changed'}
if(@($read.Parts.Enemies|Where-Object {$_.EntityData.EntityID -in @($removed.entityId)}).Count){throw 'Removed enemy remains'}
$result=[ordered]@{status='PASS';source=$src;sourceSha256=$hash;output=$out;outputSha256=(Get-FileHash $out -Algorithm SHA256).Hash;removed=$removed;unselectedSemanticPreserved=$true;partIndexReferenceIdentitiesVerified=$true;freshFileReadback=$true}
[void][IO.Directory]::CreateDirectory((Split-Path ([IO.Path]::GetFullPath($Report)) -Parent));[IO.File]::WriteAllText($Report,($result|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
Write-Output "STANDALONE_ENEMY_REMOVAL_PASS count=$($removed.Count)"
