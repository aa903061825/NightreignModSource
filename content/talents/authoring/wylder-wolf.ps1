# Apply to a318 after the lightning follow-up edits.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$SoulsFormatsDll,
    [Parameter(Mandatory)][string]$OutputFile
)
$ErrorActionPreference = 'Stop'
Add-Type -LiteralPath (Resolve-Path -LiteralPath $SoulsFormatsDll).Path
$OutputFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $OutputFile) { throw "Output already exists: $OutputFile" }
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Source).Path)
$t=[SoulsFormats.TAE]::Read($bytes)
function Get-TaeClip($id){
 $a=@($t.Animations|Where-Object ID -eq $id)
 if($a.Count -ne 1){throw "missing or duplicate animation $id"}
 return $a[0]
}
function Get-EventArgument($e,[int]$offset=0){return [BitConverter]::ToInt32($e.GetParameterBytes($false),$offset)}
function Find-ClipEvent($a,$type,$val,$offset=0){
 $r=@($a.Events|Where-Object {$_.Type -eq $type -and (Get-EventArgument $_ $offset) -eq $val})
 if($r.Count -ne 1){throw "expected one $type/$val in $($a.ID), found $($r.Count)"}
 return $r[0]
}
function Assert-Time($e,$s,$end){
 if([math]::Abs($e.StartTime-$s) -gt .0001 -or [math]::Abs($e.EndTime-$end) -gt .0001){throw "window mismatch $($e.StartTime) $($e.EndTime)"}
}
function Add-ClipEvent($a,$template,$start,$end,$bytes){
 $e=[SoulsFormats.TAE+Event]::new([single]$start,[single]$end,[int]$template.Type,[int]$template.Unk04,[byte[]]$bytes,$false)
 $g=$template.Group.GetClone();$a.EventGroups.Add($g);$e.Group=$g;$a.Events.Add($e)
}
function Add-TaeMarker($a,$mark,$s,$end) {
 if(@($a.Events|Where-Object {$_.Type -in 66,67 -and (Get-EventArgument $_) -eq $mark}).Count){throw "duplicate $mark in $($a.ID)"}
 $template=Find-ClipEvent $a 66 $(if($a.ID -in 500040,500042){1267010}else{1267006})
 $q=[byte[]]$template.GetParameterBytes($false).Clone()
 if($q.Length -ne 16 -or [Convert]::ToHexString($q).Substring(8) -ne ('0'*24)){throw 'unexpected type 66 payload'}
 [BitConverter]::GetBytes([int]$mark).CopyTo($q,0)
 Add-ClipEvent $a $template $s $end $q
}
function Get-TaeSignature($a){
 $lines=foreach($e in $a.Events){
  if($null -eq $e.Group){throw "no event group $($a.ID)"}
  '{0:R},{1:R},{2},{3},{4}' -f $e.StartTime,$e.EndTime,$e.Type,$e.Unk04,[Convert]::ToHexString($e.GetParameterBytes($false)).TrimEnd('0')
 }
 return "$($a.MiniHeader.ImportHKXSourceAnimID):$($a.EventGroups.Count):"+(($lines|Sort-Object) -join ';')
}
$old=@{};foreach($a in $t.Animations){$old[[string]$a.ID]=Get-TaeSignature $a}
function Remove-ClawContact($id){
 $a=Get-TaeClip $id; $early=Find-ClipEvent $a 1 6010 8; Assert-Time $early 0 (1/3)
 $g=$early.Group
 if(!$a.Events.Remove($early)){throw 'contact removal'}
 if(!@($a.Events|Where-Object {[object]::ReferenceEquals($_.Group,$g)}).Count){[void]$a.EventGroups.Remove($g)}
}
 # Keep world collision, actor collision, and the original claw itself.
 Remove-ClawContact 500020
 $template=Find-ClipEvent (Get-TaeClip 500020) 760 1
 foreach($id in 500020,500023,500030,500021,500022){
  $a=Get-TaeClip $id
  $h=Find-ClipEvent $a 1 6019 8
  $head=$id -in 500020,500023,500030
  $hit=if($head){.73333}elseif($id -eq 500021){.8}else{.9}
  Assert-Time $h $hit $(if($id -eq 500030){100}else{$hit+2/15})
  if(@($a.Events|Where-Object {$_.Type -eq 0 -and (Get-EventArgument $_) -in (19,39,44,50,72)}).Count){throw "unexpected collision/recoil flag $id"}
  if($head){
   $e=Find-ClipEvent $a 760 1;Assert-Time $e .2 .8
   if([Convert]::ToHexString($e.GetParameterBytes($false)) -ne '010000005C8FA23FCDCC4C3F00006040000000006666A63F0000000000000000'){throw "760 $id"}
  }elseif(@($a.Events|Where-Object Type -eq 760).Count){throw "extra reach $id"}
  $ref=if($head){1.35}else{1.01}
  $limit=if($head){3.5}else{1.01}
  $end=if($head){.8}elseif($id -eq 500021){53/60}else{58/60}
  $q=[byte[]]$template.GetParameterBytes($false).Clone()
  $off=4
  foreach($v in $ref,0,$limit,0,1.3){[BitConverter]::GetBytes([single]$v).CopyTo($q,$off);$off+=4}
  if($head){
   $next=[SoulsFormats.TAE+Event]::new([single]0.1,[single]$end,760,[int]$e.Unk04,$q,$false)
   $next.Group=$e.Group;$a.Events[$a.Events.IndexOf($e)]=$next
  }else{Add-ClipEvent $a $template .1 $end $q}
 }
 foreach($v in @(500020,6602,.93333),@(500021,6603,1),@(500022,6604,1.1),@(500023,6602,.93333),@(500031,6602,.1)){
  $a=Get-TaeClip $v[0];$wave=Find-ClipEvent $a 2 $v[1] 8
  if([math]::Abs($wave.StartTime-$v[2]) -gt .0001){throw "wave $($v[0])"}
  Add-TaeMarker $a 8490070 $wave.StartTime $wave.EndTime
 }
 foreach($id in 500040,500042){
  $a=Get-TaeClip $id;$burst=Find-ClipEvent $a 2 7770 8
  if($id -eq 500040){Assert-Time $burst 1.5 1.58333}else{Assert-Time $burst .11667 .2}
  Add-TaeMarker $a 8973265 $burst.StartTime ($burst.StartTime+.1)
  Add-TaeMarker $a 1267039 $burst.StartTime ($burst.StartTime+.2)
 }
$expected=@{};foreach($a in $t.Animations){$expected[[string]$a.ID]=Get-TaeSignature $a}
$data=$t.Write();if($data -isnot [byte[]]){$data=$data.ToArray()}
$after=[SoulsFormats.TAE]::Read([byte[]]$data)
if($after.Animations.Count -ne $t.Animations.Count -or $after.ID -ne $t.ID){throw 'TAE header'}
foreach($a in $after.Animations){
 $key=[string]$a.ID;$sig=Get-TaeSignature $a
 if($expected[$key] -cne $sig){throw "readback mismatch $key"}
 if($old[$key] -cne $sig){"Changed $key"}
}

[IO.File]::WriteAllBytes($OutputFile,$data)
Get-FileHash -LiteralPath $OutputFile
