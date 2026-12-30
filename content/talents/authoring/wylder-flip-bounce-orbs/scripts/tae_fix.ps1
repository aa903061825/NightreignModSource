# tae_fix.ps1: head's a318.tae -> tae/out/a318.tae. Only the flips change; every other action is compared event by event.
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"; $w=Split-Path $PSScriptRoot; $src="$w\tae\a318-head.tae"; $read={ param($p) [SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($p)) }
$t=& $read $src; $an={ param($i) $a=@($t.Animations|? ID -eq $i); if($a.Count-ne1){throw "anim $i"}; $a[0] }
$i32={ param($e) [BitConverter]::ToInt32($e.GetParameterBytes($false),0) }
$key={ param($e) '{0:f3}|{1:f3}|{2}|{3}|{4}' -f $e.StartTime,$e.EndTime,$e.Type,$e.Unk04,[Convert]::ToHexString($e.GetParameterBytes($false)).TrimEnd('0') }
$old=@{}; foreach($a in $t.Animations){ $old[[string]$a.ID]=@($a.Events|%{& $key $_}) }
$donor=@((& $an 500040).Events|? Type -eq 760); if($donor.Count-ne1){throw '760 donor'}; $donor=$donor[0]
function Swap($a,$e,$s,$t2,$p){ $n=[SoulsFormats.TAE+Event]::new([single]$s,[single]$t2,[int]$e.Type,[int]$e.Unk04,[byte[]]$p,$false); $n.Group=$e.Group; $k=$a.Events.IndexOf($e); $a.Events[$k]=$n }
function Reach($a,$s,$t2,$ref,$near,$far,$arrive){ $p=[byte[]]$donor.GetParameterBytes($false).Clone(); $o=4; foreach($v in $ref,$near,$far,0,$arrive){ [BitConverter]::GetBytes([single]$v).CopyTo($p,$o); $o+=4 }
  $e=[SoulsFormats.TAE+Event]::new([single]$s,[single]$t2,760,[int]$donor.Unk04,$p,$false); $g=$donor.Group.GetClone(); $a.EventGroups.Add($g); $e.Group=$g; $a.Events.Add($e) }
foreach($i in 500020,500021,500022,500023,500030){ $a=& $an $i
  # 1. no push back: flag 72 gives the part of the knockback the target does not take to the attacker
  $f=@($a.Events|? {$_.Type -eq 0 -and (& $i32 $_) -eq 72}); if($f.Count-ne1){throw "72 $i $($f.Count)"}; [void]$a.Events.Remove($f[0])
  # 2. 56/57 (no bounce off walls): without the gap in which the blade is live; in the air until he lands
  foreach($k in 56,57){ $f=@($a.Events|? {$_.Type -eq 0 -and (& $i32 $_) -eq $k}|sort StartTime); if($f.Count -ne $(if($i-eq500030){1}else{2})){throw "$k $i $($f.Count)"}
    $end=if($i-eq500030){100}else{$f[1].StartTime}; Swap $a $f[0] $f[0].StartTime $end $f[0].GetParameterBytes($false) }
  # 3. the first slash goes for the target: own way .2-.8 s = 1.27 m, now .8-3.5 m so that he stops 1.3 m from it; turns at 540 deg/s until the blow
  if($i -in 500020,500023,500030){ Reach $a .2 .8 1.27 .8 3.5 1.3
    $r=@($a.Events|? {$_.Type -eq 224 -and $_.StartTime -lt .69}); if($r.Count-ne4){throw "224 $i $($r.Count)"}; foreach($e in $r){ $p=[byte[]]$e.GetParameterBytes($false).Clone(); [BitConverter]::GetBytes([single]540).CopyTo($p,0); Swap $a $e $e.StartTime $e.EndTime $p } } }
# 4. the two volleys of orbs (judges 7773/7774) left from the chest point 220, which turns with the spine: he is bent over the sword then, its "up" lies flat and 12 deg down at .38 m, so half of them and more ended in
# the floor while rising. 85 = 1.09 m up, fixed to the root, always upright
foreach($i in 500040,500042){ $a=& $an $i; $f=@($a.Events|? {$_.Type -eq 2 -and [BitConverter]::ToInt32($_.GetParameterBytes($false),8) -in 7773,7774}); if($f.Count-ne2){throw "orbs $i $($f.Count)"}
  foreach($e in $f){ $p=[byte[]]$e.GetParameterBytes($false).Clone(); if([BitConverter]::ToInt32($p,0)-ne220){throw "dummy $i"}; [BitConverter]::GetBytes([int]85).CopyTo($p,0); Swap $a $e $e.StartTime $e.EndTime $p } }
