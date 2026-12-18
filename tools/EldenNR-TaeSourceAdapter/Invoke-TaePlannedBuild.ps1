[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath)
# Explicit source-bound TAE construction. The plan owns all gameplay choices.
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$utf8=[Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding=$utf8
$req=Get-Content -LiteralPath $RequestPath -Raw -Encoding utf8|ConvertFrom-Json -Depth 100
function Need($ok,[string]$message){if(-not $ok){throw $message}}
function HB([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function HF([string]$p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
function Val($o,[string]$k,$d=$null){$p=$o.PSObject.Properties[$k];if($null-ne$p){return $p.Value};return $d}
Need ($req.schemaVersion-eq1) 'Unsupported planned TAE schema'
[void][Runtime.InteropServices.NativeLibrary]::Load([string]$req.oodlePath)
Add-Type -Path ([string]$req.soulsFormatsAssembly)
$containers=@{};$sources=@{}
foreach($s in $req.sources){
 Need (-not $sources.ContainsKey($s.id)) 'Duplicate source identity'
 if(-not $containers.ContainsKey($s.path)){
  Need ((HF $s.path)-ceq$s.sha256) "Source changed: $($s.path)"
  $containers[$s.path]=if([bool](Val $s 'binder' $false)){[SoulsFormats.BND4]::Read([string]$s.path)}else{[IO.File]::ReadAllBytes([string]$s.path)}
 }
 if([bool](Val $s 'binder' $false)){
  $files=@($containers[$s.path].Files|Where-Object{[IO.Path]::GetFileName($_.Name.Replace('\','/'))-ceq$s.member})
  Need ($files.Count-eq1) "Missing or ambiguous TAE member $($s.member)"
  $bytes=[byte[]]$files[0].Bytes
 }else{$bytes=[byte[]]$containers[$s.path]}
 $sources[$s.id]=@{bytes=$bytes;tae=[SoulsFormats.TAE]::Read($bytes)}
}
function A($reference){
 Need ($sources.ContainsKey($reference.source)) "Unknown source $($reference.source)"
 $a=@($sources[$reference.source].tae.Animations|Where-Object ID -eq $reference.action)
 Need ($a.Count-eq1) "Missing/ambiguous source action $($reference.source):$($reference.action)"
 return $a[0]
}
function E($reference){
 $a=A $reference;Need ($reference.index-ge0-and$reference.index-lt$a.Events.Count) 'Event index is out of range'
 $e=$a.Events[[int]$reference.index]
 Need ($e.Type-eq$reference.type) 'Source event type differs'
 $b=[byte[]]$e.GetParameterBytes($sources[$reference.source].tae.BigEndian)
 Need ((HB $b)-ceq$reference.parameterSha256) "Source event parameter hash differs: $($reference.source):$($reference.action)#$($reference.index); expected=$($reference.parameterSha256); actual=$(HB $b)"
 return $e
}
function EventState($tae,$event,$groups){
 $bytes=[byte[]]$event.GetParameterBytes($tae.BigEndian);$n=$bytes.Length;while($n-gt0-and$bytes[$n-1]-eq0){$n--}
 $hex=if($n){[Convert]::ToHexString($bytes,0,$n)}else{''}
 return [ordered]@{type=$event.Type;start=[BitConverter]::SingleToInt32Bits($event.StartTime);end=[BitConverter]::SingleToInt32Bits($event.EndTime);unk=$event.Unk04;hex=$hex;group=if($null-ne$event.Group){$groups.IndexOf($event.Group)}else{-1}}
}
function State($tae){
 $actions=@(foreach($a in $tae.Animations){[ordered]@{id=$a.ID;name=$a.AnimFileName;mini=$a.MiniHeader;groups=@($a.EventGroups|ForEach-Object{$_|ConvertTo-Json -Depth 10 -Compress});events=@($a.Events|ForEach-Object{EventState $tae $_ $a.EventGroups})}})
 [ordered]@{id=$tae.ID;format=[string]$tae.Format;eventBank=$tae.EventBank;flags=[Convert]::ToHexString($tae.Flags);bigEndian=$tae.BigEndian;skeleton=$tae.SkeletonName;sib=$tae.SibName;actions=$actions}|ConvertTo-Json -Depth 30 -Compress
}
$reports=[Collections.Generic.List[object]]::new()
foreach($out in $req.outputs){
 Need (-not(Test-Path -LiteralPath $out.path)) "Refusing existing output $($out.path)"
 $template=$sources[$out.headerSource]
 Need ($null-ne$template) 'Missing target header source'
 $tae=[SoulsFormats.TAE]::Read([byte[]]$template.bytes);$tae.Animations.Clear();$tae.ID=[int]$out.internalId
 $ids=[Collections.Generic.HashSet[long]]::new();$eventCount=0
 foreach($plan in $out.actions){
  Need ($ids.Add([long]$plan.id)) 'Duplicate output action ID'
  $alias=Val $plan 'importMiniFrom'
  if($null-ne$alias){
   $sourceMini=(A $alias).MiniHeader
   Need ($sourceMini-is[SoulsFormats.TAE+Animation+AnimMiniHeader+ImportOtherAnim]) 'Alias donor must be a source Type1 mini header'
   # A native alias may carry its own event list (NR a026 317xx/319xx stubs: 5-22 own Type129 events on top of the
   # imported a032/a025 action). Only that exact list may follow it: every own event, in order, unpatched.
   $ownEvents=@((A $alias).Events);$planEvents=@($plan.events)
   Need ($planEvents.Count-eq0-or$planEvents.Count-eq$ownEvents.Count) 'An imported alias must not override inherited event ownership'
   for($k=0;$k-lt$planEvents.Count;$k++){
    $pe=$planEvents[$k]
    Need ($pe.source-ceq$alias.source-and[long]$pe.action-eq[long]$alias.action-and[int]$pe.index-eq$k-and@(Val $pe 'patches' @()).Count-eq0-and$null-eq(Val $pe 'timeFrom')-and$null-eq(Val $pe 'timeBits')-and$null-eq(Val $pe 'groupFrom')-and-not[bool](Val $pe 'nrPose605' $false)) 'Alias events must be its own native events, unchanged and in order'
   }
   $before=Val $alias 'expectedImportFromAnimId';$after=Val $alias 'importFromAnimId'
   Need (($before-is[int]-or$before-is[long])-and($after-is[int]-or$after-is[long])) 'Alias IDs must be JSON integers'
   Need ($sourceMini.ImportFromAnimID-eq$before-and$after-gt0-and$after-le[int]::MaxValue) 'Stale or invalid imported animation ID'
   $mini=[SoulsFormats.TAE+Animation+AnimMiniHeader+ImportOtherAnim]::new()
   $mini.ImportFromAnimID=[int]$after;$mini.Unknown=$sourceMini.Unknown;$mini.IsNullHeader=$sourceMini.IsNullHeader
  }else{
   $mini=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new()
   $mini.IsLoopByDefault=[bool](Val $plan 'loop' $false)
   $importsHKX=Val $plan 'importsHKX' $true;Need ($importsHKX-is[bool]) 'importsHKX must be a JSON boolean'
   $mini.ImportsHKX=$importsHKX;$mini.ImportHKXSourceAnimID=[int]$plan.physicalAnimationId
   $mini.AllowDelayLoad=$false
  }
  $anim=[SoulsFormats.TAE+Animation]::new([long]$plan.id,$mini,[string]$plan.animationFileName)
  $groupMap=@{};$poseSeen=@{}
  foreach($spec in $plan.events){
   $original=E $spec;$be=[bool]$sources[$spec.source].tae.BigEndian
   $raw=[byte[]]($original.GetParameterBytes($be).Clone())
   $targetType=$original.Type;$pose=Val $spec 'nrPose605' $false
   Need ($pose-is[bool]) 'nrPose605 must be a JSON boolean'
   if($pose){
    Need ($original.Type-eq605-and$raw.Length-ge16) 'Pose adapter requires a source Type605 payload'
    # explicit timeBits move a converted pose with its clip (weaponport splice, melee-a )
    Need (@(Val $spec 'patches' @()).Count-eq0-and$null-eq(Val $spec 'timeFrom')) 'Pose conversion preserves exact source weights'
    Need ($raw[0]-eq0-and$raw[1]-eq0-and$raw[2]-eq0-and$raw[3]-eq0) 'Unsupported Type605 flag bytes'
    for($z=16;$z-lt$raw.Length;$z++){Need ($raw[$z]-eq0) 'Pose source has nonzero trailing payload'}
    $var=[BitConverter]::ToInt32($raw,4);$mode=0;$flags=0
    switch($var){0{$mode=0;$flags=257};28{$mode=10;$flags=512};29{$mode=10;$flags=768};default{throw "Unsupported pose channel $var"}}
    $converted=[byte[]]::new(16)
    [Array]::Copy([BitConverter]::GetBytes([int]$mode),0,$converted,0,4)
    [Array]::Copy($raw,8,$converted,4,8)
    [Array]::Copy([BitConverter]::GetBytes([int]$flags),0,$converted,12,4)
    $raw=$converted;$targetType=10150
    $poseKey="$([BitConverter]::SingleToInt32Bits($original.StartTime)):$([BitConverter]::SingleToInt32Bits($original.EndTime)):$($original.Unk04):$([Convert]::ToHexString($raw))"
    if($poseSeen.ContainsKey($poseKey)){continue};$poseSeen[$poseKey]=$true
   }
   $ev=[SoulsFormats.TAE+Event]::new($original.StartTime,$original.EndTime,$targetType,$original.Unk04,[byte[]]$raw.Clone(),$tae.BigEndian)
   foreach($patch in @(Val $spec 'patches' @())){
    $off=[int]$patch.offset;Need ($off-ge0-and$off+4-le$raw.Length) 'Patch exceeds payload'
    Need ([BitConverter]::ToInt32($raw,$off)-eq[int]$patch.before) 'Stale exact event patch'
    [Array]::Copy([BitConverter]::GetBytes([int]$patch.after),0,$raw,$off,4)
   }
   # NR AttackBehavior/Bullet payloads are 32 bytes. NR reads AttackBehavior +0x10 as "add the enchant's
   # arrowBehaviorOffset"; an ER 16-byte payload leaves it reading the next event's type, so enchants
   # redirect those hits to other BehaviorParam rows. Pad ER payloads with zeros to the native length.
   if(($targetType-eq1-and$raw.Length-lt32)-or($targetType-eq2-and$raw.Length-eq24)){$pad=[byte[]]::new(32);[Array]::Copy($raw,$pad,$raw.Length);$raw=$pad}
   $ev.SetParameterBytes($tae.BigEndian,$raw,$false)
   $timeRef=Val $spec 'timeFrom'
   if($null-ne$timeRef){$time=E $timeRef;$ev.StartTime=$time.StartTime;$ev.EndTime=$time.EndTime}
   $timeBits=Val $spec 'timeBits'
   if($null-ne$timeBits){
    Need ($null-eq$timeRef) 'timeBits and timeFrom are mutually exclusive'
    $sb=Val $timeBits 'start';$eb=Val $timeBits 'end'
    Need (($sb-is[int]-or$sb-is[long])-and($eb-is[int]-or$eb-is[long])) 'timeBits requires signed integer start/end'
    Need ($sb-ge[int]::MinValue-and$sb-le[int]::MaxValue-and$eb-ge[int]::MinValue-and$eb-le[int]::MaxValue) 'timeBits exceeds float32 storage'
    $ev.StartTime=[BitConverter]::Int32BitsToSingle([int]$sb);$ev.EndTime=[BitConverter]::Int32BitsToSingle([int]$eb)
    Need ([single]::IsFinite($ev.StartTime)-and[single]::IsFinite($ev.EndTime)-and$ev.StartTime-ge0) 'Nonfinite or negative explicit time'
   }
   Need ($ev.StartTime-le$ev.EndTime) 'Negative event duration'
   $groupReference=Val $spec 'groupFrom' $spec
   $groupEvent=E $groupReference
   if($null-ne$groupEvent.Group){
    $originalAction=A $groupReference;$gi=$originalAction.EventGroups.IndexOf($groupEvent.Group)
    Need ($gi-ge0) 'Source event group not owned by source action'
    # Braces are required: "$gi:target" is parsed as a scoped variable and
    # silently drops the group index, merging different groups of one type.
    # Unconverted events of different types may deliberately share one group.
    # Split only when a requested pose conversion changes that group's type.
    $groupVariant=if($pose){'nrPose605'}else{'original'}
    $key="$($groupReference.source):$($groupReference.action):${gi}:$groupVariant"
    if(-not$groupMap.ContainsKey($key)){$groupMap[$key]=$groupEvent.Group.GetClone();if($pose){$groupMap[$key].GroupType=10150};$anim.EventGroups.Add($groupMap[$key])}
    $ev.Group=$groupMap[$key]
    if(-not$pose){
     Need ($ev.Group.GroupType-eq$groupEvent.Group.GroupType-and($ev.Group.GroupData|ConvertTo-Json -Depth 10 -Compress)-ceq($groupEvent.Group.GroupData|ConvertTo-Json -Depth 10 -Compress)) 'Source event group metadata was not preserved'
    }
   }else{$ev.Group=$null}
   $anim.Events.Add($ev);$eventCount++
  }
  $tae.Animations.Add($anim)
 }
 $ordered=@($tae.Animations|Sort-Object ID);$tae.Animations.Clear();foreach($a in $ordered){$tae.Animations.Add($a)}
 $expected=State $tae
 [IO.Directory]::CreateDirectory((Split-Path $out.path -Parent))|Out-Null
 $tmp=[string]$out.path+'.tmp';Need (-not(Test-Path $tmp)) 'Temporary output already exists'
 try{
  $tae.Write($tmp);$check=[SoulsFormats.TAE]::Read($tmp)
  Need ((State $check)-ceq$expected) "Serialized planned TAE differs: $($out.path)"
  Move-Item -LiteralPath $tmp -Destination $out.path
 }catch{if(Test-Path $tmp){Remove-Item -LiteralPath $tmp};throw}
 $reports.Add([ordered]@{path=$out.path;sha256=HF $out.path;actions=$tae.Animations.Count;events=$eventCount;readback='ALL_PLANNED_ACTION_EVENT_GROUP_METADATA_VERIFIED'})
}
$result=[ordered]@{schemaVersion=1;status='PASS';requestSha256=HF $RequestPath;toolSha256=HF $PSCommandPath;outputs=@($reports);gameplayVerified=$false}
[IO.File]::WriteAllText([string]$req.reportPath,($result|ConvertTo-Json -Depth 10),$utf8)
$result|ConvertTo-Json -Depth 10 -Compress
