# a41.tae + the staff's (0317xx) and the seal's (0318xx) private criticals: every event of the dagger's a023_0317xx, except the blood sprayed from blade points a staff or seal does not have,
# plus the game's own sounds for it ($se, one-shots led so that their peak falls on the hit; 523750 is the sorcery sword's hum, slot 10, ends with the event)

. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$w=Split-Path $PSScriptRoot; $j=Get-Content "$w\src.json" | ConvertFrom-Json; [void](New-Item -ItemType Directory -Force "$w\tae")
$b=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($j.anibnd)); $raw=($b.Files | ? {$_.ID -eq 5000041}).Bytes.ToArray(); $t=[SoulsFormats.TAE]::Read($raw); $n0=$t.Animations.Count
$dag=[SoulsFormats.TAE]::Read(($b.Files | ? {$_.ID -eq 5000023}).Bytes)
function I32([byte[]]$p,$o){[BitConverter]::ToInt32($p,$o)}
function Fx([int]$id,[int]$dmy,[int]$slot,[int]$flags){ $o=[byte[]]::new(32); $k=0; foreach($v in $id,$dmy,$slot,$flags){[BitConverter]::GetBytes([int]$v).CopyTo($o,4*$k); $k++}; ,$o }
$plan=@( @(31700,31700,.833,3.333,'h'), @(31710,31710,.5,2.1,'h'), @(31720,31720,.867,2.967,'l'), @(31730,31720,.867,2.967,'l'), @(31750,31750,.8,2.733,'b'), @(31760,31760,2.633,4.267,'l') )
$fx=@{ staff=@{body=1263880;fade=1263887;h=1263881,1263882;l=1263883,1263884;b=1263885,1263886;add=0}; seal=@{body=1263892;fade=1263899;h=1263893,1263894;l=1263895,1263896;b=1263897,1263898;add=100} }
# the game's own runes at the weapon's tip, left where they open: 510100 = Carian Slicer's (its fireSfx 523751), 515520 = the Golden Order's (castSfx 528170)
$rune=@{ staff=510100; seal=515520 }
# id, moment (0 / stab / pull), lead
$se=@{ staff=@(@(523740,'0',0),@(450632,'0',0),@(523003,'stab',.1),@(440672,'stab',.1),@(523004,'pull',.15),@(450632,'pull',.15)); seal=@(@(440551,'0',0),@(440643,'0',0),@(525022,'stab',.15),@(440642,'pull',.2)) }
function Snd([int]$id,[int]$slot,[int]$held){ $o=[Convert]::FromHexString('0500000000000000FFFFFFFFFFFFFFFF000000010100000000000000FF000000'); [BitConverter]::GetBytes($id).CopyTo($o,4); [BitConverter]::GetBytes($slot).CopyTo($o,12); $o[18]=$held; ,$o }
$dropped=@{}
foreach($kind in 'staff','seal'){ $q=$fx[$kind]
 foreach($r in $plan){ $id=$r[0]+$q.add; $src=$dag.Animations | ? {$_.ID -eq $r[1]}; if($t.Animations | ? {$_.ID -eq $id}){throw "occupied $id"}; if($src.MiniHeader -isnot [SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]){throw "source $($r[1])"}
  $mh=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new(); $mh.IsLoopByDefault=$src.MiniHeader.IsLoopByDefault; $mh.AllowDelayLoad=$src.MiniHeader.AllowDelayLoad; $mh.ImportsHKX=$true; $mh.ImportHKXSourceAnimID=23000000+$r[1]
  $a=[SoulsFormats.TAE+Animation]::new($id,$mh,"a023_0$($r[1]).hkt"); $map=@{}
  foreach($e in $src.Events){ $p=$e.GetParameterBytes($false)
   if($e.Type -eq 117 -and (I32 $p 4) -ge 10000){ $dropped["$kind $id"]+=@("$(I32 $p 4)@$([Math]::Round($e.StartTime,3))"); continue }
   $key=[Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($e.Group)
   if(-not $map.ContainsKey($key)){ $g=[SoulsFormats.TAE+EventGroup]::new($e.Group.GroupType); $g.GroupData=$e.Group.GroupData; $a.EventGroups.Add($g); $map[$key]=$g }
   $x=[SoulsFormats.TAE+Event]::new($e.StartTime,$e.EndTime,$e.Type,$e.Unk04,$p,$false); $x.Group=$map[$key]; $a.Events.Add($x) }
  $like=($src.Events | ? {$_.Type -eq 96} | Select -First 1)
  function Add96([single]$s,[single]$z,[byte[]]$p){ $g=[SoulsFormats.TAE+EventGroup]::new($like.Group.GroupType); $g.GroupData=$like.Group.GroupData; $a.EventGroups.Add($g); $x=[SoulsFormats.TAE+Event]::new($s,$z,96,$like.Unk04,$p,$false); $x.Group=$g; $a.Events.Add($x) }
  $two=$q[$r[4]]; Add96 .12 .22 (Fx $rune[$kind] 10100 -1 0x00010100); Add96 .1 ([single]($r[3]+.5)) (Fx $q.body 10100 14 0x00010100); Add96 ([single]($r[3]+.483)) ([single]($r[3]+.583)) (Fx $q.fade 10100 -1 0x00010100)
  Add96 $r[2] ([single]($r[2]+.1)) (Fx $two[0] 20 -1 0x00010000); Add96 $r[3] ([single]($r[3]+.1)) (Fx $two[1] 20 -1 0x00010000)
  $like=($src.Events | ? {$_.Type -eq 129} | Select -First 1)
  function Add129([single]$s,[single]$z,[byte[]]$p){ $g=[SoulsFormats.TAE+EventGroup]::new($like.Group.GroupType); $g.GroupData=$like.Group.GroupData; $a.EventGroups.Add($g); $x=[SoulsFormats.TAE+Event]::new($s,$z,129,$like.Unk04,$p,$false); $x.Group=$g; $a.Events.Add($x) }
  foreach($q1 in $se[$kind]){ $at=@{'0'=0;stab=$r[2];pull=$r[3]}[$q1[1]]-$q1[2]; Add129 ([single]$at) ([single]($at+.1)) (Snd $q1[0] -1 0) }
  if($kind -eq 'staff'){ Add129 .1 ([single]($r[3]+.5)) (Snd 523750 10 1) }
  $ev=@($a.Events | Sort-Object -Stable StartTime); $a.Events.Clear(); $ev | % {$a.Events.Add($_)}; $t.Animations.Add($a) } }
$t.Animations=[Collections.Generic.List[SoulsFormats.TAE+Animation]]@($t.Animations | Sort-Object -Stable {[long]$_.ID}); $out=$t.Write()
# readback: all old animations unchanged; each new one = its source minus the dropped blood plus five effects
$x=[SoulsFormats.TAE]::Read($raw); $y=[SoulsFormats.TAE]::Read($out); if($y.Animations.Count -ne $n0+12){throw 'count'}
function Line($e){ "$($e.StartTime)|$($e.EndTime)|$($e.Type)|$($e.Unk04)|$([Convert]::ToHexString($e.GetParameterBytes($false)).TrimEnd('0'))|$($e.Group.GroupType)" }
function Sig($an){ ($an.Events | % {Line $_}) -join "`n" }
foreach($an in $x.Animations){ $m=$y.Animations | ? {$_.ID -eq $an.ID}; if((Sig $an) -cne (Sig $m) -or $an.AnimFileName -ne $m.AnimFileName -or ($an.MiniHeader | ConvertTo-Json -Compress) -ne ($m.MiniHeader | ConvertTo-Json -Compress)){throw "changed $($an.ID)"} }
$log=foreach($kind in 'staff','seal'){ foreach($r in $plan){ $id=$r[0]+$fx[$kind].add; $m=$y.Animations | ? {$_.ID -eq $id}; $src=$dag.Animations | ? {$_.ID -eq $r[1]}
  $A=[Collections.Generic.List[string]]@($src.Events | ? {-not($_.Type -eq 117 -and (I32 $_.GetParameterBytes($false) 4) -ge 10000)} | % {Line $_}); $extra=@(); foreach($e in $m.Events){ $l=Line $e; if(-not $A.Remove($l)){$extra+=$e} }; if($A.Count -or @($extra | ? {$_.Type -eq 96}).Count -ne 5 -or @($extra | ? {$_.Type -eq 129}).Count -ne $se[$kind].Count+[int]($kind -eq 'staff') -or ($extra | ? {$_.Type -notin 96,129})){throw "content $id left $($A.Count) extra $($extra.Count)"}
  "a041_0$id from a023_0$($r[1]) events $($src.Events.Count)->$($m.Events.Count) dropped $(@($dropped["$kind $id"]) -join ' ') + $(($extra | ? {$_.Type -eq 96} | % {$p=$_.GetParameterBytes($false); "$(I32 $p 0)@$(I32 $p 4) slot $(I32 $p 8) $([Math]::Round($_.StartTime,3))-$([Math]::Round($_.EndTime,3))"}) -join '; ') | sound $(($extra | ? {$_.Type -eq 129} | % {$p=$_.GetParameterBytes($false); "$(I32 $p 4) slot $(I32 $p 12) $([Math]::Round($_.StartTime,3))-$([Math]::Round($_.EndTime,3))"}) -join '; ')" } }
[IO.File]::WriteAllBytes("$w\tae\a41.tae",$out); [IO.File]::WriteAllLines("$w\tae\made.txt",[string[]]$log); $log; "CRIT_TAE_PASS bytes $($raw.Length) -> $($out.Length) animations $n0 -> $($y.Animations.Count)"
