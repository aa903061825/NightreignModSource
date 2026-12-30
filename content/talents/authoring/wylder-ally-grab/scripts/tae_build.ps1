. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$w=Split-Path $PSScriptRoot
$don=@{}; $src=@{}
foreach($n in 'a900','a600','a25','a318'){
 $src[$n]=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes("$w\tae\$n.tae"))
 foreach($a in $src[$n].Animations){ $don["$n$([char]58)$($a.ID)"]=$a }
}
$t=$src['a318']; $orig=$t.Animations.Count
$plan=Get-Content "$w\tae\plan.json" -Raw|ConvertFrom-Json
if($t.ID -ne 318000000 -or $t.Animations.ID -contains 500050 -or $t.Animations[-1].ID -ge 500050){throw 'wrong group or existing owner'}
foreach($r in $plan){
 $h=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new(); $h.ImportsHKX=$true; $h.ImportHKXSourceAnimID=[int]$r.hkx
 $g3=[int][math]::Floor($r.hkx/1000000); $a=[SoulsFormats.TAE+Animation]::new([long]$r.id,$h,("a{0}_{1:000000}.hkt" -f $g3,([int]$r.hkx-$g3*1000000))); $map=@{}
 foreach($v in $r.events){ $o=$don[$v.d].Events[$v.i]; $p=$o.GetParameterBytes($false); if($v.h){ $q=[Convert]::FromHexString($v.h); if($q.Length -gt $p.Length){ if(@($q[$p.Length..($q.Length-1)]|? {$_}).Count){throw "long $($r.id) $($v.i)"}; $q=[byte[]]$q[0..($p.Length-1)] }; $p=[byte[]]($q+[byte[]]::new($p.Length-$q.Length)) }
  $e=[SoulsFormats.TAE+Event]::new([single]$v.s,[single]$v.e,[int]$o.Type,[int]$o.Unk04,[byte[]]$p,$false)
  if($null -eq $o.Group){throw "no group $($v.d) $($v.i)"}; $k="$($v.d)|$([array]::IndexOf(@($don[$v.d].EventGroups),$o.Group))"
  if(!$map.ContainsKey($k)){ $g=$o.Group.GetClone(); $a.EventGroups.Add($g); $map[$k]=$g }; $e.Group=$map[$k]; $a.Events.Add($e) }
 $t.Animations.Add($a) }
New-Item -ItemType Directory -Force "$w\tae\out"|Out-Null; $b=$t.Write(); if($b -isnot [byte[]]){$b=$b.ToArray()}; [IO.File]::WriteAllBytes("$w\tae\out\a318.tae",$b)
$n=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes("$w\tae\out\a318.tae"))
if($n.ID -ne $t.ID -or $n.Animations.Count -ne ($orig+1)){throw 'TAE dimensions'}
$a=$n.Animations[$orig];$g=@($a.EventGroups)
if($a.ID -ne 500050 -or !$a.MiniHeader.ImportsHKX -or $a.MiniHeader.ImportHKXSourceAnimID -ne 318500050 -or $a.AnimFileName -cne 'a318_500050.hkt'){throw 'bad miniheader'}
if($a.Events.Count -ne $plan.events.Count){throw 'event count'}
$events=@(for($i=0;$i -lt $a.Events.Count;$i++){
 $e=$a.Events[$i]
 if($null -eq $e.Group){throw "orphan event $i"}
 [ordered]@{i=$i;s=[double]$e.StartTime;e=[double]$e.EndTime;t=$e.Type;u=$e.Unk04;g=[array]::IndexOf($g,$e.Group);groupType=$e.Group.GroupType;h=[Convert]::ToHexString($e.GetParameterBytes($false)).ToLower()}
})
$events|ConvertTo-Json -Depth 4|Set-Content -Encoding utf8NoBOM "$w\tae\readback.json"
$n.Animations.RemoveAt($orig)
$bytes=$n.Write();if($bytes -isnot [byte[]]){$bytes=$bytes.ToArray()}
$origHash=(Get-FileHash "$w\tae\a318.tae").Hash
$back=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$bytes))
"TAE $($t.ID) +$($a.ID) $($a.AnimFileName) HKX $($a.MiniHeader.ImportHKXSourceAnimID) events $($events.Count), groups $($g.Count)"
"before $orig actions $origHash"
"after removing the new action in memory $back"
if($origHash -ne $back){throw 'previous animations did not round-trip'}
