# gesture_tae.ps1 : event times of the summon stance (551000) and the Helen call (551010) in the rolling base
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$b=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes("$w\raw\chr\c0000.anibnd.dcx"))
$t=[SoulsFormats.TAE]::Read(($b.Files|?{$_.Name -like '*a905.tae'}|Select-Object -First 1).Bytes)
foreach($i in 551000,551010){ "== $i"
 foreach($e in (($t.Animations|?{$_.ID -eq $i}|Select-Object -First 1).Events|Sort-Object StartTime)){
  $p=$e.GetParameterBytes($false); $v=@(for($k=0;$k -lt 4 -and $k*4+4 -le $p.Length;$k++){[BitConverter]::ToInt32($p,$k*4)})
  '{0:N3}-{1:N3} t{2} {3}' -f $e.StartTime,$e.EndTime,$e.Type,($v -join ',') } }
