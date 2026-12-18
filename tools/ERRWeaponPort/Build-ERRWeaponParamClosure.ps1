[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$AssessmentRoot,
    [int]$MaxDepth = 8
)

Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'

function Ensure-Directory([string]$Path){ if(-not(Test-Path -LiteralPath $Path)){ New-Item -ItemType Directory -Force -Path $Path|Out-Null } }
function Get-Rel([string]$Root,[string]$FullName){ $r=[IO.Path]::GetFullPath($Root).TrimEnd('\');$f=[IO.Path]::GetFullPath($FullName);$f.Substring($r.Length).TrimStart('\').Replace('\','/') }
function Canonical([string]$Text){ return (($Text.ToLowerInvariant() -replace '\.param$','') -replace '[^a-z0-9]','') }
function Detect-Delimiter([string]$Path){
    $line=Get-Content -LiteralPath $Path -TotalCount 1
    $counts=[ordered]@{','=([regex]::Matches($line,',')).Count;"`t"=([regex]::Matches($line,"`t")).Count;'|'=([regex]::Matches($line,'\|')).Count;';'=([regex]::Matches($line,';')).Count}
    return ($counts.GetEnumerator()|Sort-Object Value -Descending|Select-Object -First 1).Key
}
function Load-Table([string]$Path){
    $d=Detect-Delimiter $Path
    try { return @((Import-Csv -LiteralPath $Path -Delimiter $d)) } catch { return @() }
}
function Get-IdColumn([object[]]$Rows){
    if($Rows.Count -eq 0){return $null}
    $names=@($Rows[0].PSObject.Properties.Name)
    foreach($candidate in @('ID','Id','id','RowID','RowId','rowId','row_id')){ if($names -contains $candidate){return $candidate} }
    return $names[0]
}
function Normalize-Row([object]$Row){
    $o=[ordered]@{}
    foreach($p in $Row.PSObject.Properties|Sort-Object Name){ $o[$p.Name]=([string]$p.Value).Trim() }
    return ($o|ConvertTo-Json -Compress -Depth 4)
}
function Parse-Ids([string]$Value){
    if([string]::IsNullOrWhiteSpace($Value)){return @()}
    $out=New-Object System.Collections.Generic.HashSet[long]
    foreach($m in [regex]::Matches($Value,'(?<!\d)-?\d{1,10}(?!\d)')){
        $v=[long]0
        if([long]::TryParse($m.Value,[ref]$v) -and $v -gt 0){[void]$out.Add($v)}
    }
    return @($out)
}
function Resolve-ReferencedTable([string]$Field,[hashtable]$Available){
    $f=Canonical $Field
    $wanted=@()
    if($f -match 'originequipwep|baseweapon|parentweapon'){ $wanted+=@('EquipParamWeapon') }
    if($f -match 'reinforce.*(id|type)|reinforcetypeid'){ $wanted+=@('ReinforceParamWeapon') }
    if($f -match 'material.*set|mtrl.*set'){ $wanted+=@('EquipMtrlSetParam') }
    if($f -match 'swordarts|ashofwar'){ $wanted+=@('SwordArtsParam') }
    if($f -match 'speffect'){ $wanted+=@('SpEffectParam') }
    if($f -match 'bullet'){ $wanted+=@('Bullet') }
    if($f -match 'atkparam|attackparam'){ $wanted+=@('AtkParam_Pc','AtkParamPc','AtkParam') }
    if($f -match 'behavior|behaviour'){ $wanted+=@('BehaviorParam_PC','BehaviorParamPc','BehaviorParam') }
    if($f -match 'equipgem|gemparam|gemid'){ $wanted+=@('EquipParamGem') }
    if($f -match 'attackelementcorrect'){ $wanted+=@('AttackElementCorrectParam') }
    if($f -match 'correctgraph|calccorrectgraph'){ $wanted+=@('CalcCorrectGraph') }
    if($f -match 'throwparam'){ $wanted+=@('ThrowParam') }
    if($f -match 'weaponmodel|wepmodel'){ $wanted+=@('WeaponModelParam') }
    if($f -match 'protectorparam'){ $wanted+=@('EquipParamProtector') }
    foreach($w in $wanted){ $c=Canonical $w;if($Available.ContainsKey($c)){return $c} }
    return $null
}

$assessmentPath=Join-Path $AssessmentRoot 'assessment.json'
if(-not(Test-Path -LiteralPath $assessmentPath)){throw 'Run assessment first.'}
$assessment=Get-Content -LiteralPath $assessmentPath -Raw|ConvertFrom-Json
if($null -eq $assessment.SelectedHardCase){throw 'No selected hard case.'}
$weaponToken=[string]$assessment.SelectedHardCase.WeaponToken
$numericMatch=[regex]::Match($weaponToken,'(\d{3,8})$')
if(-not $numericMatch.Success){throw "No numeric model token in $weaponToken"}
$modelId=[long]$numericMatch.Groups[1].Value

$outRoot=Join-Path $AssessmentRoot 'hard-case-resolution\param-closure'
if(Test-Path -LiteralPath $outRoot){Remove-Item -LiteralPath $outRoot -Recurse -Force}
Ensure-Directory $outRoot
Ensure-Directory (Join-Path $outRoot 'rows')

$known='(?i)(EquipParamWeapon|ReinforceParamWeapon|EquipMtrlSetParam|SwordArtsParam|SpEffectParam|Bullet|AtkParam|BehaviorParam|EquipParamGem|AttackElementCorrectParam|CalcCorrectGraph|ThrowParam|WeaponModelParam)'
$sourceCandidates=@(Get-ChildItem -LiteralPath $SourceRoot -Recurse -File -ErrorAction SilentlyContinue|Where-Object{
    $_.Extension.ToLowerInvariant() -in @('.csv','.tsv','.txt') -and $_.Name -match $known -and $_.Length -le 536870912
})
$targetCandidates=@(Get-ChildItem -LiteralPath $TargetRoot -Recurse -File -ErrorAction SilentlyContinue|Where-Object{
    $_.FullName -notmatch '(?i)\\Archive\\|\\Testing\\ERR-Weapon-Port-Assessment\\' -and $_.Extension.ToLowerInvariant() -in @('.csv','.tsv','.txt') -and $_.Name -match $known -and $_.Length -le 536870912
})

$sourceTables=@{}
foreach($f in $sourceCandidates){
    $stem=[IO.Path]::GetFileNameWithoutExtension($f.Name)
    $c=Canonical $stem
    foreach($tableName in @('EquipParamWeapon','ReinforceParamWeapon','EquipMtrlSetParam','SwordArtsParam','SpEffectParam','Bullet','AtkParam_Pc','AtkParamPc','AtkParam','BehaviorParam_PC','BehaviorParamPc','BehaviorParam','EquipParamGem','AttackElementCorrectParam','CalcCorrectGraph','ThrowParam','WeaponModelParam')){
        $tc=Canonical $tableName
        if($c -match $tc -or $tc -match $c){ if(-not $sourceTables.ContainsKey($tc)){ $sourceTables[$tc]=$f }; break }
    }
}
$targetTables=@{}
foreach($f in $targetCandidates){
    $stem=[IO.Path]::GetFileNameWithoutExtension($f.Name)
    $c=Canonical $stem
    foreach($tableName in @('EquipParamWeapon','ReinforceParamWeapon','EquipMtrlSetParam','SwordArtsParam','SpEffectParam','Bullet','AtkParam_Pc','AtkParamPc','AtkParam','BehaviorParam_PC','BehaviorParamPc','BehaviorParam','EquipParamGem','AttackElementCorrectParam','CalcCorrectGraph','ThrowParam','WeaponModelParam')){
        $tc=Canonical $tableName
        if($c -match $tc -or $tc -match $c){ if(-not $targetTables.ContainsKey($tc)){ $targetTables[$tc]=$f }; break }
    }
}

$discovery=@()
foreach($k in $sourceTables.Keys|Sort-Object){$discovery+=[pscustomobject]@{Side='ERR';CanonicalTable=$k;Path=Get-Rel $SourceRoot $sourceTables[$k].FullName;Length=$sourceTables[$k].Length}}
foreach($k in $targetTables.Keys|Sort-Object){$discovery+=[pscustomobject]@{Side='NR';CanonicalTable=$k;Path=Get-Rel $TargetRoot $targetTables[$k].FullName;Length=$targetTables[$k].Length}}
$discovery|Export-Csv -LiteralPath (Join-Path $outRoot 'discovered-param-exports.csv') -NoTypeInformation -Encoding UTF8

$equipKey=Canonical 'EquipParamWeapon'
if(-not $sourceTables.ContainsKey($equipKey)){
    @"
# 参数闭包暂未生成

没有在 `SourceRoot` 中发现可读的 EquipParamWeapon CSV/TSV 导出。

资源闭包已经完成，但参数容器仍是二进制 `regulation.bin`。下一步应复用 `detected-tooling.csv` 中发现的 Smithbox/SoulsFormats/Nmodm 管线导出 ERR 与 NR 的参数表；禁止直接用 ERR 的 regulation.bin 覆盖 NR。
"@|Set-Content -LiteralPath (Join-Path $outRoot 'NO_READABLE_PARAM_EXPORT.md') -Encoding UTF8
    [ordered]@{Status='NO_READABLE_PARAM_EXPORT';WeaponToken=$weaponToken;ModelId=$modelId;SourceTables=$sourceTables.Count;TargetTables=$targetTables.Count}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $outRoot 'param-closure.json') -Encoding UTF8
    Write-Output "PARAM_CLOSURE_BLOCKED|Reason=NO_READABLE_PARAM_EXPORT|Token=$weaponToken"
    exit 0
}

$tableRows=@{}
$tableIdCols=@{}
$tableIndexes=@{}
foreach($k in $sourceTables.Keys){
    $rows=@(Load-Table $sourceTables[$k].FullName)
    if($rows.Count -eq 0){continue}
    $idCol=Get-IdColumn $rows
    $index=@{}
    foreach($row in $rows){
        $id=[long]0
        if([long]::TryParse(([string]$row.$idCol).Trim(),[ref]$id)){ $index[$id]=$row }
    }
    $tableRows[$k]=$rows;$tableIdCols[$k]=$idCol;$tableIndexes[$k]=$index
}

$equipRows=@($tableRows[$equipKey])
$equipIdCol=$tableIdCols[$equipKey]
$seedRows=New-Object System.Collections.Generic.List[object]
foreach($row in $equipRows){
    $matched=$false
    foreach($p in $row.PSObject.Properties){
        $fc=Canonical $p.Name
        if($fc -match 'modelid|equipmodelid|weaponmodelid'){
            $v=[long]0
            if([long]::TryParse(([string]$p.Value).Trim(),[ref]$v) -and $v -eq $modelId){$matched=$true;break}
        }
    }
    if(-not $matched){
        foreach($p in $row.PSObject.Properties){if(([string]$p.Value) -match [regex]::Escape($weaponToken)){$matched=$true;break}}
    }
    if($matched){$seedRows.Add($row)}
}
if($seedRows.Count -eq 0){
    foreach($row in $equipRows){
        foreach($p in $row.PSObject.Properties){
            $v=[long]0
            if([long]::TryParse(([string]$p.Value).Trim(),[ref]$v) -and $v -eq $modelId){$seedRows.Add($row);break}
        }
    }
}
if($seedRows.Count -eq 0){
    [ordered]@{Status='NO_EQUIP_WEAPON_SEED';WeaponToken=$weaponToken;ModelId=$modelId;EquipRows=$equipRows.Count}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $outRoot 'param-closure.json') -Encoding UTF8
    @"
# 未定位武器参数种子

已找到 EquipParamWeapon 导出，但没有任何行的模型字段或可见字段匹配 `$weaponToken` / `$modelId`。需要从 ERR 的 FMG/武器列表建立“武器名称 → EquipParamWeapon 行 ID → 模型 ID”映射，不能把模型编号直接当作参数行 ID。
"@|Set-Content -LiteralPath (Join-Path $outRoot 'NO_EQUIP_WEAPON_SEED.md') -Encoding UTF8
    Write-Output "PARAM_CLOSURE_BLOCKED|Reason=NO_EQUIP_WEAPON_SEED|Token=$weaponToken|ModelId=$modelId"
    exit 0
}

