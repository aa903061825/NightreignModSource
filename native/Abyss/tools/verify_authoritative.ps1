param(
    [Parameter(Mandatory)][string]$Authority,
    [Parameter(Mandatory)][string]$Dump
)
$ErrorActionPreference = 'Stop'
$model = Get-Content -Raw -Encoding utf8 -LiteralPath $Dump | ConvertFrom-Json
$source = Get-Content -Raw -Encoding utf8 -LiteralPath $Authority
$pattern = '(?m)^\s*\{"(?<name>[^\"]+)", Period::(?<period>\w+), Effect::(?<effect>\w+), (?<per>-?[\d.]+), (?<reward>-?[\d.]+), (?<weight>\d+), (?<cap>\d+), Category::(?<category>\w+), "(?<summary>[^\"]+)", (?<boostCap>\d+), (?<boostPer>-?[\d.]+), (?<boostCost>-?[\d.]+), (?<boostSummary>nullptr|"[^\"]*")\}'
$rows = [regex]::Matches($source, $pattern)
if ($rows.Count -ne 18 -or $model.optionCount -ne 18) { throw "Expected 18 authoritative and dumped rows, got $($rows.Count)/$($model.optionCount)" }
$periods = @('FirstDay', 'LaterDays', 'AllDays')
$effects = @('Health','Attack','Toughness','Resistance','Mutation','SkyThunder','PlayerAttack','PlayerHealth','PlayerDamageTaken','Stamina','Flask','Ultimate','Heal','Rune','StatusResist','Erosion')
$categories = @('Enemy','Player')
$bindings = @{ Mutation='mutation'; PlayerAttack='attack'; PlayerHealth='health'; PlayerDamageTaken='damageTaken'; Stamina='stamina'; Flask='flask'; Ultimate='ultimate'; Heal='heal'; Rune='rune'; StatusResist='statusResist' }
$layerChecks = 0
for ($i = 0; $i -lt 18; $i++) {
    $a = $rows[$i].Groups; $m = $model.options[$i]
    if ($m.index -ne $i -or $m.name -cne $a['name'].Value -or $m.summary -cne $a['summary'].Value -or
        $m.period -ne [array]::IndexOf($periods, $a['period'].Value) -or
        $m.effect -ne [array]::IndexOf($effects, $a['effect'].Value) -or
        $m.category -ne [array]::IndexOf($categories, $a['category'].Value) -or
        [Math]::Abs($m.perLayer - [double]$a['per'].Value) -gt 1e-12 -or [Math]::Abs($m.reward - [double]$a['reward'].Value) -gt 1e-12 -or
        $m.difficultyWeight -ne [int]$a['weight'].Value -or $m.cap -ne [int]$a['cap'].Value -or
        $m.boostCap -ne [int]$a['boostCap'].Value -or [Math]::Abs($m.boostPerLayer - [double]$a['boostPer'].Value) -gt 1e-12 -or
        [Math]::Abs($m.boostCost - [double]$a['boostCost'].Value) -gt 1e-12 -or
        $m.boostSummary -cne $(if ($a['boostSummary'].Value -eq 'nullptr') { $null } else { $a['boostSummary'].Value.Trim('"') })) {
        throw "Authoritative option row $i differs from compiled model dump"
    }
    if ($m.cap + $m.boostCap -gt 63) { throw "Option $i exceeds six-bit value" }
    foreach ($layer in $m.layers) {
        $n = [int]$layer.layer
        $expectedFactor = if ($n -ge 0) { 1 + [double]$a['per'].Value * $n } else { 1 + [double]$a['boostPer'].Value * -$n }
        $effect = $a['effect'].Value
        if ($bindings.ContainsKey($effect)) {
            $key = $bindings[$effect]
            $expected = if ($effect -eq 'StatusResist') { [int][Math]::Round($expectedFactor - 1) } else { $expectedFactor }
            if ($effect -eq 'StatusResist') { $expected = if ($n -ge 0) { [int]([double]$a['per'].Value * $n) } else { [int]([double]$a['boostPer'].Value * -$n) } }
            if ([Math]::Abs([double]$layer.run.$key - $expected) -gt 1e-10) { throw "Compiled run effect $i/$n differs" }
            $layerChecks++
        }
    }
}
if ($model.rewardCurve -ne 1 -or $model.rewardFloor -ne .25 -or $model.boostDifficultyPerLayer -ne 1) { throw 'Global values differ' }
Write-Output "AUTHORITATIVE_DUMP_PASS rows=18 layer_effect_checks=$layerChecks"
