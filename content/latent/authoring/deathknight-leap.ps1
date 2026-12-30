# Copy the conditional lightning and body light from a39 into the two leap attacks in a319.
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
# Its body light is in the falling clips instead (type 66 -> SpEffect 8980901 at 0, .333, .667; the condition 2094 is on the SpEffect row, not in the event; 8980902 burns .8 s): the same beat from .2 on, when the body is back.
function Get-TaeClip($t,[long]$id){ $a=@($t.Animations | Where-Object {$_.ID -eq $id}); if($a.Count -ne 1){throw "clip $id"}; $a[0] }
function Get-EventKey($e){ "{0}|{1}|{2}|{3}|{4}|{5}" -f $e.Type,$e.Unk04,$e.StartTime,$e.EndTime,$e.Group.GroupType,[Convert]::ToHexString($e.GetParameterBytes($false)).TrimEnd('0') }
$raw=[IO.File]::ReadAllBytes($Target); $t=[SoulsFormats.TAE]::Read($raw)
$don=@{39=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($Source))}
$Down=1.0; $Strike=.88; $Back=.2; $Light=8980901; $added=0; $want=@{}
foreach($k in 0,1){
  $a=Get-TaeClip $t (40030+$k); $h=31000+2000*$k; $want[[long]$a.ID]=@()
  $jd=@($a.Events | Where-Object {$_.Type -eq 1}); if($jd.Count -ne 1 -or [Math]::Abs($jd[0].StartTime-$Strike) -gt .001){throw 'strike moved'}
  # group, donor clip, start in the leap, events expected
  $plan=@(@(39,(230+$h),$Back,3,'body light'),@(39,(271+$h),$Down,3,'ring and its two sounds'))
  foreach($p in $plan){ $src=Get-TaeClip $don[$p[0]] $p[1]; $n=0; $groups=@{}
    foreach($e in $src.Events){ $q=$e.GetParameterBytes($false)
      if($p[1] -eq 230+$h){ if($e.Type -ne 66 -or [BitConverter]::ToInt32($q,0) -ne $Light){continue} }
      else{ $off=@{2=14;96=16;129=16}[[int]$e.Type]; if(-not $off -or [BitConverter]::ToUInt16($q,$off) -ne 2094){continue} }
      $s=$p[2]+$e.StartTime;$z=$p[2]+$e.EndTime
      $key=[Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($e.Group); if(-not $groups.ContainsKey($key)){$g=$e.Group.GetClone();$a.EventGroups.Add($g);$groups[$key]=$g}
      $x=[SoulsFormats.TAE+Event]::new([single]$s,[single]$z,$e.Type,$e.Unk04,[byte[]]$q.Clone(),$false); $x.Group=$groups[$key]; $a.Events.Add($x); $n++
      $want[[long]$a.ID]+=Get-EventKey $x; $added++ }
    if($n -ne $p[3]){throw "$n events, not the $($p[4]) in a$($p[0]) $($p[1])"} }
}
$out=$t.Write(); if($out -isnot [byte[]]){$out=$out.ToArray()}
$x=[SoulsFormats.TAE]::Read($raw); $y=[SoulsFormats.TAE]::Read($out); if($x.Animations.Count -ne $y.Animations.Count){throw 'count'}; $same=0
for($i=0;$i -lt $x.Animations.Count;$i++){ $o=$x.Animations[$i];$m=$y.Animations[$i]
  if($o.ID -ne $m.ID -or $o.AnimFileName -ne $m.AnimFileName -or $o.MiniHeader.ImportHKXSourceAnimID -ne $m.MiniHeader.ImportHKXSourceAnimID -or $o.MiniHeader.ImportsHKX -ne $m.MiniHeader.ImportsHKX){throw "header $($o.ID)"}
  $exp=@($o.Events | ForEach-Object {Get-EventKey $_})+@($want[[long]$o.ID] | Where-Object {$_}); $got=@($m.Events | ForEach-Object {Get-EventKey $_}); if(($exp -join "`n") -cne ($got -join "`n")){throw "events $($o.ID)"}; if($exp.Count -eq $o.Events.Count){$same++} }
[IO.File]::WriteAllBytes($OutputFile,$out)
"TAE_PASS clips $($y.Animations.Count) untouched $same added $added"
