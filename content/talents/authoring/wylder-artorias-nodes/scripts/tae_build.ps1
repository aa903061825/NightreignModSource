# tae_build.ps1: tae/plan.json -> tae/out/a318.tae (shell = a44 with its own actions taken out), then reads it back
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"; $w=Split-Path $PSScriptRoot
$h0=Get-Content "$w\data\head.json" -Raw|ConvertFrom-Json -AsHashtable; if(!(Test-Path "$w\tae\a44.tae")){ $b=[SoulsFormats.BND4]::Read([string]$h0['chr/c0000.anibnd.dcx'].path); $f=@($b.Files|? Name -match '\\a44\.tae$'); if(!$f){throw 'no a44'}; [IO.File]::WriteAllBytes("$w\tae\a44.tae",[byte[]]$f[0].Bytes.ToArray()); if(@($b.Files|? {$_.ID -eq 5000318 -or $_.Name -match '\\a318\.tae$'}).Count){throw 'a318 taken'} }
$src=@{}; foreach($n in 'a900','a825','a879','a25'){ $src[$n]=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes("$w\tae\$n.tae")) }; $don=@{}; foreach($n in $src.Keys){ foreach($a in $src[$n].Animations){ $don["${n}:$($a.ID)"]=$a } }
$t=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes("$w\tae\a44.tae")); $t.ID=318000000; $t.Animations.Clear(); $plan=Get-Content "$w\tae\plan.json" -Raw|ConvertFrom-Json
foreach($r in $plan){
 $h=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new(); $h.ImportsHKX=$true; $h.ImportHKXSourceAnimID=[int]$r.hkx
 $g3=[int][math]::Floor($r.hkx/1000000); $a=[SoulsFormats.TAE+Animation]::new([long]$r.id,$h,("a{0}_{1:000000}.hkt" -f $g3,([int]$r.hkx-$g3*1000000))); $map=@{}
 foreach($v in $r.events){ $o=$don[$v.d].Events[$v.i]; $p=$o.GetParameterBytes($false); if($v.h){ $q=[Convert]::FromHexString($v.h); if($q.Length -gt $p.Length){ if(@($q[$p.Length..($q.Length-1)]|? {$_}).Count){throw "long $($r.id) $($v.i)"}; $q=[byte[]]$q[0..($p.Length-1)] }; $p=[byte[]]($q+[byte[]]::new($p.Length-$q.Length)) }
  $e=[SoulsFormats.TAE+Event]::new([single]$v.s,[single]$v.e,[int]$o.Type,[int]$o.Unk04,[byte[]]$p,$false)
  if($null -eq $o.Group){throw "no group $($v.d) $($v.i)"}; $k="$($v.d)|$([Runtime.CompilerServices.RuntimeHelpers]::GetHashCode($o.Group))"
  if(!$map.ContainsKey($k)){ $g=$o.Group.GetClone(); $a.EventGroups.Add($g); $map[$k]=$g }; $e.Group=$map[$k]; $a.Events.Add($e) }
 $t.Animations.Add($a) }
New-Item -ItemType Directory -Force "$w\tae\out"|Out-Null; $b=$t.Write(); if($b -isnot [byte[]]){$b=$b.ToArray()}; [IO.File]::WriteAllBytes("$w\tae\out\a318.tae",$b)
$n=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes("$w\tae\out\a318.tae")); $bad=0;$cnt=0
foreach($r in $plan){ $a=@($n.Animations|? ID -eq $r.id); if($a.Count -ne 1 -or !$a[0].MiniHeader.ImportsHKX -or $a[0].MiniHeader.ImportHKXSourceAnimID -ne $r.hkx){$bad++;continue}; $a=$a[0]
 if($a.Events.Count -ne $r.events.Count -or @($a.Events|? {$null -eq $_.Group}).Count){$bad++}
 $f={param($s,$e,$t,$x) '{0:f3}|{1:f3}|{2}|{3}' -f $s,$e,$t,$x.TrimEnd('0')}
 $want=@($r.events|%{ $o=$don[$_.d].Events[$_.i]; & $f ([double]$_.s) ([double]$_.e) $o.Type $(if($_.h){$_.h.ToUpper()}else{[Convert]::ToHexString($o.GetParameterBytes($false))}) }|sort); $got=@($a.Events|%{ & $f $_.StartTime $_.EndTime $_.Type ([Convert]::ToHexString($_.GetParameterBytes($false))) }|sort); if(Compare-Object $want $got){$bad++; Compare-Object $want $got|select -First 4|Out-Host}; $cnt+=$a.Events.Count }
"a318.tae id $($n.ID) actions $($n.Animations.Count) events $cnt wrong $bad size $($b.Length)"
