param([string]$PlanPath)
# ER hk2018 motion -> NR self-contained binary (TYPE section, no TCRF); canonical XML graph must not drift.
# Lifted from the melee5  Work script so batches stop depending on that Work directory.
$ErrorActionPreference='Stop'
$lib="$PSScriptRoot/../../../tools/HKLib.CLI-0.13" 
foreach($n in @('HKLib.dll','HKLib.Reflection.dll','HKLib.Serialization.dll')) {[System.Reflection.Assembly]::LoadFrom((Join-Path $lib $n)) | Out-Null}
try{$sourceRegistry=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load((Join-Path $lib 'Res/HavokTypeRegistry20180100.xml'))}catch{Write-Output $_.Exception.ToString();throw}
$targetRegistry=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load((Join-Path $lib 'Res/HavokTypeRegistry20180100_Nightreign.xml'))
$xml=[HKLib.Serialization.hk2018.Xml.HavokXmlSerializer]::new($targetRegistry)
function GraphHash($root){
 $ms=[System.IO.MemoryStream]::new()
 try{$xml.Write($root,$ms);return [Convert]::ToHexString([System.Security.Cryptography.SHA256]::HashData($ms.ToArray())).ToLowerInvariant()}finally{$ms.Dispose()}
}
$plan=Get-Content -LiteralPath $PlanPath -Raw -Encoding utf8 | ConvertFrom-Json
$results=[System.Collections.Generic.List[object]]::new()
foreach($item in $plan.items){
 try {
  if(Test-Path -LiteralPath $item.output){throw "Occupied output $($item.output)"}
  $reader=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($sourceRegistry)
  if($item.compendium){$s=[System.IO.File]::OpenRead($item.compendium);try{$reader.LoadCompendium($s)}finally{$s.Dispose()}}
  $s=[System.IO.File]::OpenRead($item.input);try{$objects=@($reader.ReadAllObjects($s))}finally{$s.Dispose()}
  $root=$objects | Where-Object {$_.GetType().Name -eq 'hkRootLevelContainer'} | Select-Object -First 1
  if($null -eq $root){throw 'No hkRootLevelContainer root'}
  $before=GraphHash $root
  $writer=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($targetRegistry)
  $s=[System.IO.File]::Create($item.output);try{$writer.Write($root,$s)}finally{$s.Dispose()}
  $rereader=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($targetRegistry)
  $s=[System.IO.File]::OpenRead($item.output);try{$afterObjects=@($rereader.ReadAllObjects($s))}finally{$s.Dispose()}
  $afterRoot=$afterObjects | Where-Object {$_.GetType().Name -eq 'hkRootLevelContainer'} | Select-Object -First 1
  $after=GraphHash $afterRoot
  $bytes=[System.IO.File]::ReadAllBytes($item.output)
  $ascii=[System.Text.Encoding]::ASCII.GetString($bytes)
  if($before -ne $after){throw 'Canonical NR XML graph drift'}
  if($ascii.Contains('TCRF')){throw 'Output still contains TCRF'}
  if(-not $ascii.Contains('TYPE')){throw 'Output missing self-contained TYPE'}
  $results.Add([pscustomobject]@{input=$item.input;output=$item.output;status='PASS';objectCount=$objects.Count;readbackObjectCount=$afterObjects.Count;canonicalGraphSha256=$after;sha256=(Get-FileHash -LiteralPath $item.output -Algorithm SHA256).Hash.ToLowerInvariant();hasTCRF=$false;hasTYPE=$true})
 }catch{
  $results.Add([pscustomobject]@{input=$item.input;output=$item.output;status='FAIL';error=$_.Exception.Message})
 }
 if($results.Count % 30 -eq 0){Write-Output "Converted $($results.Count)/$($plan.items.Count)"}
}
$results | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $plan.report -Encoding utf8
Write-Output "Converted $($results.Count), failures $(($results | Where-Object status -eq FAIL).Count), report $($plan.report)"
