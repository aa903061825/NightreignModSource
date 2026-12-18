[CmdletBinding()]
param([Parameter(Mandatory)][string]$CandidateRoot,[Parameter(Mandatory)][string]$ProfilePath,[Parameter(Mandatory)][string]$ReportPath)
# Source-bound visual-edit guard: retain event order, timing, payload, group
# semantics and group-sharing topology for every event outside excludedTypes.
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$request=@{projectRoot=$project};$utf8=[Text.UTF8Encoding]::new($false)
. "$project/tools/EldenNR-ComponentReplay/owner_common.ps1"
$checks=[Collections.Generic.List[object]]::new();$errors=[Collections.Generic.List[string]]::new()
function EventState($t,$a,$excluded){
 $groups=[Collections.Generic.Dictionary[object,int]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance)
 $events=@(foreach($e in $a.Events){
  if($e.Type-in$excluded){continue}
  $group=$null;$index=-1
  if($null-ne$e.Group){
   if(-not$groups.ContainsKey($e.Group)){$groups.Add($e.Group,$groups.Count)}
   $index=$groups[$e.Group];$group=@{type=$e.Group.GroupType;data=$e.Group.GroupData}
  }
  $p=[byte[]]$e.GetParameterBytes($t.BigEndian);$length=$p.Length
  # SoulsFormats aligns terminal payloads. Preserve all meaningful bytes.
  while($length-gt0-and$p[$length-1]-eq0){$length--}
  [ordered]@{type=$e.Type;unk04=$e.Unk04;start=[BitConverter]::SingleToInt32Bits($e.StartTime);end=[BitConverter]::SingleToInt32Bits($e.EndTime);parameters=[Convert]::ToHexString($p,0,$length);group=$group;sharingIndex=$index}
 })
 return ($events|ConvertTo-Json -Depth 20 -Compress)
}
try{
 $profile=Get-Content -Raw -LiteralPath $ProfilePath|ConvertFrom-Json -Depth 30
 Need ($profile.schema-ceq'EldenNR.TaeEventGroupPreservation.v1') 'Unsupported preservation profile'
 Need (@($profile.checks).Count-gt0-and@($profile.checks).Count-le128) 'Expected 1..128 source comparisons'
 Binder-Library
 $root=[IO.Path]::GetFullPath($CandidateRoot).TrimEnd('\')+'\';$binders=@{};$sources=@{}
 foreach($rule in $profile.checks){
  try{
   $rel=[string]$rule.binder;Need (-not[IO.Path]::IsPathRooted($rel)-and$rel-notmatch'(^|[\\/])\.\.([\\/]|$)') 'Unsafe candidate binder'
   $path=[IO.Path]::GetFullPath((Join-Path $root $rel));Need ($path.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) 'Candidate path escape'
   if(-not$binders.ContainsKey($path)){$binders[$path]=[SoulsFormats.BND4]::Read($path)}
   $members=@($binders[$path].Files|Where-Object {$_.ID-eq$rule.memberId-and[IO.Path]::GetFileName($_.Name)-ceq$rule.memberName})
   Need ($members.Count-eq1) 'Exact candidate TAE member absent/ambiguous'
   $target=[SoulsFormats.TAE]::Read($members[0].Bytes)
   $sp=[IO.Path]::GetFullPath([string]$rule.source.path)
   Need ((HashFile $sp)-ceq$rule.source.sha256) 'Source TAE changed'
   if(-not$sources.ContainsKey($sp)){$sources[$sp]=[SoulsFormats.TAE]::Read($sp)}
   $source=$sources[$sp];$sa=@($source.Animations|Where-Object ID -eq $rule.source.actionId);$ta=@($target.Animations|Where-Object ID -eq $rule.actionId)
   Need ($sa.Count-eq1-and$ta.Count-eq1) 'Exact source/candidate action absent/ambiguous'
   Need (($sa[0].MiniHeader|ConvertTo-Json -Compress)-ceq($ta[0].MiniHeader|ConvertTo-Json -Compress)) 'Motion miniheader changed'
   $excluded=@($rule.excludedTypes|ForEach-Object {[int]$_})
   Need (@($excluded|Where-Object {$_-notin@(118,790)}).Count-eq0) 'Only blade visuals may be excluded'
   Need ((EventState $source $sa[0] $excluded)-ceq(EventState $target $ta[0] $excluded)) 'SOURCE_EVENT_OR_GROUP_MISMATCH'
   if($rule.PSObject.Properties.Name-contains'requiredBladeTrail'){
    $trail=$rule.requiredBladeTrail
    Need ($trail.end-gt$trail.start-and$trail.start-ge0) 'Invalid required blade window'
    $matches=@($ta[0].Events|Where-Object {
     if($_.Type-ne118){return $false}
     $p=[byte[]]$_.GetParameterBytes($target.BigEndian)
     return ($p.Length-ge12-and-not$target.BigEndian-and[BitConverter]::ToInt32($p,0)-eq$trail.effectId-and[BitConverter]::ToInt16($p,4)-eq$trail.dummySource-and[BitConverter]::ToInt16($p,6)-eq$trail.baseDummy-and[BitConverter]::ToInt16($p,8)-eq$trail.tipDummy-and[BitConverter]::SingleToInt32Bits($_.StartTime)-eq[BitConverter]::SingleToInt32Bits([single]$trail.start)-and[BitConverter]::SingleToInt32Bits($_.EndTime)-eq[BitConverter]::SingleToInt32Bits([single]$trail.end))
    })
    Need ($matches.Count-eq1) 'REQUIRED_BLADE_TRAIL_WINDOW_MISSING_OR_AMBIGUOUS'
    if($trail.forbidDefaultTrailDisable){Need (@($ta[0].Events|Where-Object Type -eq 790).Count-eq0) 'DEFAULT_ENCHANT_TRAIL_DISABLED'}
   }
   $checks.Add(@{member=$rule.memberName;action=$rule.actionId;status='PASS'})
  }catch{$message="$($rule.memberName):$($rule.actionId): $($_.Exception.Message)";$errors.Add($message);$checks.Add(@{member=$rule.memberName;action=$rule.actionId;status='FAIL';error=$message})}
 }
}catch{$errors.Add($_.Exception.Message)}
$status=if($errors.Count){'FAIL'}else{'PASS'}
$result=@{schema='EldenNR.TaeEventGroupPreservation.Report.v1';status=$status;checks=@($checks);errors=@($errors);profileSha256=HashFile $ProfilePath;gameplayVerified=$false}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($ReportPath)))|Out-Null
[IO.File]::WriteAllText($ReportPath,($result|ConvertTo-Json -Depth 30),$utf8)
Write-Output "$status|tae-event-group-preservation|checks=$($checks.Count)|errors=$($errors.Count)"
if($errors.Count){exit 1}