# 5. v6 (). 狼袭: takes no charge (1001 out), super armour and 45 % less damage (1267010) until the slash is through
$hold=@((& $an 500040).Events|? {$_.Type -eq 66 -and (& $i32 $_) -eq 700510}); if($hold.Count-ne1){throw '66 donor'}; $hold=$hold[0]
function Give($a,$id,$s,$t2){ $p=[byte[]]$hold.GetParameterBytes($false).Clone(); [BitConverter]::GetBytes([int]$id).CopyTo($p,0); $e=[SoulsFormats.TAE+Event]::new([single]$s,[single]$t2,66,[int]$hold.Unk04,$p,$false); $g=$hold.Group.GetClone(); $a.EventGroups.Add($g); $e.Group=$g; $a.Events.Add($e) }
foreach($i in 500040,500041){ $a=& $an $i; $f=@($a.Events|? Type -eq 1001); if($f.Count-ne1){throw "1001 $i $($f.Count)"}; [void]$a.Events.Remove($f[0]) }
foreach($q in @(500040,1.767,1.933,2.033),@(500042,.367,.533,.633)){ $a=& $an $q[0]
  $h=@($a.Events|? Type -eq 1); if($h.Count-ne1 -or [Math]::Abs($h[0].StartTime-$q[2])-gt.002 -or [Math]::Abs($h[0].EndTime-$q[3])-gt.002){throw "slash $($q[0])"}
  $f=@($a.Events|? {$_.Type -eq 0 -and (& $i32 $_) -eq 24 -and $_.StartTime -eq 0}); if($f.Count-ne1 -or [Math]::Abs($f[0].EndTime-$q[1])-gt.002){throw "24 $($q[0])"}
  Swap $a $f[0] 0 $h[0].EndTime $f[0].GetParameterBytes($false); Give $a 1267010 0 $h[0].EndTime }
Give (& $an 500041) 1267010 0 100
# 6. v6: the flips' poise row 120 (2 x 80) -> 125 (2 x 150); second and third do 110 % / 120 % (1267013 / 1267014), slash and shock wave (judges 6603 / 6604), from .1 s before the blow to .15 s after the wave (it lives .06 s)
foreach($i in 500020,500021,500022,500023,500030,500031){ $a=& $an $i; $f=@($a.Events|? Type -eq 795); if($f.Count-ne1){throw "795 $i"}; $p=[byte[]]$f[0].GetParameterBytes($false).Clone(); if($p[0]-ne120){throw "poise $i $($p[0])"}; $p[0]=125; Swap $a $f[0] $f[0].StartTime $f[0].EndTime $p }
foreach($q in @(500021,1267013,6603),@(500022,1267014,6604)){ $a=& $an $q[0]; $h=@($a.Events|? Type -eq 1); if($h.Count-ne1){throw "blow $($q[0])"}
  $s=[Math]::Round($h[0].StartTime-.1,3); $w2=@($a.Events|? {$_.Type -eq 2 -and [BitConverter]::ToInt32($_.GetParameterBytes($false),8) -eq $q[2]}); if($w2.Count-ne1 -or $w2[0].StartTime-lt$h[0].StartTime -or $w2[0].StartTime-gt$h[0].EndTime+.2){throw "wave $($q[0]) $($w2.Count) $($w2[0].StartTime)"}; $e2=[Math]::Round([Math]::Max($h[0].EndTime,$w2[0].StartTime)+.15,3)
  Give $a $q[1] $s $e2; "flip $($q[0]) blow $($h[0].StartTime)-$($h[0].EndTime) wave $($w2[0].StartTime) boost $s-$e2" }
$b=$t.Write(); if($b -isnot [byte[]]){$b=$b.ToArray()}; [IO.File]::WriteAllBytes("$w\tae\out\a318.tae",$b)
$n=& $read "$w\tae\out\a318.tae"; $h=& $read $src; if($n.Animations.Count -ne $h.Animations.Count -or $n.ID -ne $h.ID){throw 'count'}
foreach($a in $n.Animations){ $q=@($a.Events|%{& $key $_}); $d=@(Compare-Object @($old[[string]$a.ID]) $q); $m=@($h.Animations|? ID -eq $a.ID)[0].MiniHeader; if($m.ImportHKXSourceAnimID -ne $a.MiniHeader.ImportHKXSourceAnimID){throw "header $($a.ID)"}; if(@($a.Events|? {$null -eq $_.Group}).Count){throw "group $($a.ID)"}
  if($d.Count){ "== $($a.ID) $($old[[string]$a.ID].Count) -> $($q.Count) events"; $d|sort InputObject|%{ "  $($_.SideIndicator -eq '=>' ? '+' : '-') $($_.InputObject)" } } }
"TAE_PASS actions $($n.Animations.Count) size $((Get-Item $src).Length) -> $($b.Length) sha $((Get-FileHash "$w\tae\out\a318.tae").Hash.Substring(0,12))"
