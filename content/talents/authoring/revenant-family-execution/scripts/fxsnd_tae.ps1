# fxsnd_tae.ps1 : sound (129), effect (95-123), decal and damage (0-5, 304, 307) events of every native moment this move borrows
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$w=Split-Path $PSScriptRoot
function Show-Events($file,$pattern,$ids,$label){
 if(-not (Test-Path $file)){"-- missing $file";return}
 $b=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($file))
 foreach($f in ($b.Files|?{$_.Name -match $pattern})){ $t=[SoulsFormats.TAE]::Read($f.Bytes)
  foreach($a in ($t.Animations|?{$_.ID -in $ids})){ $m=$a.MiniHeader; "== $label $([IO.Path]::GetFileName($f.Name)) $($a.ID) $($m.Type) from=$($m.ImportFromAnimID) hkx=$($m.ImportHKXSourceAnimID)"
   foreach($e in ($a.Events|?{$_.Type -in 0,1,2,5,67,66,304,307 -or ($_.Type -ge 95 -and $_.Type -le 139)}|Sort-Object StartTime)){
    $p=$e.GetParameterBytes($false); $v=@(for($k=0;$k -lt 4 -and $k*4+4 -le $p.Length;$k++){[BitConverter]::ToInt32($p,$k*4)})
    if($e.Type -eq 0 -and $v[0] -ne 51 -and $v[0] -ne 68 -and $v[0] -ne 27){continue}
    '  {0:N3}-{1:N3} t{2} {3}' -f $e.StartTime,$e.EndTime,$e.Type,($v -join ',') } } } }
Show-Events "$w\raw\chr\c3700.anibnd.dcx" '\.tae$' @(1830,2000,4100,4001830,4020005,20005) 'Helen'
$base="$w\raw\chr\c0000.anibnd.dcx"
"base $base"
Show-Events $base 'a0?(23|40|00|31|905)\.tae$' @(31700,31710,31750,551010) 'Player'
Show-Events "$w\raw\chr\c4300.anibnd.dcx" '\.tae$' @(11000,11010,11060,11070) 'Soldier'
