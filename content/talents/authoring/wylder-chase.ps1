# Copy the lightning, landing bullet and conditional weapon sounds from a39 into a318.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Target,
    [Parameter(Mandatory)][string]$SoulsFormatsDll,
    [Parameter(Mandatory)][string]$OutputFile
)
$ErrorActionPreference = 'Stop'
Add-Type -LiteralPath (Resolve-Path -LiteralPath $SoulsFormatsDll).Path
$Source = (Resolve-Path -LiteralPath $Source).Path
$Target = (Resolve-Path -LiteralPath $Target).Path
$OutputFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $OutputFile) { throw "Output already exists: $OutputFile" }
# The body's light has no 2094 on the event: type 66 gives SpEffect 8980901, whose own condition is state 2094, and that starts 8980902
# (0.8 s, VFX 8654 -> SFX 450150 on dummy 220). a39 31230 gives it at 0, 1/3 and 2/3 s, 31270 (landing) at 0.
function Get-Animation($t,$n){$a=@($t.Animations|Where-Object ID -eq $n);if($a.Count-ne1){throw "anim $n"};$a[0]}
function Get-EventKey($e){
  # TAE appends alignment zeroes at the end of the payload.
  $p=$e.GetParameterBytes($false)
  @($e.Type,$e.Unk04,[BitConverter]::SingleToInt32Bits($e.StartTime),[BitConverter]::SingleToInt32Bits($e.EndTime),$e.Group.GroupType,[Convert]::ToHexString($p).TrimEnd('0')) -join '/'
}
$src=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($Source))
$donors=@((Get-Animation $src 31271).Events|Where-Object {
  $p=$_.GetParameterBytes($false)
  ($_.Type -eq 2 -and [BitConverter]::ToInt32($p,8) -eq 8910 -and [BitConverter]::ToUInt16($p,14) -eq 2094) -or
  ($_.Type -eq 129 -and [BitConverter]::ToInt32($p,4) -in 450154,450155 -and [BitConverter]::ToUInt16($p,16) -eq 2094)
})
if($donors.Count -ne 3){throw 'landing changed'}
$glow=@((Get-Animation $src 31230).Events|Where-Object {$_.Type -eq 66 -and [BitConverter]::ToInt32($_.GetParameterBytes($false),0) -eq 8980901}|Sort-Object StartTime)
if($glow.Count -ne 3 -or $glow[0].StartTime -ne 0){throw 'body light changed'}
$t=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($Target))
$at=@{500020=50;500021=54;500022=60;500023=50;500031=0}
$glowIn=@{500020=3;500021=3;500022=3;500023=3;500030=3;500031=1}
$expected=@{}
foreach($n in $at.Keys){
  $a=Get-Animation $t $n
  $groups=@{}
  $expected["$n"]=@()
  foreach($e in $donors){
    $p=[byte[]]$e.GetParameterBytes($false).Clone()
    if($e.Type -eq 2){
      if([BitConverter]::ToInt32($p,0)-ne115){throw 'wrong dummy'}
      $judge=if($n -in 500021,500022){6048}else{6047}
      [BitConverter]::GetBytes([int]$judge).CopyTo($p,8)
    }
    $time=$at[$n]/60
    $event=[SoulsFormats.TAE+Event]::new([single]($time+$e.StartTime),[single]($time+$e.EndTime),$e.Type,$e.Unk04,$p,$false)
    $key=[Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($e.Group)
    if(!$groups.ContainsKey($key)){$g=$e.Group.GetClone();$a.EventGroups.Add($g);$groups[$key]=$g}
    $event.Group=$groups[$key]; $a.Events.Add($event)
    $expected["$n"]+=Get-EventKey $event
  }
}
foreach($n in $glowIn.Keys){
  $a=Get-Animation $t $n; $g=$glow[0].Group.GetClone(); $a.EventGroups.Add($g)
  if(!$expected.ContainsKey("$n")){$expected["$n"]=@()}
  foreach($e in $glow[0..($glowIn[$n]-1)]){
    $event=[SoulsFormats.TAE+Event]::new($e.StartTime,$e.EndTime,$e.Type,$e.Unk04,[byte[]]$e.GetParameterBytes($false).Clone(),$false)
    $event.Group=$g; $a.Events.Add($event); $expected["$n"]+=Get-EventKey $event
  }
}
$bytes=$t.Write();if($bytes -isnot [byte[]]){$bytes=$bytes.ToArray()}
$before=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($Target));$after=[SoulsFormats.TAE]::Read($bytes)
if($before.ID-ne$after.ID -or $before.Animations.Count-ne$after.Animations.Count){throw 'TAE header'}
$count=0
$out=foreach($a in $after.Animations){
  $id=[int]$a.ID;$orig=Get-Animation $before $id; $count+=$orig.Events.Count
  if($orig.MiniHeader.ImportHKXSourceAnimID-ne$a.MiniHeader.ImportHKXSourceAnimID -or $orig.MiniHeader.ImportsHKX-ne$a.MiniHeader.ImportsHKX){throw "header $id"}
  $old=@($orig.Events|ForEach-Object {Get-EventKey $_});$new=@($a.Events|ForEach-Object {Get-EventKey $_})
  $exp=$old+@($expected["$id"]|Where-Object {$_})
  if($exp.Count-ne$new.Count -or ($exp -join ':') -cne ($new -join ':')){throw "event order or payload $id"}
  if($id -in 500020..500023+500025..500027+500030..500031){
    foreach($e in $a.Events){
      if($e.Type -notin 1,2){continue}
      $p=$e.GetParameterBytes($false)
      [ordered]@{id=$id;type=$e.Type;start=$e.StartTime;end=$e.EndTime;dummy=[BitConverter]::ToInt32($p,0);judge=[BitConverter]::ToInt32($p,8);state=[BitConverter]::ToUInt16($p,14);hand=$p[19]}
    }
  }
}
[IO.File]::WriteAllBytes($OutputFile,$bytes)
"TAE_PASS animations $($before.Animations.Count) unchanged events $count, added 5 x (2/129/129) + 16 x 66 body light, attack events $($out.Count)"