$queue=New-Object System.Collections.Generic.Queue[object]
$visited=New-Object System.Collections.Generic.HashSet[string] ([StringComparer]::OrdinalIgnoreCase)
$closure=New-Object System.Collections.Generic.List[object]
$edges=New-Object System.Collections.Generic.List[object]
foreach($row in $seedRows){
    $id=[long]$row.$equipIdCol
    $queue.Enqueue([pscustomobject]@{Table=$equipKey;Id=$id;Depth=0;FromTable='';FromId='';ViaField='seed-model-match'})
}
while($queue.Count -gt 0){
    $node=$queue.Dequeue();$vk="$($node.Table):$($node.Id)"
    if($visited.Contains($vk)){continue};[void]$visited.Add($vk)
    if(-not $tableIndexes.ContainsKey($node.Table)){continue}
    $idx=$tableIndexes[$node.Table]
    if(-not $idx.ContainsKey([long]$node.Id)){continue}
    $row=$idx[[long]$node.Id]
    $closure.Add([pscustomobject]@{Table=$node.Table;RowId=[long]$node.Id;Depth=$node.Depth;FromTable=$node.FromTable;FromRowId=$node.FromId;ViaField=$node.ViaField;RowJson=Normalize-Row $row})
    if($node.Depth -ge $MaxDepth){continue}
    foreach($p in $row.PSObject.Properties){
        $toTable=Resolve-ReferencedTable $p.Name $sourceTables
        if($null -eq $toTable){continue}
        foreach($id in Parse-Ids ([string]$p.Value)){
            if($tableIndexes.ContainsKey($toTable) -and $tableIndexes[$toTable].ContainsKey([long]$id)){
                $edges.Add([pscustomobject]@{FromTable=$node.Table;FromRowId=[long]$node.Id;Field=$p.Name;Value=[string]$p.Value;ToTable=$toTable;ToRowId=[long]$id;Depth=$node.Depth+1})
                $queue.Enqueue([pscustomobject]@{Table=$toTable;Id=[long]$id;Depth=$node.Depth+1;FromTable=$node.Table;FromId=[long]$node.Id;ViaField=$p.Name})
            }
        }
    }
}

