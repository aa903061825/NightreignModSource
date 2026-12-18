$ErrorActionPreference='Stop'
$w=$PSScriptRoot
Set-Location $w
$request=@{projectRoot=(Resolve-Path (Join-Path $w '../../..')).Path}
$utf8=[Text.UTF8Encoding]::new($false)
. (Join-Path $request.projectRoot 'tools/EldenNR-ComponentReplay/owner_common.ps1')
. (Join-Path $request.projectRoot 'tools/EldenNR-ComponentReplay/owner_tae.ps1')
Binder-Library
$policy='FULL_EVENT_GROUP_LAYOUT_V2'
$result=[ordered]@{}
$timings=@()
$dir=Join-Path $w 'out'
New-Item -ItemType Directory -Force "$dir/assets" | Out-Null
function Read-JudgeValue($ev){[BitConverter]::ToInt32($ev.GetParameterBytes($false),8)}
function Set-EventInteger($ev,$offset,[int]$value){
 [byte[]]$buf=($ev.GetParameterBytes($false)).Clone()
 [BitConverter]::GetBytes($value).CopyTo($buf,$offset)
 $ev.SetParameterBytes($false,$buf,$false)
}
$art=[SoulsFormats.TAE]::Read("$w/data/814/a814.tae")
$shot=@(($art.Animations|Where-Object ID -eq 40000).Events|Where-Object {$_.Type -eq 2 -and (Read-JudgeValue $_) -eq 3900})[0]
Need ($shot -and ([BitConverter]::ToInt32($shot.GetParameterBytes($false),0) -eq 80)) 'Missing native release'
$cues=@(($art.Animations|Where-Object ID -eq 40000).Events|Where-Object {
 ($_.Type -eq 96 -and [BitConverter]::ToInt32($_.GetParameterBytes($false),0) -eq 450340) -or
 ($_.Type -eq 129 -and [BitConverter]::ToInt32($_.GetParameterBytes($false),4) -eq 450340)
})
Need ($cues.Count -eq 2) 'Need native fire and sound'
function New-CueCopy($src,$a,$start,$end){
 $ev=$src.GetClone($false)
 $g=@($a.Events|Where-Object {$_.Type -eq $src.Type -and $_.Group.GroupType -eq $src.Group.GroupType})[0].Group
 if($null -eq $g){$g=[SoulsFormats.TAE+EventGroup]::new([int]$src.Group.GroupType);$a.EventGroups.Add($g)}
 $ev.Group=$g
 $ev.StartTime=[single]$start
 $ev.EndTime=[single]$end
 if($src.Type -eq 2){Set-EventInteger $ev 8 9710}
 else{
  # Both StateInfo fields occupy two bytes. Keep playback flags at 18/19.
  [byte[]]$buf=($ev.GetParameterBytes($false)).Clone()
  [BitConverter]::GetBytes([int16]31947).CopyTo($buf,16)
  $ev.SetParameterBytes($false,$buf,$false)
 }
 $a.Events.Add($ev)
}
foreach($cat in 25,27,37,270,271,687,814){
 $name="a$cat.tae"
 $t=[SoulsFormats.TAE]::Read("$w/data/$cat/$name")
 $before=@{};$added=@{}
 $targets=switch ($cat){
  814 {40000}
  {$_ -in 271,687} {30710,30715,32710,32715}
  default {30500,30510,30700,32500,32510,32700}
 }
 foreach($a in $t.Animations){
  if($a.ID -notin $targets){continue}
  $before[$a.ID]=Action-Hash $t $a $policy
  if($cat -eq 814){
   $switch=0
   foreach($e in $a.Events){
    if($e.Type -ne 96){continue}
    $old=[BitConverter]::ToInt32($e.GetParameterBytes($false),0)
    if($old -eq 450340){Set-EventInteger $e 0 89743100;$switch++}
    if($old -eq 450343){Set-EventInteger $e 0 89743102;$switch++}
   }
   Need ($switch -eq 2) 'art FX pair'
   $ref=@($a.Events|Where-Object {$_.Type -eq 2 -and (Read-JudgeValue $_) -eq 3903})[0]
   Need ($null -ne $ref -and $ref.StartTime -eq $shot.StartTime) 'secondary release timing'
   Need ([BitConverter]::ToInt32($ref.GetParameterBytes($false),0) -eq 80 -and [Math]::Abs($ref.StartTime-47/30.0) -lt 0.00001) 'Wrong launch point'
   Need (@($a.Events|Where-Object Type -eq 2).Count -eq 2) 'Expected just one wave and one spirit'
  }else{
   $swings=@($a.Events|Where-Object {$_.Type -eq 1 -and (Read-JudgeValue $_) -in 100,105,110,115,180,185,186,300,305,310,315,380,385,386} | Sort-Object StartTime)
   Need ($swings.Count -gt 0) "No attack $name $($a.ID)"
   $atk=$swings[0]
   $startFrame=if($a.ID -in 30500,30510,32500,32510){14}else{2}
   $start=$startFrame/30.0
   Need ($start -lt $atk.StartTime) 'Ignition after release'
   New-CueCopy $shot $a (($startFrame-2)/30.0) (($startFrame-1)/30.0)
   foreach($cue in $cues){New-CueCopy $cue $a $start $atk.StartTime}
   $g=@($a.Events|Where-Object {$_.Type -eq 2 -and $null -ne $_.Group})[0].Group
   if($null -eq $g){$g=[SoulsFormats.TAE+EventGroup]::new(2);$a.EventGroups.Add($g)}
   $e=$shot.GetClone($false);$e.Group=$g
   $e.StartTime=$atk.StartTime;$e.EndTime=[single]($atk.StartTime+0.1)
   $release=if($startFrame -eq 14){9707}else{9711}
   Set-EventInteger $e 8 $release
   $a.Events.Add($e)
   $timings+=@([ordered]@{group=$cat;action=$a.ID;hit=(Read-JudgeValue $atk);judge=$release;gate=[single](($startFrame-2)/30.0);ignite=[single]$start;time=$e.StartTime})
  }
  $added[$a.ID]=$a.Events.Count
 }
 Need ($before.Count -eq $targets.Count) "TAE targets $cat count=$($before.Count)"
 $dst="$dir/assets/$name"
 [IO.File]::WriteAllBytes($dst,$t.Write())
 $post=[SoulsFormats.TAE]::Read($dst)
 $list=@(foreach($a in $post.Animations){
  if(-not $before.ContainsKey($a.ID)){continue}
  Need ($a.Events.Count -eq $added[$a.ID]) "TAE count $cat $($a.ID)"
  $want=if($cat -eq 814){3900,3903}elseif($a.ID -in 30500,30510,32500,32510){9707,9710}else{9711,9710}
  foreach($j in $want){
   $events=@($a.Events|Where-Object {$_.Type -eq 2 -and (Read-JudgeValue $_) -eq $j})
   Need ($events.Count -eq 1 -and [BitConverter]::ToInt32($events[0].GetParameterBytes($false),0) -eq 80) "Type2 $j"
   if($j -in 9707,9711){Need ($events[0].StartTime -eq ($timings|Where-Object {$_.group -eq $cat -and $_.action -eq $a.ID}).time) "release timing"}
  }
  if($cat -ne 814){
   $timing=$timings|Where-Object {$_.group -eq $cat -and $_.action -eq $a.ID}
   foreach($cue in $cues){
    $match=@($a.Events|Where-Object {$_.Type -eq $cue.Type -and [BitConverter]::ToInt16($_.GetParameterBytes($false),16) -eq 31947})
    Need ($match.Count -eq 1 -and $match[0].StartTime -eq $timing.ignite -and $match[0].EndTime -eq $timing.time) 'Cue timing'
    [byte[]]$p=($match[0].GetParameterBytes($false)).Clone()
    $p[16]=0;$p[17]=0
    Need ([Convert]::ToHexString($p) -eq [Convert]::ToHexString($cue.GetParameterBytes($false))) 'Unexpected fire/sound payload delta'
   }
  }
  [ordered]@{id=$a.ID;before=$before[$a.ID];after=(Action-Hash $post $a $policy)}
 })
 $result["$cat"]=$list
 if($cat -in 25,27,37,270){
  # SoulsFormats may pad a zero-length Type 16 with eight zero bytes on write.
  # Compare full group/parameter fingerprints against an untouched round trip too.
  $source=[SoulsFormats.TAE]::Read("$w/data/$cat/$name")
  $baseline=[SoulsFormats.TAE]::Read($source.Write())
  foreach($aid in 30505,30515,32505,32515){
   $old=@($baseline.Animations|Where-Object ID -eq $aid)[0];$new=@($post.Animations|Where-Object ID -eq $aid)[0]
   Need ((Action-Hash $baseline $old $policy) -eq (Action-Hash $post $new $policy)) "Early release differs $cat $aid"
   $orig=@($source.Animations|Where-Object ID -eq $aid)[0]
   Need ((Action-Hash $source $orig) -eq (Action-Hash $post $new)) "Early release event changes $cat $aid"
  }
 }

 "$name $($list.Count)"
}
$result | ConvertTo-Json -Depth 10|Set-Content out/actions.json
$timings|ConvertTo-Json -Depth 5|Set-Content out/timings.json
