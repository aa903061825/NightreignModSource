# Copy the six flip slashes of a318 to a jump-only set (500060-500063, 500070, 500071). Apply after wylder-wolf.ps1.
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
$bytes=[IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Source).Path)
$from=[SoulsFormats.TAE]::Read($bytes); $t=[SoulsFormats.TAE]::Read($bytes)
# Keep the same group order and the same order inside each group. Never round the times.
$ids=500020,500021,500022,500023,500030,500031
$judge=@{6019=6072;6602=6073;6603=6074;6604=6075}
foreach($a in $from.Animations){
 if($a.ID -notin $ids){continue}
 if($t.Animations.ID -contains ($a.ID+40)){throw "exists $($a.ID+40)"}
 $n=[SoulsFormats.TAE+Animation]::new([long]($a.ID+40),$a.MiniHeader,$a.AnimFileName)
 $groups=@{}; $aff=0; $weapon=0; $blade=0; $wave=0
 foreach($e in $a.Events){
  $p=[byte[]]$e.GetParameterBytes($false).Clone()
  if($e.Type -in 1,2){
   $j=[BitConverter]::ToInt32($p,8);$state=[BitConverter]::ToInt16($p,14)
   # Charged-attack extras stay with the original set.
   if($e.Type -eq 2 -and $j -in 9000,9010,9020,9030,9050,9060,9070,9071,9072,9080 -and $state -in 2211,2213,2214,2216,2218,2221,2224,2228){$aff++;continue}
   if($e.Type -eq 2 -and $state -in 31960,31961){
    if($j -notin ((6021..6032)+(6038..6046))){throw "unexpected weapon $j"}
    $weapon++;continue
   }
   if($judge.ContainsKey($j)){
    [BitConverter]::GetBytes([int]$judge[$j]).CopyTo($p,8)
    if($e.Type -eq 1 -and $j -eq 6019){$blade++}elseif($e.Type -eq 2 -and $j -in 6602,6603,6604){$wave++}else{throw "unexpected $j"}
   }elseif($j -notin 6047,6048 -or $state -ne 2094){throw "extra judge $j $state"}
  }
  $ev=[SoulsFormats.TAE+Event]::new($e.StartTime,$e.EndTime,$e.Type,$e.Unk04,$p,$false)
  $k=$a.EventGroups.IndexOf($e.Group); if($k -lt 0){throw 'missing group'}
  if(!$groups.ContainsKey($k)){$groups[$k]=$e.Group.GetClone()}
  $ev.Group=$groups[$k]; $n.Events.Add($ev)
 }
 foreach($k in ($groups.Keys|Sort-Object)){$n.EventGroups.Add($groups[$k])}
 $land=[int]($a.ID -ne 500030)
 if($aff -ne 12*$land -or $weapon -ne 14*$land -or $wave -ne $land -or $blade -ne [int]($a.ID -ne 500031)){throw "counts $aff $weapon $blade $wave"}
 $t.Animations.Add($n)
 "$($a.ID) -> $($n.ID), $($a.Events.Count) -> $($n.Events.Count) events"
}
$data=$t.Write();if($data -isnot [byte[]]){$data=$data.ToArray()}
[IO.File]::WriteAllBytes($OutputFile,$data)
Get-FileHash -LiteralPath $OutputFile
