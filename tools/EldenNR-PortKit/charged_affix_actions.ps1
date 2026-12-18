[CmdletBinding()]
param([Parameter(Mandatory)][string]$CandidateRoot,[Parameter(Mandatory)][string]$ProfilePath,[Parameter(Mandatory)][string]$ReportPath)
# Explicit action contract: check original NR conditional bullet events, including
# multiplicity and exact float-bit timing, without running the game.
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$request=@{projectRoot=$project};$utf8=[Text.UTF8Encoding]::new($false)
. "$project/tools/EldenNR-ComponentReplay/owner_common.ps1"
$checks=[Collections.Generic.List[object]]::new();$errors=[Collections.Generic.List[string]]::new()
function Key($judge,$state,$start,$end,$hex){return "$judge|$state|$start|$end|$hex"}
$root=[IO.Path]::GetFullPath($CandidateRoot).TrimEnd('\')+'\'
$reportFull=[IO.Path]::GetFullPath($ReportPath)
$profileFull=[IO.Path]::GetFullPath($ProfilePath)
Need (-not$reportFull.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)-and-not$reportFull.Equals($profileFull,[StringComparison]::OrdinalIgnoreCase)) 'Report must not overwrite candidate or profile'
try{
 $profile=Get-Content -Raw -LiteralPath $ProfilePath|ConvertFrom-Json -Depth 40
 Need ($profile.schema-ceq'EldenNR.ChargedAffixActions.v1') 'Unsupported charged affix profile'
 Need (@($profile.checks).Count-gt0-and@($profile.checks).Count-le512) 'Expected 1..512 explicit action checks'
 $rel=[string]$profile.binder
 Need (-not[IO.Path]::IsPathRooted($rel)-and$rel-notmatch'(^|[\\/])\.\.([\\/]|$)') 'Unsafe candidate binder'
 $path=[IO.Path]::GetFullPath((Join-Path $root $rel))
 Need ($path.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) 'Candidate path escape'
 Binder-Library
 $binder=[SoulsFormats.BND4]::Read($path);$taes=@{};$seen=@{}
 foreach($rule in $profile.checks){
  try{
   $identity="$($rule.memberId):$($rule.actionId)"
   Need (-not$seen.ContainsKey($identity)) 'Duplicate action contract';$seen[$identity]=$true
   $members=@($binder.Files|Where-Object {$_.ID-eq$rule.memberId-and[IO.Path]::GetFileName($_.Name)-ceq$rule.memberName})
   Need ($members.Count-eq1) 'Missing/ambiguous exact TAE member'
   if(-not$taes.ContainsKey($rule.memberId)){$taes[$rule.memberId]=[SoulsFormats.TAE]::Read($members[0].Bytes)}
   $t=$taes[$rule.memberId];$actions=@($t.Animations|Where-Object ID -eq $rule.actionId)
   Need ($actions.Count-eq1) 'Missing/ambiguous exact charged action'
   Need (@($rule.events).Count-gt0) 'Empty affix contract'
   $expected=@{};$actual=@{}
   foreach($e in $rule.events){
    $b=[Convert]::FromHexString([string]$e.parametersHex)
    Need ($b.Length-ge16-and[BitConverter]::ToInt32($b,8)-eq$e.judge-and[BitConverter]::ToInt16($b,14)-eq$e.state) 'Affix payload identity differs'
    Need ($e.judge-ge9000-and$e.judge-le9085-and$e.state-ge2200-and$e.state-lt2300) 'Contract is outside native charged affix emissions'
    $key=Key $e.judge $e.state $e.startBits $e.endBits $e.parametersHex
    if(-not$expected.ContainsKey($key)){$expected[$key]=0};$expected[$key]++
   }
   foreach($e in $actions[0].Events){
    if($e.Type-ne2){continue};$b=[byte[]]$e.GetParameterBytes($t.BigEndian)
    if($b.Length-lt16){continue};$judge=[BitConverter]::ToInt32($b,8);$state=[BitConverter]::ToInt16($b,14)
    if($judge-lt9000-or$judge-gt9085-or$state-lt2200-or$state-ge2300){continue}
    $key=Key $judge $state ([BitConverter]::SingleToInt32Bits($e.StartTime)) ([BitConverter]::SingleToInt32Bits($e.EndTime)) ([Convert]::ToHexString($b))
    if(-not$actual.ContainsKey($key)){$actual[$key]=0};$actual[$key]++
   }
   Need ($expected.Count-eq$actual.Count) 'Missing or unexpected native affix emission events'
   foreach($key in $expected.Keys){Need ($actual.ContainsKey($key)-and$actual[$key]-eq$expected[$key]) "Affix event timing/payload/multiplicity differs: $key"}
   $checks.Add(@{member=$rule.memberName;action=$rule.actionId;status='PASS';eventCount=@($rule.events).Count})
  }catch{$message="$($rule.memberName):$($rule.actionId): $($_.Exception.Message)";$errors.Add($message);$checks.Add(@{member=$rule.memberName;action=$rule.actionId;status='FAIL';error=$message})}
 }
}catch{$errors.Add($_.Exception.Message)}
$status=if($errors.Count){'FAIL'}else{'PASS'}
$profileHash=if(Test-Path -LiteralPath $ProfilePath -PathType Leaf){HashFile $ProfilePath}else{$null}
$result=@{schema='EldenNR.ChargedAffixActions.Report.v1';status=$status;checks=@($checks);errors=@($errors);profileSha256=$profileHash;gameplayVerified=$false}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($ReportPath)))|Out-Null
[IO.File]::WriteAllText($ReportPath,($result|ConvertTo-Json -Depth 40),$utf8)
Write-Output "$status|charged-affix-actions|checks=$($checks.Count)|errors=$($errors.Count)"
if($errors.Count){exit 1}
