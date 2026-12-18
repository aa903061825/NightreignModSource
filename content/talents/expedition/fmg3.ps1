param([Parameter(Mandatory)][string]$Base,[Parameter(Mandatory)][string]$Tree,[Parameter(Mandatory)][string]$Cur,[Parameter(Mandatory)][string]$Out)
# FMG entry-level three-way merge: tree's changes (base -> tree) onto cur. Header (version / encoding) from cur.
# Exit 3 when the same entry was changed differently on both sides (nothing written).
$ErrorActionPreference='Stop'
[Reflection.Assembly]::LoadFrom((Join-Path $PSScriptRoot '../../../tools/InspectParamRows/bin/Release/net8.0/SoulsFormats.dll'))|Out-Null
function Map($p){ $f=[SoulsFormats.FMG]::Read($p); $m=@{}; foreach($e in $f.Entries){ if($m.ContainsKey($e.ID)){throw "duplicate id $($e.ID) in $p"}; $m[$e.ID]=$e.Text }; ,@($f,$m) }
$b=Map $Base; $t=Map $Tree; $c=Map $Cur
$bm=$b[1]; $tm=$t[1]; $cm=$c[1]
$MISSING='<missing>'
function G($m,$k){ if($m.ContainsKey($k)){ $v=$m[$k]; if($null -eq $v){'<null>'}else{$v} }else{$MISSING} }
$ids=New-Object 'System.Collections.Generic.SortedSet[int]'
foreach($k in @($bm.Keys)+@($tm.Keys)+@($cm.Keys)){ [void]$ids.Add([int]$k) }
$fromTree=0;$same=0;$conf=@()
$res=New-Object 'System.Collections.Generic.List[object]'
foreach($id in $ids){
 $bv=G $bm $id; $tv=G $tm $id; $cv=G $cm $id
 if($tv -ceq $bv){ $v=$cv }
 elseif($cv -ceq $bv){ $v=$tv; $fromTree++ }
 elseif($tv -ceq $cv){ $v=$cv; $same++ }
 else{ $conf+=$id; continue }
 if($v -cne $MISSING){ $res.Add(@($id,$v)) }
}
if($conf.Count){ "FMG3_CONFLICT|n=$($conf.Count)|ids=$(($conf|Select-Object -First 20) -join ',')"; exit 3 }
$f=$c[0]; $f.Entries.Clear()
foreach($r in $res){ $txt=if($r[1] -ceq '<null>'){$null}else{$r[1]}; $f.Entries.Add([SoulsFormats.FMG+Entry]::new($r[0],$txt)) }
$f.Write($Out)
"FMG3_OK|entries=$($res.Count)|from_tree=$fromTree|both_same=$same"