$closure|Sort-Object Table,RowId|Export-Csv -LiteralPath (Join-Path $outRoot 'param-closure-rows.csv') -NoTypeInformation -Encoding UTF8
$edges|Sort-Object FromTable,FromRowId,Field|Export-Csv -LiteralPath (Join-Path $outRoot 'param-reference-graph.csv') -NoTypeInformation -Encoding UTF8

foreach($group in $closure|Group-Object Table){
    $table=$group.Name;$rows=@();foreach($c in $group.Group){$rows+=$tableIndexes[$table][[long]$c.RowId]}
    $rows|Export-Csv -LiteralPath (Join-Path $outRoot ('rows\'+$table+'.csv')) -NoTypeInformation -Encoding UTF8
}

$targetLoaded=@{};$targetIdCols=@{};$targetIndexes=@{}
foreach($k in $targetTables.Keys){
    $rows=@(Load-Table $targetTables[$k].FullName);if($rows.Count -eq 0){continue}
    $idCol=Get-IdColumn $rows;$idx=@{}
    foreach($row in $rows){$id=[long]0;if([long]::TryParse(([string]$row.$idCol).Trim(),[ref]$id)){$idx[$id]=$row}}
    $targetLoaded[$k]=$rows;$targetIdCols[$k]=$idCol;$targetIndexes[$k]=$idx
}
$collisionRows=New-Object System.Collections.Generic.List[object]
foreach($c in $closure){
    $status='target-table-not-exported'
    $targetJson=''
    if($targetIndexes.ContainsKey($c.Table)){
        if($targetIndexes[$c.Table].ContainsKey([long]$c.RowId)){
            $targetJson=Normalize-Row $targetIndexes[$c.Table][[long]$c.RowId]
            $status=if($targetJson -eq $c.RowJson){'same-id-identical-row'}else{'same-id-different-row-remap-required'}
        }else{$status='id-free-in-target'}
    }
    $collisionRows.Add([pscustomobject]@{Table=$c.Table;RowId=$c.RowId;Status=$status;SourceRowJson=$c.RowJson;TargetRowJson=$targetJson})
}
$collisionRows|Sort-Object Status,Table,RowId|Export-Csv -LiteralPath (Join-Path $outRoot 'param-id-collisions.csv') -NoTypeInformation -Encoding UTF8

$remap=@($collisionRows|Where-Object Status -eq 'same-id-different-row-remap-required')
$missingTargetTables=@($collisionRows|Where-Object Status -eq 'target-table-not-exported')
$status=if($remap.Count -eq 0 -and $missingTargetTables.Count -eq 0){'CLOSURE_READY_FOR_ROW_MERGE'}else{'CLOSURE_BUILT_REMAP_OR_TARGET_EXPORT_REQUIRED'}
$result=[ordered]@{Status=$status;GeneratedAt=(Get-Date).ToString('o');WeaponToken=$weaponToken;ModelId=$modelId;SeedRows=$seedRows.Count;ClosureRows=$closure.Count;ReferenceEdges=$edges.Count;Tables=@($closure|Select-Object -ExpandProperty Table -Unique|Sort-Object);IdCollisionsRequiringRemap=$remap.Count;RowsWithoutTargetTableExport=$missingTargetTables.Count}
$result|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $outRoot 'param-closure.json') -Encoding UTF8

$md=New-Object System.Collections.Generic.List[string]
$md.Add("# 参数引用闭包：$weaponToken")
$md.Add('')
$md.Add("- 状态：**$status**")
$md.Add("- EquipParamWeapon 种子行：$($seedRows.Count)")
$md.Add("- 闭包参数行：$($closure.Count)")
$md.Add("- 引用边：$($edges.Count)")
$md.Add("- 涉及表：$((@($result.Tables)) -join '、')")
$md.Add("- 需要 ID 重映射的冲突行：$($remap.Count)")
$md.Add("- 缺少 NR 表导出的行：$($missingTargetTables.Count)")
$md.Add('')
$md.Add('已生成按表拆分的源行、引用图和 ID 冲突表。此工具不会自行挑选新 ID，也不会写入 regulation.bin；新 ID 必须遵守项目保留区与现有补丁占用情况。')
$md|Set-Content -LiteralPath (Join-Path $outRoot 'PARAM-CLOSURE.md') -Encoding UTF8

Write-Output ("PARAM_CLOSURE_DONE|Status={0}|Token={1}|Seeds={2}|Rows={3}|Edges={4}|Remap={5}|MissingTargetExports={6}" -f $status,$weaponToken,$seedRows.Count,$closure.Count,$edges.Count,$remap.Count,$missingTargetTables.Count)
