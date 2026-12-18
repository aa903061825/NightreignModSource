[CmdletBinding()]
param([Parameter(Mandatory)][ValidateSet('err','native','current')][string]$Role,[switch]$Force)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$config=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'sources.json') | ConvertFrom-Json
$cc=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'comparison-sources.json') | ConvertFrom-Json
$out=Join-Path $root 'Catalogs/ERR'
$packageId=$null
if ($Role -eq 'err') {
    $reg=$config.regulation; $zh=$config.zhText; $en=$config.enText; $game='ER'
    $defs=Join-Path $root $config.definitionsDirectory
} elseif ($Role -eq 'native') {
    $reg=Join-Path $cc.nativeRoot 'regulation.bin'; $game='NR'; $defs=Join-Path $root $cc.nativeDefinitionDirectory
    $zh=Join-Path $out 'native-text/msg/zhocn/item_dlc01.msgbnd.dcx'
    $en=Join-Path $out 'native-text/msg/engus/item_dlc01.msgbnd.dcx'
} else {
    $packageId=$cc.packageId
    $overlay=$cc.overlay
    $reg=Join-Path $overlay 'regulation.bin'; $game='NR'; $defs=Join-Path $root $cc.nativeDefinitionDirectory
    $zh=Join-Path $overlay 'msg/zhocn/item_dlc01.msgbnd.dcx'
    $en=Join-Path $overlay 'msg/engus/item_dlc01.msgbnd.dcx'
}
$sources=@(@($reg,$zh,$en) | ForEach-Object {
    $f=Get-Item -LiteralPath $_
    [ordered]@{path=$f.FullName;bytes=$f.Length;modifiedUtc=$f.LastWriteTimeUtc.ToString('o');sha256=(Get-FileHash -LiteralPath $_).Hash.ToLowerInvariant()}
})
$identity=($sources | ForEach-Object {$_.sha256}) -join ':'
$identity+=':'+(Get-FileHash -LiteralPath $PSCommandPath).Hash+':'+(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'sources.json')).Hash
$identity+=':'+(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'comparison-sources.json')).Hash+':'+$packageId
$identity+=':'+(Get-FileHash -LiteralPath (Join-Path $root ($config.libraryDirectory+'/SoulsFormats.dll'))).Hash
$specs=@($config.tables | ForEach-Object {[ordered]@{name=$_.name;definition=$_.definition;fields=@($_.fields)}})
if ($game -eq 'NR') {
    foreach ($spec in $specs) { if($spec.name -eq 'Magic'){$spec.definition='Magic.xml'} }
    $specs+=@([ordered]@{name='AttachEffectParam';definition='AttachEffectParam.xml';fields=@('onHitSpEffect','passiveSpEffectId_1','passiveSpEffectId_2','passiveSpEffectId_3','permanentSpEffectId','attachTextId','overrideBaseEffectId','overrideEffectId','isPersistentEffect','displayedModifierValue')})
    $specs+=@([ordered]@{name='EquipParamCustomWeapon';definition='EquipParamCustomWeapon.xml';fields=@('targetWeaponId','swordArtsTableId','attachEffectTableId_1','attachEffectTableId_2','attachEffectTableId_3','attachEffectTableId_4','attachEffectTableId_5','attachEffectTableId_6','weaponLevel','isCursed')})
    $specs+=@([ordered]@{name='AttachEffectTableParam';definition='AttachEffectTableParam.xml';fields=@('attachEffectId','chanceWeight','chanceWeight_dlc')})
}
$effectDefinition=if($game -eq 'ER'){'SpEffect.xml'}else{'SpEffectParam.xml'}
foreach($name in @($specs | ForEach-Object {$_.definition})+@($effectDefinition)) {
    $p=Join-Path $defs $name
    if(Test-Path -LiteralPath $p){$identity+=':'+(Get-FileHash -LiteralPath $p).Hash}
}
$output=Join-Path $out ('comparison-'+$Role+'.json')
if ((Test-Path -LiteralPath $output) -and -not $Force) {
    $prior=Get-Content -Raw -LiteralPath $output | ConvertFrom-Json
    if($prior.identityKey -eq $identity){Write-Output "$Role comparison source unchanged";return}
}
[Runtime.InteropServices.NativeLibrary]::Load((Join-Path $root 'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll')) | Out-Null
Get-ChildItem -LiteralPath (Join-Path $root $config.libraryDirectory) -Filter '*.dll' -File | ForEach-Object {
    try {[Reflection.Assembly]::LoadFrom($_.FullName)|Out-Null}catch [BadImageFormatException]{}
}
$key=if($game -eq 'ER'){[SoulsFormats.Cryptography.RegulationDecryptor+RegulationKey]::EldenRing}else{[SoulsFormats.Cryptography.RegulationDecryptor+RegulationKey]::EldenRingNightreign}
$binder=[SoulsFormats.Cryptography.RegulationDecryptor]::DecryptBndWithKey($reg,$key)
function Read-Param([string]$name,[string]$definitionName){
    $member=@($binder.Files | Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/')) -eq ($name+'.param')})
    if($member.Count -ne 1){return $null}
    $param=[SoulsFormats.PARAM]::Read([byte[]]$member[0].Bytes)
    $def=[SoulsFormats.PARAMDEF]::XmlDeserialize((Join-Path $defs $definitionName),$true,$false)
    if($def.VersionAware){$param.ApplyRegulationVersionedParamdef($def,[ulong]::Parse($binder.Version))}else{$param.ApplyParamdef($def)}
    return $param
}
$extraFields=@('wepmotionCategory','weight','attackBasePhysics','attackBaseMagic','attackBaseFire','attackBaseThunder','attackBaseDark','staminaConsumptionRate','correctStrength','correctAgility','correctMagic','correctFaith','correctLuck','saWeaponDamage','throwAtkRate','isDualBlade','isAutoEquip','isDiscard','isDrop','enableSorcery','enableMiracle','isLuckyDrop','originEquipWep','baseChangeCategory','attachEffectId')
$tables=[ordered]@{};$unavailable=[Collections.Generic.List[string]]::new();$effectRoots=[Collections.Generic.HashSet[int]]::new()
foreach($spec in $specs){
    $param=Read-Param $spec.name $spec.definition
    if($null -eq $param){$unavailable.Add($spec.name);continue}
    $occ=@{};$fields=@($spec.fields)+$extraFields
    $tables[$spec.name]=@($param.Rows | ForEach-Object {
        $r=$_;$rk=[string]$r.ID;if(-not $occ.ContainsKey($rk)){$occ[$rk]=0}
        $cells=[ordered]@{}
        foreach($cell in $r.Cells){
            $cn=$cell.Def.InternalName
            if(($fields -contains $cn) -or $cn -match '^(refId[0-9_].*|refCategory[0-9]+|behaviorId|modelId|sortId|iconIdM|iconIdF)$'){$cells[$cn]=$cell.Value}
            if($spec.name -eq 'EquipParamWeapon' -and ($r.ID % 10000) -eq 0 -and $cn -match '^(residentSpEffectId[0-9]*|spEffectBehaviorId[0-9]+)$' -and [int]$cell.Value -gt 0){[void]$effectRoots.Add([int]$cell.Value)}
        }
        [ordered]@{id=$r.ID;occurrence=$occ[$rk];cells=$cells}
        $occ[$rk]++
    })
    Write-Output "$Role $($spec.name): $($tables[$spec.name].Count) rows"
}
if ($tables.Contains('AttachEffectParam')) {
    $attached=@{};foreach($w in $tables.EquipParamWeapon){if($w.id % 10000 -eq 0 -and $w.cells.Contains('attachEffectId') -and $w.cells.attachEffectId -gt 0){$attached[[int]$w.cells.attachEffectId]=$true}}
    $pools=@{}
    foreach($entry in $tables.AttachEffectTableParam){
        if($entry.cells.chanceWeight -gt 0 -or $entry.cells.chanceWeight_dlc -gt 0){
            $poolKey=[int]$entry.id;if(-not $pools.ContainsKey($poolKey)){$pools[$poolKey]=[Collections.Generic.HashSet[int]]::new()}
            [void]$pools[$poolKey].Add([int]$entry.cells.attachEffectId)
        }
    }
    foreach($carrier in $tables.EquipParamCustomWeapon){foreach($slot in 1..6){
        $poolKey=[int]$carrier.cells[('attachEffectTableId_'+$slot)]
        if($pools.ContainsKey($poolKey) -and $pools[$poolKey].Count -eq 1){foreach($aid in $pools[$poolKey]){if($aid -gt 0){$attached[$aid]=$true}}}
    }}
    foreach($a in $tables.AttachEffectParam){if($attached.ContainsKey([int]$a.id)){foreach($field in @('onHitSpEffect','passiveSpEffectId_1','passiveSpEffectId_2','passiveSpEffectId_3','permanentSpEffectId')){if($a.cells.Contains($field) -and [int]$a.cells[$field] -gt 0){[void]$effectRoots.Add([int]$a.cells[$field])}}}}
}
$ep=Read-Param 'SpEffectParam' $effectDefinition
$effectRows=@{};foreach($r in $ep.Rows){$effectRows[[int]$r.ID]=$r}
$effectFields=@('stateInfo','effectEndurance','motionInterval','conditionHp','conditionHpRate','maxHpRate','maxMpRate','maxStaminaRate','physicsAttackRate','magicAttackRate','fireAttackRate','thunderAttackRate','darkAttackRate','physicsAttackPowerRate','magicAttackPowerRate','fireAttackPowerRate','thunderAttackPowerRate','darkAttackPowerRate','physicsAttackPower','magicAttackPower','fireAttackPower','thunderAttackPower','darkAttackPower','slashDamageCutRate','blowDamageCutRate','thrustDamageCutRate','neutralDamageCutRate','magicDamageCutRate','fireDamageCutRate','thunderDamageCutRate','darkDamageCutRate','changeHpRate','changeHpPoint','changeMpRate','changeMpPoint','changeStaminaRate','changeStaminaPoint','hpRecoverRate','mpRecoverChangeSpeed','staminaRecoverChangeSpeed','consumeStaminaRate','staminaAttackRate','guardStaminaCutRate','saAttackPowerRate','toughnessDamageCutRate','poizonAttackPower','diseaseAttackPower','bloodAttackPower','freezeAttackPower','sleepAttackPower','madnessAttackPower','curseAttackPower','changeStrengthPoint','changeAgilityPoint','changeMagicPoint','changeFaithPoint','changeLuckPoint','replaceSpEffectId','cycleOccurrenceSpEffectId','atkOccurrenceSpEffectId','spCategory','categoryPriority','isDisableOnMultiPlay','hasTarget','targetSelf','targetFriend','targetEnemy')
$effects=[ordered]@{};$queue=[Collections.Generic.Queue[int]]::new();foreach($eid in $effectRoots){$queue.Enqueue($eid)}
while($queue.Count){
    $eid=$queue.Dequeue();$ek=[string]$eid
    if($effects.Contains($ek)){continue}
    if(-not $effectRows.ContainsKey($eid)){$effects[$ek]=[ordered]@{id=$eid;missing=$true};continue}
    $cells=[ordered]@{}
    foreach($cell in $effectRows[$eid].Cells){
        $cn=$cell.Def.InternalName
        if($effectFields -contains $cn){$cells[$cn]=$cell.Value}
        if($cn -in @('replaceSpEffectId','cycleOccurrenceSpEffectId','atkOccurrenceSpEffectId') -and [int]$cell.Value -gt 0){$queue.Enqueue([int]$cell.Value)}
    }
    $effects[$ek]=[ordered]@{id=$eid;cells=$cells}
}
$texts=[ordered]@{}
foreach($lang in @('zh','en')){
    $path=if($lang -eq 'zh'){$zh}else{$en};$b=[SoulsFormats.BND4]::Read([string]$path);$members=[ordered]@{}
    foreach($f in $b.Files){
        $name=[IO.Path]::GetFileNameWithoutExtension($f.Name.Replace('\','/'))
        if($name -notmatch '^(Weapon|Goods|Arts|Magic|Accessory|Protector|AttachEffect)(Name|Info|Caption|Effect)'){continue}
        $fmg=[SoulsFormats.FMG]::Read([byte[]]$f.Bytes)
        $members[$name]=[ordered]@{binderMemberId=$f.ID;entries=@($fmg.Entries|ForEach-Object{[ordered]@{id=$_.ID;text=$_.Text}})}
    }
    $texts[$lang]=$members
}
$result=[ordered]@{schemaVersion=1;role=$Role;game=$game;readAt=[DateTimeOffset]::Now.ToString('o');identityKey=$identity;packageId=$packageId;regulationVersion=$binder.Version;sourceFiles=$sources;tables=$tables;texts=$texts;effects=$effects;unavailableTables=@($unavailable)}
foreach($s in $sources){$f=Get-Item -LiteralPath $s.path;if($f.Length -ne $s.bytes -or $f.LastWriteTimeUtc.ToString('o') -ne $s.modifiedUtc){throw "Source changed while reading: $($s.path)"}}
$temp=$output+'.tmp';[IO.File]::WriteAllText($temp,($result|ConvertTo-Json -Depth 32 -Compress),[Text.UTF8Encoding]::new($false));[IO.File]::Move($temp,$output,$true)
Write-Output "$Role comparison extracted; weapon effect closure: $($effects.Count) definitions"
