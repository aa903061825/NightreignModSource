# idle_tae.ps1 : Helen's idle, walk and entrance entries and the file each one plays
. "$PSScriptRoot\..\..\..\..\lib\souls.ps1"
$w=Split-Path $PSScriptRoot
foreach($p in (Get-ChildItem "$w\raw\chr\c370*.anibnd.dcx")){ $b=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($p.FullName))
 $h=($b.Files|?{$_.Name -match 'a\d{3}_(000\d{3}|001830|002000)\.hkx$'}|%{[IO.Path]::GetFileName($_.Name)}) -join ' '; if($h){"$($p.Name) hkx: $h"}
 foreach($f in ($b.Files|?{$_.Name -like '*.tae'})){ foreach($a in ([SoulsFormats.TAE]::Read($f.Bytes).Animations|?{$n=$_.ID%1000000; $n -in 0,10,20,1830,2000}))
  { $m=$a.MiniHeader; "$([IO.Path]::GetFileName($f.Name)) $($a.ID) $($m.Type) hkx=$($m.ImportHKXSourceAnimID) from=$($m.ImportFromAnimID) file=$($a.AnimFileName)" } } }
