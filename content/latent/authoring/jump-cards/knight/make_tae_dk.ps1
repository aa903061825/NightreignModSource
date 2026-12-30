# a319.tae + 040030 (one hand, judge 160) / 040031 (two hands, judge 360): 死骑士的巡游 = 瞬雷之长柄斧 itself: the first stage's flash, streak, fading and i-frames (a319_040000 from 0.633 s, without its
# wind-up) over the crouch the second stage (a319_040010) begins with, 0.35 s; then that stage with its own lightning on the weapon, its arc and its sounds. It comes down at 1.02 s; the pillar is the script's (params DK_LAND). Source seconds. Output: knight/tae/a319.tae and a readback dump.
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$w=Split-Path $PSScriptRoot; $j=Get-Content "$w\knight\src.json" | ConvertFrom-Json
$b=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($j.anibnd)); $f=$b.Files | ? {$_.ID -eq 5000319}; $raw=$f.Bytes.ToArray()
$t=[SoulsFormats.TAE]::Read($raw); $src=$t.Animations | ? {$_.ID -eq 40010}; $dash=$t.Animations | ? {$_.ID -eq 40000}; $n0=$t.Animations.Count
$h=[SoulsFormats.TAE]::Read((($b.Files | ? {$_.ID -eq 5000023}).Bytes)).Animations | ? {$_.ID -eq 31270}
$jd=$h.Events | ? {$_.Type -eq 1} | Select -First 1; $shake=$h.Events | ? {$_.Type -eq 145} | Select -First 1
function I32([byte[]]$p,$o){[BitConverter]::ToInt32($p,$o)}
function F4([single[]]$v){ $o=[byte[]]::new(16); for($i=0;$i -lt $v.Count;$i++){[BitConverter]::GetBytes($v[$i]).CopyTo($o,4*$i)}; ,$o }
function One($an,[int]$type,[scriptblock]$is){ $r=@($an.Events | ? {$_.Type -eq $type -and (& $is $_.GetParameterBytes($false))}); if($r.Count -lt 1){throw "no template $type"}; $r[0] }
$dodge=One $dash 0 {param($p) (I32 $p 0) -eq 8}; $pass=One $dash 0 {param($p) (I32 $p 0) -eq 53}; $pass2=One $dash 0 {param($p) (I32 $p 0) -eq 114}
$fade=One $dash 193 {param($p) $true}; $boom=One $dash 129 {param($p) (I32 $p 0) -eq 5 -and (I32 $p 4) -eq 441050}
$flash=One $dash 96 {param($p) (I32 $p 0) -eq 17610013}; $streak=One $dash 96 {param($p) (I32 $p 0) -eq 17610014}; $in=One $dash 193 {param($p) [BitConverter]::ToSingle($p,4) -eq 1}
foreach($n in 17610016,17610025){ if(-not ($src.Events | ? {$_.Type -in 96,118 -and (I32 $_.GetParameterBytes($false) 0) -eq $n})){throw "the leap has no $n"} }
foreach($k in 0,1){
  $id=40030+$k; if($t.Animations | ? {$_.ID -eq $id}){throw "occupied $id"}
  $mh=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new(); $mh.ImportsHKX=$true; $mh.ImportHKXSourceAnimID=319040010
  $a=[SoulsFormats.TAE+Animation]::new($id,$mh,'a319_040010.hkt'); $map=@{}
  function Put([single]$s,[single]$e,[int]$type,[int]$u,[byte[]]$p,$group){
    $key=[Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($group)
    if(-not $map.ContainsKey($key)){ $g=[SoulsFormats.TAE+EventGroup]::new($group.GroupType); $g.GroupData=$group.GroupData; $a.EventGroups.Add($g); $map[$key]=$g }
    $x=[SoulsFormats.TAE+Event]::new($s,$e,$type,$u,$p,$false); $x.Group=$map[$key]; $a.Events.Add($x) }
  function New2([single]$s,[single]$e,[int]$type,[int]$u,[byte[]]$p,$like){
    $g=[SoulsFormats.TAE+EventGroup]::new($like.GroupType); $g.GroupData=$like.GroupData; $a.EventGroups.Add($g)
    $x=[SoulsFormats.TAE+Event]::new($s,$e,$type,$u,$p,$false); $x.Group=$g; $a.Events.Add($x) }
  function Like([single]$s,[single]$e,$ev,[int]$set0=-1){ $p=[byte[]]$ev.GetParameterBytes($false).Clone(); if($set0 -ge 0){[BitConverter]::GetBytes($set0).CopyTo($p,0)}; New2 $s $e $ev.Type $ev.Unk04 $p $ev.Group }
  foreach($e in $src.Events){ $p=$e.GetParameterBytes($false); $s=$e.StartTime; $z=$e.EndTime; $first=if($p.Length -ge 4){I32 $p 0}else{0}
    if($e.Type -in 302,330,790,1,2,608,224){continue}                   # talisman rows, FP, judge, bullet (its pillar comes with the landing, wherever that is), speeds, turning
    if($e.Type -eq 66 -and $first -in 45,100420){continue}              # hyper armour (our own row does it), the skill's chain window
    if($s -lt .2 -and ($e.Type -in 139,792,129,112,605)){continue}      # nothing is heard or stirred under the hidden crouch
    if($e.Type -eq 0 -and $first -in 7,27,28){$s=0}                     # no turning (Core faces it to the enemy as the leap starts), in the air from the first frame
    if($e.Type -eq 16){$z=.04}
    Put $s $z $e.Type $e.Unk04 $p $e.Group }
  # the dash: 0-0.2 (0.35 s): unhurt, through bodies, unseen
  Like 0 .2 $dodge; Like 0 .2 $pass; Like 0 .2 $pass2; Like 0 .2 $boom
  Like 0 .0571 $flash; Like 0 .1905 $streak                           # 0.1 s and 0.333 s, as there
  Like 0 .02 $fade; Like .02 .1905 $in                                # gone at once (there it fades during the wind-up), back while the streak lasts
  $jp=[byte[]]$jd.GetParameterBytes($false).Clone(); if((I32 $jp 0) -ne 0 -or (I32 $jp 4) -ne 2 -or (I32 $jp 8) -ne 160){throw 'judge template'}; [BitConverter]::GetBytes([int](160+200*$k)).CopyTo($jp,8)
  New2 .88 1.05 1 $jd.Unk04 $jp $jd.Group
  New2 1 1.12 145 $shake.Unk04 ($shake.GetParameterBytes($false)) $shake.Group
  $like=[SoulsFormats.TAE+EventGroup]::new(0); $r=[single](.2/.35)
  New2 0 .2 608 0 (F4 $r,$r) $like; New2 .2 1 608 0 (F4 1.2,1.2) $like; New2 1 1.467 608 0 (F4 1.15,1.15) $like; New2 1.467 2.8333 608 0 (F4 1.6,1) $like
  $ev=@($a.Events | Sort-Object -Stable StartTime); $a.Events.Clear(); $ev | % {$a.Events.Add($_)}; $t.Animations.Add($a) }
$t.Animations=[Collections.Generic.List[SoulsFormats.TAE+Animation]]@($t.Animations | Sort-Object -Stable {[long]$_.ID}); $out=$t.Write()
$x=[SoulsFormats.TAE]::Read($raw); $y=[SoulsFormats.TAE]::Read($out); if($y.Animations.Count -ne $n0+2){throw 'count'}
function Sig($an){ ($an.Events | % { "$($_.StartTime)|$($_.EndTime)|$($_.Type)|$($_.Unk04)|$([Convert]::ToHexString($_.GetParameterBytes($false)).TrimEnd('0'))|$($_.Group.GroupType)" }) -join "`n" }
$new=@{}; foreach($m in $y.Animations){$new[[long]$m.ID]=$m}
foreach($an in $x.Animations){ $m=$new[[long]$an.ID]; if((Sig $an) -cne (Sig $m) -or $an.AnimFileName -ne $m.AnimFileName -or $an.MiniHeader.ImportHKXSourceAnimID -ne $m.MiniHeader.ImportHKXSourceAnimID){throw "changed $($an.ID)"} }
[IO.File]::WriteAllBytes("$w\knight\tae\a319.tae",$out); [IO.File]::WriteAllBytes("$w\knight\tae\head-a319.tae",$raw)
$l=foreach($an in $y.Animations | ? {$_.ID -in 40030,40031}){ "# $($an.ID) $($an.AnimFileName) imports=$($an.MiniHeader.ImportsHKX) from=$($an.MiniHeader.ImportHKXSourceAnimID) groups=$($an.EventGroups.Count) events=$($an.Events.Count)"
  foreach($e in $an.Events){ $p=$e.GetParameterBytes($false); $v=@(); for($i=0;$i+3 -lt [Math]::Min(16,$p.Length);$i+=4){$v+="$(I32 $p $i)/$([Math]::Round([BitConverter]::ToSingle($p,$i),3))"}; "{0:0.000}-{1:0.000} T{2} [{3}]" -f $e.StartTime,$e.EndTime,$e.Type,($v -join ' ') } }
[IO.File]::WriteAllLines("$w\knight\tae\made-dk.txt",[string[]]$l)
"DK_TAE_PASS bytes $($raw.Length) -> $($out.Length) events $($src.Events.Count) -> $(($y.Animations | ? {$_.ID -eq 40030}).Events.Count)"
