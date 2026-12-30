# tae_build.ps1: head's a318.tae + tae/plan.json -> tae/out/a318.tae, read back: what was there is byte for byte the same, what is new is the plan
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"; $w=Split-Path $PSScriptRoot; $read={ param($p) [SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes($p)) }
$don=@{}; foreach($n in 'a318','a900','a25'){ foreach($a in (& $read "$w\tae\$n.tae").Animations){ $don["${n}:$($a.ID)"]=$a } }
$t=& $read "$w\tae\a318.tae"; $plan=Get-Content "$w\tae\plan.json" -Raw|ConvertFrom-Json
function Put($a,$events){ $map=@{}; foreach($v in $events){ $o=$don[$v.d].Events[$v.i]; $p=$o.GetParameterBytes($false)
  if($v.h){ $q=[Convert]::FromHexString($v.h); if($q.Length -ne $p.Length){throw "length $($a.ID) $($v.i) $($q.Length) $($p.Length)"}; $p=$q }
  $e=[SoulsFormats.TAE+Event]::new([single]$v.s,[single]$v.e,[int]$o.Type,[int]$o.Unk04,[byte[]]$p,$false); if($null -eq $o.Group){throw "no group $($v.d) $($v.i)"}
  $k="$($v.d)|$([Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($o.Group))"; if(!$map.ContainsKey($k)){ $g=$o.Group.GetClone(); $a.EventGroups.Add($g); $map[$k]=$g }; $e.Group=$map[$k]; $a.Events.Add($e) } }
$key={ param($e) '{0:f3}|{1:f3}|{2}|{3}|{4}' -f $e.StartTime,$e.EndTime,$e.Type,$e.Unk04,[Convert]::ToHexString($e.GetParameterBytes($false)).TrimEnd('0') }      # the writer pads the last event of a group with zeros
$old=@{}; foreach($a in $t.Animations){ $old[[string]$a.ID]=@($a.Events|%{& $key $_}) }
foreach($r in $plan.new){ if($t.Animations|? ID -eq $r.id){throw "taken $($r.id)"}
 $h=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new(); $h.ImportsHKX=$true; $h.ImportHKXSourceAnimID=[int]$r.hkx; $g3=[int][math]::Floor($r.hkx/1000000)
 $a=[SoulsFormats.TAE+Animation]::new([long]$r.id,$h,("a{0}_{1:000000}.hkt" -f $g3,([int]$r.hkx-$g3*1000000))); Put $a $r.events; $t.Animations.Add($a) }
foreach($r in $plan.add){ $a=@($t.Animations|? ID -eq $r.id); if($a.Count -ne 1){throw "missing $($r.id)"}; Put $a[0] $r.events }
$s=@($t.Animations|sort ID); $t.Animations.Clear(); $s|%{ $t.Animations.Add($_) }
New-Item -ItemType Directory -Force "$w\tae\out"|Out-Null; $b=$t.Write(); if($b -isnot [byte[]]){$b=$b.ToArray()}; [IO.File]::WriteAllBytes("$w\tae\out\a318.tae",$b)
$n=& $read "$w\tae\out\a318.tae"; $src=& $read "$w\tae\a318.tae"; $bad=0; $cnt=0
$want=@{}; foreach($k in $old.Keys){ $want[$k]=[Collections.Generic.List[string]]$old[$k] }
foreach($r in @($plan.new)+@($plan.add)){ $k=[string]$r.id; if(!$want.ContainsKey($k)){ $want[$k]=[Collections.Generic.List[string]]::new() }
 foreach($v in $r.events){ $o=$don[$v.d].Events[$v.i]; $want[$k].Add(('{0:f3}|{1:f3}|{2}|{3}|{4}' -f [single]$v.s,[single]$v.e,$o.Type,$o.Unk04,$(if($v.h){$v.h.ToUpper()}else{[Convert]::ToHexString($o.GetParameterBytes($false))}).TrimEnd('0'))) } }
if($n.Animations.Count -ne $want.Count){$bad++; "count $($n.Animations.Count) $($want.Count)"}
foreach($a in $n.Animations){ $got=@($a.Events|%{& $key $_}|sort); $w2=@($want[[string]$a.ID]|sort); if(Compare-Object $w2 $got){$bad++; "$($a.ID)"; Compare-Object $w2 $got|select -First 4|Out-Host}; if(@($a.Events|? {$null -eq $_.Group}).Count){$bad++}; $cnt+=$got.Count }
foreach($r in $plan.new){ $m=@($n.Animations|? ID -eq $r.id)[0].MiniHeader; if($m.ImportHKXSourceAnimID -ne $r.hkx){$bad++} }
foreach($a in $src.Animations){ $m=@($n.Animations|? ID -eq $a.ID)[0].MiniHeader; if($m.ImportHKXSourceAnimID -ne $a.MiniHeader.ImportHKXSourceAnimID -or $m.ImportsHKX -ne $a.MiniHeader.ImportsHKX){$bad++; "header $($a.ID)"} }
"TAE_$(if($bad){'FAIL'}else{'PASS'}) id $($n.ID) (was $($src.ID)) actions $($src.Animations.Count) -> $($n.Animations.Count) events $cnt size $($b.Length) sha $((Get-FileHash "$w\tae\out\a318.tae").Hash.Substring(0,12))"
