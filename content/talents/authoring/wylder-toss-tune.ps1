# a318_500050 at 1.25 times the speed, damage reduction 1267098 in place of the invincibility. Apply after wylder-flip-jump.ps1.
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
$t=[SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Source).Path))
if($t.ID -ne 318000000){throw 'TAE id'}
$found=@($t.Animations | Where-Object ID -eq 500050); $a=$found[0]
if($found.Count -ne 1 -or !$a.MiniHeader.ImportsHKX -or $a.MiniHeader.ImportHKXSourceAnimID -ne 318500050){throw 'mini header'}
function Copy-Event($e,[byte[]]$v,[float]$start,[float]$end){
 $b=[byte[]]$e.GetParameterBytes($false).Clone();$v.CopyTo($b,0)
 $q=[SoulsFormats.TAE+Event]::new($start,$end,[int]$e.Type,[int]$e.Unk04,[byte[]]$b,$false)
 $q.Group=$e.Group
 return $q
}
for($i=0;$i -lt $a.Events.Count;$i++){
 $e=$a.Events[$i]
 # Every finite event of the source sits on a 60 Hz key. The clip keeps its 241 keys and plays them at 75 Hz.
 $e.StartTime=[single]([math]::Round($e.StartTime*60)/75.0)
 if($e.EndTime -lt 99){$e.EndTime=[single]([math]::Min(240.0,[math]::Round($e.EndTime*60.0))/75.0)}
 # Flag 94 is invincibility, 24 is super armour.
 if($i -eq 1 -and $e.Type -eq 0 -and [BitConverter]::ToInt32($e.GetParameterBytes($false),0) -eq 94){$a.Events[$i]=Copy-Event $e ([BitConverter]::GetBytes([int]24)) 0 3.2}
 if($e.Type -eq 224){
  if([BitConverter]::ToSingle($e.GetParameterBytes($false),0) -ne 240){throw 'turn'}
  $a.Events[$i]=Copy-Event $e ([BitConverter]::GetBytes([single]300)) $e.StartTime $e.EndTime
 }
}
$m=$a.Events[16]
if($m.Type -ne 66 -or [BitConverter]::ToInt32($m.GetParameterBytes($false),0) -ne 1267005){throw 'marker'}
$a.Events.Add((Copy-Event $m ([BitConverter]::GetBytes([int]1267098)) 0 3.2))
$data=$t.Write();if($data -isnot [byte[]]){$data=$data.ToArray()}
[IO.File]::WriteAllBytes($OutputFile,$data)
"$($a.ID) $($a.Events.Count) events"
Get-FileHash -LiteralPath $OutputFile
