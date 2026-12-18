[CmdletBinding()]
param([Parameter(Mandatory)][string]$CandidateRoot,[Parameter(Mandatory)][string]$ProfilePath,[Parameter(Mandatory)][string]$ReportPath)
# Structural input-window gate. This does not execute the game or prove gameplay.
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$utf8=[Text.UTF8Encoding]::new($false)
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$request=@{projectRoot=$project}
. (Join-Path $project 'tools/EldenNR-ComponentReplay/owner_common.ps1')
$checks=[Collections.Generic.List[object]]::new();$errors=[Collections.Generic.List[string]]::new();$pins=[Collections.Generic.List[object]]::new()
function Covers([double]$start,[double]$end,$intervals){
 $cursor=$start
 foreach($span in @($intervals|Sort-Object start,end)){
  if($span.end-le$cursor){continue}
  if($span.start-gt$cursor){return $false}
  $cursor=[Math]::Max($cursor,[double]$span.end)
  if($cursor-ge$end){return $true}
 }
 return $false
}
try{
 $profile=Get-Content -LiteralPath $ProfilePath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 40
 Need ($profile.schema-ceq'EldenNR.TaeFollowupWindows.v1') 'Unknown followup-window profile'
 Need (@($profile.checks).Count-gt0-and@($profile.checks).Count-le64) 'Profile must declare 1..64 exact checks'
 Binder-Library
 $root=[IO.Path]::GetFullPath($CandidateRoot).TrimEnd('\')+'\';$binders=@{};$graphs=@{}
 foreach($rule in $profile.checks){
  $relative=[string]$rule.binder
  Need (-not[IO.Path]::IsPathRooted($relative)-and$relative-notmatch'(^|[\\/])\.\.([\\/]|$)') 'Unsafe relative binder path'
  $path=[IO.Path]::GetFullPath((Join-Path $root $relative))
  Need ($path.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) 'Binder escapes candidate'
  if(-not$binders.ContainsKey($path)){$binders[$path]=[SoulsFormats.BND4]::Read($path);$pins.Add(@{path=$path;sha256=(HashFile $path)})}
  $members=@($binders[$path].Files|Where-Object {$_.ID-eq[long]$rule.memberId-and[IO.Path]::GetFileName($_.Name)-ceq[string]$rule.memberName})
  Need ($members.Count-eq1) 'Missing or ambiguous exact TAE member'
  $tae=[SoulsFormats.TAE]::Read($members[0].Bytes)
  $actions=@($tae.Animations|Where-Object ID -eq ([long]$rule.actionId))
  Need ($actions.Count-eq1) 'Missing or ambiguous TAE action'
  $action=$actions[0];$windows=@();$permissions=@{}
  if($rule.PSObject.Properties.Name-contains'behaviorRoutes'){
   $route=$rule.behaviorRoutes;$bp=[string]$route.binder
   Need (-not[IO.Path]::IsPathRooted($bp)-and$bp-notmatch'(^|[\\/])\.\.([\\/]|$)') 'Unsafe behavior binder path'
   $bp=[IO.Path]::GetFullPath((Join-Path $root $bp));Need ($bp.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) 'Behavior escapes candidate'
   if(-not$graphs.ContainsKey($bp)){
    $bb=[SoulsFormats.BND4]::Read($bp);$pins.Add(@{path=$bp;sha256=(HashFile $bp)})
    $bm=@($bb.Files|Where-Object {$_.Name-match'[\\/]Behaviors[\\/]c0000.hkx$'})
    Need ($bm.Count-eq1) 'Missing or ambiguous player behavior'
    $tmp=Join-Path ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($ReportPath))) ('route-audit-'+[guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($tmp)|Out-Null
    [IO.File]::WriteAllBytes((Join-Path $tmp 'c0000.hkx'),$bm[0].Bytes)
    & (Join-Path $project 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe') inspect-named-graph (Join-Path $project 'tools/HKLib.CLI-0.13/Res/HavokTypeRegistry20180100_Nightreign.xml') (Join-Path $tmp 'c0000.hkx') (Join-Path $tmp 'graph.json') | Out-Null
    Need ($LASTEXITCODE-eq0) 'Behavior inspection failed'
    $graphs[$bp]=Get-Content (Join-Path $tmp 'graph.json') -Raw|ConvertFrom-Json -Depth 100
   }
   Need (@($route.nodeNames).Count-gt0) 'Behavior route names required'
   $hasTae=$false
   foreach($name in $route.nodeNames){
    $nodes=@($graphs[$bp].Nodes|Where-Object {$_.Name-ceq$name-and$_.Type-ceq'CustomManualSelectorGenerator'})
    Need ($nodes.Count-eq1) 'Missing or ambiguous behavior route node'
    Need ([string]$rule.memberName-match'^a([0-9]+)\.tae$') 'Cannot resolve TAE group from member basename'
    $f=$nodes[0].Fields;$expected=[long]$Matches[1]*1000000+[long]$rule.actionId
    Need ($f.m_offsetType-eq0-and[long]$f.m_animId-eq$expected) ('BEHAVIOR_TAE_ACTION_MISMATCH: '+$name+' actual='+$f.m_animId+' expected='+$expected)
    if($f.m_enableTae){$hasTae=$true}
   }
   Need $hasTae 'No declared route consumes TAE events'
  }
  $codes=@($rule.permissionCodes|ForEach-Object {[int]$_})
  Need ($codes.Count-gt0-and@($codes|Sort-Object -Unique).Count-eq$codes.Count) 'Permission codes must be nonempty and unique'
  foreach($code in $codes){$permissions[$code]=[Collections.Generic.List[object]]::new()}
  foreach($event in $action.Events){
   if($event.Type-ne0-and$event.Type-ne66){continue}
   $bytes=[byte[]]$event.GetParameterBytes($tae.BigEndian)
   Need ($bytes.Length-ge4-and-not$tae.BigEndian) 'Unsupported event payload or byte order'
   $id=[BitConverter]::ToInt32($bytes,0);$start=[double]$event.StartTime;$end=[double]$event.EndTime
   if(($event.Type-eq66-and$id-eq[long]$rule.markerId)-or($event.Type-eq0-and$id-in$codes)){
    Need ([double]::IsFinite($start)-and[double]::IsFinite($end)-and$end-gt$start) 'Invalid input-window times'
    $span=@{start=$start;end=$end}
    if($event.Type-eq66){$windows+=$span}else{$permissions[$id].Add($span)}
   }
  }
  Need ($windows.Count-gt0) 'Required followup marker is absent'
  if($rule.PSObject.Properties.Name-contains'requiredWindow'){
   $ws=[double]$rule.requiredWindow.start;$we=[double]$rule.requiredWindow.end
   Need ([double]::IsFinite($ws)-and[double]::IsFinite($we)-and$ws-ge0-and$we-gt$ws) 'Invalid required dispatch window'
   Need (Covers $ws $we $windows) 'Followup marker does not cover required dispatch window'
   $windows=@(@{start=$ws;end=$we})
  }
  foreach($window in $windows){foreach($code in $codes){
   $ok=Covers $window.start $window.end $permissions[$code]
   $checks.Add(@{binder=$relative;memberId=$rule.memberId;actionId=$rule.actionId;markerId=$rule.markerId;permissionCode=$code;start=$window.start;end=$window.end;status=$(if($ok){'PASS'}else{'FAIL'});permissionIntervals=@($permissions[$code])})
   if(-not$ok){$errors.Add('FOLLOWUP_MARKER_WITHOUT_INPUT_PERMISSION: '+$rule.memberName+':'+$rule.actionId+':'+$code)}
  }}
 }
 foreach($pin in $pins){Need ((HashFile $pin.path)-ceq$pin.sha256) 'Input changed during followup audit'}
}catch{$errors.Add($_.Exception.Message)}
$status=if($errors.Count){'FAIL'}else{'PASS'}
$result=@{schema='EldenNR.TaeFollowupWindows.Report.v1';status=$status;candidate=[IO.Path]::GetFullPath($CandidateRoot);profile=[IO.Path]::GetFullPath($ProfilePath);profileSha256=(HashFile $ProfilePath);inputs=@($pins);checks=@($checks);errors=@($errors);gameplayVerified=$false}
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($ReportPath)))|Out-Null
[IO.File]::WriteAllText($ReportPath,($result|ConvertTo-Json -Depth 30),$utf8)
Write-Output ($status+'|tae-followup-windows|checks='+$checks.Count+'|errors='+$errors.Count)
if($errors.Count){exit 1}
