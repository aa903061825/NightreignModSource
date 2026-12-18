[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$OutputRoot
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Ensure-Directory([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -ItemType Directory -Force -Path $Path | Out-Null
    }
}

function Get-NormalizedRelativePath([string]$Root, [string]$FullName) {
    $rootFull = [System.IO.Path]::GetFullPath($Root).TrimEnd('\')
    $fileFull = [System.IO.Path]::GetFullPath($FullName)
    if (-not $fileFull.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Path '$FullName' is not below '$Root'."
    }
    return $fileFull.Substring($rootFull.Length).TrimStart('\').Replace('\','/')
}

function Get-WeaponTokens([string]$Text) {
    $tokens = New-Object System.Collections.Generic.HashSet[string] ([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($m in [regex]::Matches($Text, '(?i)(wp_[a-z0-9]+_[0-9]{3,6}|wp_[0-9]{3,6})')) {
        [void]$tokens.Add($m.Groups[1].Value.ToLowerInvariant())
    }
    return @($tokens | Sort-Object)
}

function Get-FileCategory([string]$RelativePath, [string]$Name) {
    $p = $RelativePath.ToLowerInvariant()
    $n = $Name.ToLowerInvariant()
    if ($n -eq 'regulation.bin' -or $p -match '(^|/)(param|params)(/|$)' -or $n -match '(parambnd|paramdef|param\.csv|param\.tsv)') { return 'Param' }
    if ($n -match '\.(partsbnd|partsbnd\.dcx|flver|flver\.dcx|geombnd|geombnd\.dcx)$' -or $p -match '(^|/)(parts|model|models)(/|$)') { return 'Model' }
    if ($n -match '\.(tpf|tpf\.dcx|texbnd|texbnd\.dcx|matbin|matbin\.dcx|mtd|dds)$' -or $p -match '(^|/)(material|materials|texture|textures)(/|$)') { return 'MaterialTexture' }
    if ($n -match '\.(anibnd|anibnd\.dcx|behbnd|behbnd\.dcx|hkx|tae|tae\.dcx)$' -or $p -match '(^|/)(action|animation|animations|behavior|behaviour)(/|$)') { return 'AnimationBehavior' }
    if ($n -match '\.(ffxbnd|ffxbnd\.dcx|sfxbnd|sfxbnd\.dcx|fxr|fxr3|ffxreslist)$' -or $p -match '(^|/)(sfx|vfx|effect|effects)(/|$)') { return 'SfxVfx' }
    if ($n -match '\.(wem|bnk|awb|acb|fsb)$' -or $p -match '(^|/)(sound|audio|wwise)(/|$)') { return 'Audio' }
    if ($n -match '\.(emevd|emevd\.dcx|esd|esd\.dcx|lua|luabnd|luabnd\.dcx)$' -or $p -match '(^|/)(event|events|script|scripts)(/|$)') { return 'EventScript' }
    if ($n -match '\.(msgbnd|msgbnd\.dcx|fmg)$' -or $p -match '(^|/)(msg|message|messages|text)(/|$)') { return 'Text' }
    if ($p -match '(^|/)(menu|icon|icons|ui)(/|$)' -or $n -match '(icon|menu).*\.(tpf|tpf\.dcx|dds|png)$') { return 'UIIcon' }
    if ($n -match '\.(csv|tsv|json|jsonc|xml|yml|yaml|toml|ini|cfg|md|txt|ps1|py|cs)$') { return 'ToolExport' }
    return 'Other'
}

function Test-ExcludedPath([string]$RelativePath, [bool]$IsTarget) {
    $p = '/' + $RelativePath.ToLowerInvariant().TrimStart('/')
    if ($p -match '/\.git/' -or $p -match '/\.svn/' -or $p -match '/node_modules/' -or $p -match '/__pycache__/') { return $true }
    if ($IsTarget) {
        if ($p -match '^/archive/' -or $p -match '^/testing/' -or $p -match '^/logs?/' -or $p -match '^/backups?/' -or $p -match '^/tools/errweaponport/') { return $true }
    }
    return $false
}

function Get-RelevantInventory([string]$Root, [bool]$IsTarget) {
    $items = New-Object System.Collections.Generic.List[object]
    Get-ChildItem -LiteralPath $Root -Recurse -File -Force -ErrorAction SilentlyContinue | ForEach-Object {
        $rel = Get-NormalizedRelativePath $Root $_.FullName
        if (Test-ExcludedPath $rel $IsTarget) { return }
        $category = Get-FileCategory $rel $_.Name
        $tokens = @(Get-WeaponTokens $rel)
        $isRelevant = ($category -ne 'Other') -or ($tokens.Count -gt 0) -or ($rel -match '(?i)weapon|wep')
        if (-not $isRelevant) { return }
        $items.Add([pscustomobject]@{
            Root = $Root
            RelativePath = $rel
            FullName = $_.FullName
            Name = $_.Name
            Length = [int64]$_.Length
            LastWriteUtc = $_.LastWriteTimeUtc.ToString('o')
            Category = $category
            WeaponTokens = ($tokens -join ';')
        })
    }
    return @($items)
}

function Get-Sha256Cached([string]$Path, [hashtable]$Cache) {
    if ($Cache.ContainsKey($Path)) { return [string]$Cache[$Path] }
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    $Cache[$Path] = $hash
    return $hash
}

function Get-ProductKind([string]$Root) {
    $names = @(Get-ChildItem -LiteralPath $Root -File -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Name)
    if ($names -contains 'nightreign.exe' -or (Test-Path -LiteralPath (Join-Path $Root 'nightreign.exe'))) { return 'ELDEN RING NIGHTREIGN' }
    if ($names -contains 'eldenring.exe' -or (Test-Path -LiteralPath (Join-Path $Root 'eldenring.exe'))) { return 'ELDEN RING' }
    $all = ($names -join ' ').ToLowerInvariant()
    if ($all -match 'nightreign') { return 'ELDEN RING NIGHTREIGN-like' }
    if ($all -match 'eldenring') { return 'ELDEN RING-like' }
    return 'Unknown/mod workspace'
}

function Find-Tooling([string]$Root) {
    $patterns = '(?i)(smithbox|dsmapstudio|witchybnd|yabber|soulsformats|nmodm|provider-cli|paramdex|regulation|modengine|emevd|hkx|tae)'
    $results = New-Object System.Collections.Generic.List[object]
    Get-ChildItem -LiteralPath $Root -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
        $_.Name -match $patterns
    } | Select-Object -First 400 | ForEach-Object {
        $results.Add([pscustomobject]@{
            RelativePath = Get-NormalizedRelativePath $Root $_.FullName
            Length = [int64]$_.Length
            LastWriteUtc = $_.LastWriteTimeUtc.ToString('o')
        })
    }
    return @($results)
}

function Get-TextReferenceHits([string]$Root, [string]$Token, [string]$ExcludeRoot) {
    $allowed = @('.csv','.tsv','.json','.jsonc','.xml','.yml','.yaml','.toml','.ini','.cfg','.md','.txt','.ps1','.py','.cs','.lua')
    $hits = New-Object System.Collections.Generic.List[object]
    Get-ChildItem -LiteralPath $Root -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
        $allowed -contains $_.Extension.ToLowerInvariant() -and $_.Length -le 33554432 -and -not $_.FullName.StartsWith($ExcludeRoot, [System.StringComparison]::OrdinalIgnoreCase)
    } | ForEach-Object {
        try {
            $matches = Select-String -LiteralPath $_.FullName -SimpleMatch -Pattern $Token -ErrorAction Stop
            foreach ($m in $matches | Select-Object -First 100) {
                $lineText = [string]$m.Line
                if ($lineText.Length -gt 800) { $lineText = $lineText.Substring(0,800) }
                $hits.Add([pscustomobject]@{
                    RelativePath = Get-NormalizedRelativePath $Root $_.FullName
                    LineNumber = [int]$m.LineNumber
                    Line = $lineText
                })
            }
        } catch { }
    }
    return @($hits)
}

if (-not (Test-Path -LiteralPath $SourceRoot -PathType Container)) { throw "Source root not found: $SourceRoot" }
if (-not (Test-Path -LiteralPath $TargetRoot -PathType Container)) { throw "Target root not found: $TargetRoot" }

Ensure-Directory $OutputRoot
$toolRoot = Join-Path $TargetRoot 'tools\ERRWeaponPort'
Ensure-Directory $toolRoot

$sourceInventory = @(Get-RelevantInventory $SourceRoot $false)
$targetInventory = @(Get-RelevantInventory $TargetRoot $true)

$sourceMap = @{}
foreach ($x in $sourceInventory) { $sourceMap[$x.RelativePath.ToLowerInvariant()] = $x }
$targetMap = @{}
foreach ($x in $targetInventory) { $targetMap[$x.RelativePath.ToLowerInvariant()] = $x }

$sourceOnly = New-Object System.Collections.Generic.List[object]
$targetOnly = New-Object System.Collections.Generic.List[object]
$identical = New-Object System.Collections.Generic.List[object]
$conflicts = New-Object System.Collections.Generic.List[object]
$hashCache = @{}

foreach ($key in $sourceMap.Keys) {
    $s = $sourceMap[$key]
    if (-not $targetMap.ContainsKey($key)) {
        $sourceOnly.Add([pscustomobject]@{
            RelativePath=$s.RelativePath; Category=$s.Category; Length=$s.Length; WeaponTokens=$s.WeaponTokens; SourceHash=''
        })
        continue
    }
    $t = $targetMap[$key]
    $sh = Get-Sha256Cached $s.FullName $hashCache
    $th = Get-Sha256Cached $t.FullName $hashCache
    if ($sh -eq $th) {
        $identical.Add([pscustomobject]@{RelativePath=$s.RelativePath; Category=$s.Category; Length=$s.Length; Hash=$sh; WeaponTokens=$s.WeaponTokens})
    } else {
        $conflicts.Add([pscustomobject]@{
            RelativePath=$s.RelativePath; Category=$s.Category; SourceLength=$s.Length; TargetLength=$t.Length;
            SourceHash=$sh; TargetHash=$th; WeaponTokens=$s.WeaponTokens
        })
    }
}
foreach ($key in $targetMap.Keys) {
    if (-not $sourceMap.ContainsKey($key)) {
        $t = $targetMap[$key]
        $targetOnly.Add([pscustomobject]@{RelativePath=$t.RelativePath; Category=$t.Category; Length=$t.Length; WeaponTokens=$t.WeaponTokens})
    }
}

$categoryWeights = @{
    'Model'=6; 'MaterialTexture'=5; 'AnimationBehavior'=9; 'SfxVfx'=7; 'Audio'=6;
    'EventScript'=10; 'UIIcon'=3; 'Text'=2; 'Param'=8; 'ToolExport'=1; 'Other'=1
}
$candidateRows = New-Object System.Collections.Generic.List[object]
$allTokens = New-Object System.Collections.Generic.HashSet[string] ([System.StringComparer]::OrdinalIgnoreCase)
foreach ($row in @($sourceOnly) + @($conflicts)) {
    foreach ($token in ([string]$row.WeaponTokens -split ';' | Where-Object { $_ })) { [void]$allTokens.Add($token) }
}
foreach ($token in $allTokens) {
    $files = @(@($sourceOnly) + @($conflicts) | Where-Object { (';' + $_.WeaponTokens + ';') -like ('*;' + $token + ';*') })
    $categories = @($files | Select-Object -ExpandProperty Category -Unique | Sort-Object)
    $score = 0
    foreach ($f in $files) {
        $w = if ($categoryWeights.ContainsKey($f.Category)) { [int]$categoryWeights[$f.Category] } else { 1 }
        $score += $w
        if ($f.PSObject.Properties.Name -contains 'SourceHash') { $score += 2 }
    }
    if ($categories -contains 'AnimationBehavior') { $score += 12 }
    if ($categories -contains 'EventScript') { $score += 12 }
    if ($categories -contains 'SfxVfx') { $score += 8 }
    if (($categories -contains 'Model') -and ($categories -contains 'MaterialTexture')) { $score += 8 }
    $grade = if (($categories -contains 'EventScript') -or ($categories -contains 'AnimationBehavior')) { 'D-行为/动作级' }
             elseif (($categories -contains 'Model') -or ($categories -contains 'MaterialTexture') -or ($categories -contains 'SfxVfx')) { 'C-自定义资源级' }
             elseif ($categories -contains 'Param') { 'B-参数闭包级' }
             else { 'A-轻量资源级' }
    $candidateRows.Add([pscustomobject]@{
        WeaponToken=$token; HardnessScore=$score; Grade=$grade; FileCount=$files.Count;
        Categories=($categories -join ';'); Files=(($files | Select-Object -ExpandProperty RelativePath | Sort-Object) -join ';')
    })
}
$candidates = @($candidateRows | Sort-Object @{Expression='HardnessScore';Descending=$true}, @{Expression='WeaponToken';Descending=$false})
$selected = $null
if ($candidates.Count -gt 0) { $selected = $candidates[0] }

$tooling = @(Find-Tooling $TargetRoot)
$sourceProduct = Get-ProductKind $SourceRoot
$targetProduct = Get-ProductKind $TargetRoot
$crossTitle = ($sourceProduct -ne 'Unknown/mod workspace' -and $targetProduct -ne 'Unknown/mod workspace' -and $sourceProduct -ne $targetProduct)

$sourceOnly | Sort-Object Category,RelativePath | Export-Csv -LiteralPath (Join-Path $OutputRoot 'source-only.csv') -NoTypeInformation -Encoding UTF8
$targetOnly | Sort-Object Category,RelativePath | Export-Csv -LiteralPath (Join-Path $OutputRoot 'target-only.csv') -NoTypeInformation -Encoding UTF8
$conflicts | Sort-Object Category,RelativePath | Export-Csv -LiteralPath (Join-Path $OutputRoot 'path-conflicts.csv') -NoTypeInformation -Encoding UTF8
$identical | Sort-Object Category,RelativePath | Export-Csv -LiteralPath (Join-Path $OutputRoot 'identical-files.csv') -NoTypeInformation -Encoding UTF8
$candidates | Export-Csv -LiteralPath (Join-Path $OutputRoot 'weapon-candidates.csv') -NoTypeInformation -Encoding UTF8
$tooling | Export-Csv -LiteralPath (Join-Path $OutputRoot 'detected-tooling.csv') -NoTypeInformation -Encoding UTF8

$stageRoot = Join-Path $OutputRoot 'hard-case-stage'
if (Test-Path -LiteralPath $stageRoot) { Remove-Item -LiteralPath $stageRoot -Recurse -Force }
Ensure-Directory $stageRoot
$stagePayload = Join-Path $stageRoot 'payload-from-ERR'
Ensure-Directory $stagePayload
$stageManifest = New-Object System.Collections.Generic.List[object]
$textHits = @()
if ($null -ne $selected) {
    $token = [string]$selected.WeaponToken
    $selectedSourceRows = @($sourceInventory | Where-Object { (';' + $_.WeaponTokens + ';') -like ('*;' + $token + ';*') })
    foreach ($s in $selectedSourceRows) {
        $dest = Join-Path $stagePayload ($s.RelativePath.Replace('/','\'))
        Ensure-Directory ([System.IO.Path]::GetDirectoryName($dest))
        Copy-Item -LiteralPath $s.FullName -Destination $dest -Force
        $targetStatus = 'missing-in-target'
        $targetHash = ''
        $key = $s.RelativePath.ToLowerInvariant()
        $sourceHash = Get-Sha256Cached $s.FullName $hashCache
        if ($targetMap.ContainsKey($key)) {
            $targetHash = Get-Sha256Cached $targetMap[$key].FullName $hashCache
            $targetStatus = if ($targetHash -eq $sourceHash) { 'identical-in-target' } else { 'conflict-different-content' }
        }
        $stageManifest.Add([pscustomobject]@{
            WeaponToken=$token; RelativePath=$s.RelativePath; Category=$s.Category; SourceLength=$s.Length;
            SourceHash=$sourceHash; TargetStatus=$targetStatus; TargetHash=$targetHash
        })
    }
    $textHits = @(Get-TextReferenceHits $SourceRoot $token $OutputRoot)
    $textHits | Export-Csv -LiteralPath (Join-Path $stageRoot 'text-reference-hits.csv') -NoTypeInformation -Encoding UTF8
    $stageManifest | Export-Csv -LiteralPath (Join-Path $stageRoot 'payload-manifest.csv') -NoTypeInformation -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $stageRoot 'selected-candidate.txt') -Value @(
        "WeaponToken=$token",
        "Grade=$($selected.Grade)",
        "HardnessScore=$($selected.HardnessScore)",
        "Categories=$($selected.Categories)",
        "PayloadFiles=$($stageManifest.Count)",
        "TextReferenceHits=$($textHits.Count)"
    ) -Encoding UTF8
} else {
    Set-Content -LiteralPath (Join-Path $stageRoot 'selected-candidate.txt') -Value 'No wp_* candidate could be inferred from loose filenames.' -Encoding UTF8
}

$paramExportHits = New-Object System.Collections.Generic.List[object]
if ($null -ne $selected) {
    $numeric = ([regex]::Match([string]$selected.WeaponToken, '(\d{3,6})$')).Groups[1].Value
    if ($numeric) {
        Get-ChildItem -LiteralPath $SourceRoot -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
            $_.Extension.ToLowerInvariant() -in @('.csv','.tsv','.json','.xml','.txt') -and $_.Length -le 67108864 -and $_.Name -match '(?i)(param|weapon|behavior|atk|speffect|bullet|swordarts|reinforce|mtrl)'
        } | ForEach-Object {
            try {
                $matches = Select-String -LiteralPath $_.FullName -Pattern ('(?<!\d)' + [regex]::Escape($numeric) + '(?!\d)') -ErrorAction Stop
                foreach ($m in $matches | Select-Object -First 200) {
                    $lineText = [string]$m.Line
                    if ($lineText.Length -gt 1200) { $lineText = $lineText.Substring(0,1200) }
                    $paramExportHits.Add([pscustomobject]@{
                        RelativePath=Get-NormalizedRelativePath $SourceRoot $_.FullName;
                        LineNumber=[int]$m.LineNumber; NumericToken=$numeric; Line=$lineText
                    })
                }
            } catch { }
        }
    }
}
$paramExportHits | Export-Csv -LiteralPath (Join-Path $stageRoot 'param-reference-hits.csv') -NoTypeInformation -Encoding UTF8

$categorySummary = @()
$allCategories = @(@($sourceOnly | Select-Object -ExpandProperty Category) + @($conflicts | Select-Object -ExpandProperty Category) | Sort-Object -Unique)
foreach ($cat in $allCategories) {
    $categorySummary += [pscustomobject]@{
        Category=$cat
        SourceOnly=@($sourceOnly | Where-Object Category -eq $cat).Count
        Conflicts=@($conflicts | Where-Object Category -eq $cat).Count
    }
}
$categorySummary | Export-Csv -LiteralPath (Join-Path $OutputRoot 'category-summary.csv') -NoTypeInformation -Encoding UTF8

$reportObject = [ordered]@{
    SchemaVersion = 1
    GeneratedAt = (Get-Date).ToString('o')
    SourceRoot = $SourceRoot
    TargetRoot = $TargetRoot
    SourceProduct = $sourceProduct
    TargetProduct = $targetProduct
    CrossTitleDetected = $crossTitle
    Counts = [ordered]@{
        SourceRelevantFiles = $sourceInventory.Count
        TargetRelevantFiles = $targetInventory.Count
        SourceOnly = $sourceOnly.Count
        TargetOnly = $targetOnly.Count
        Identical = $identical.Count
        Conflicts = $conflicts.Count
        WeaponCandidates = $candidates.Count
        DetectedTooling = $tooling.Count
    }
    SelectedHardCase = if ($null -eq $selected) { $null } else { $selected }
    HardCasePayloadFileCount = $stageManifest.Count
    HardCaseTextReferenceHits = $textHits.Count
    HardCaseParamReferenceHits = $paramExportHits.Count
}
$reportObject | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $OutputRoot 'assessment.json') -Encoding UTF8

$md = New-Object System.Collections.Generic.List[string]
$md.Add('# ERR → NR 武器移植评估')
$md.Add('')
$md.Add("- 生成时间：$($reportObject.GeneratedAt)")
$md.Add("- 来源：`$SourceRoot`（$sourceProduct）")
$md.Add("- 目标：`$TargetRoot`（$targetProduct）")
$md.Add("- 检出跨作品／跨运行时：**$crossTitle**")
$md.Add('')
$md.Add('## 结论')
$md.Add('')
if ($crossTitle) {
    $md.Add('不能直接覆盖 `regulation.bin`、同名行为包或公共特效包。必须按武器做参数行级合并，并对模型、材质、动作、行为、SFX、音频、图标和文本建立依赖闭包。')
} else {
    $md.Add('仍不建议整包覆盖。应按武器做参数行级合并，并对同名资源进行哈希冲突判定。')
}
$md.Add('本次工具只读扫描两个工程，并把最高难度候选复制到隔离暂存目录；没有写入 NR 运行目录，也没有覆盖现有 `regulation.bin`。')
$md.Add('')
$md.Add('## 规模')
$md.Add('')
$md.Add("- ERR 相关文件：$($sourceInventory.Count)")
$md.Add("- NR 相关文件：$($targetInventory.Count)")
$md.Add("- ERR 独有：$($sourceOnly.Count)")
$md.Add("- 同路径但内容冲突：$($conflicts.Count)")
$md.Add("- 内容完全相同：$($identical.Count)")
$md.Add("- 可识别武器资源候选：$($candidates.Count)")
$md.Add('')
$md.Add('## 移植难度分级')
$md.Add('')
$md.Add('| 等级 | 范围 | 处理方式 |')
$md.Add('|---|---|---|')
$md.Add('| A | 只改数值／文本，复用 NR 现有模型、动作、特效 | 参数行与 FMG 合并即可 |')
$md.Add('| B | 新武器参数行、强化路线、战技及 SpEffect/Bullet 引用 | 做参数引用闭包与 ID 重映射 |')
$md.Add('| C | 自定义模型、材质、贴图、图标或 SFX | 参数闭包之外还要迁移资源并解决同路径冲突 |')
$md.Add('| D | 自定义动作、行为、事件脚本、形态切换或音频 | 需要行为级适配；不能靠参数复制完成 |')
$md.Add('| E | ERR 与 NR 运行时／资源格式不兼容，或 DLC 资源在 NR 中不存在 | 需要重新绑定／转换资源，个别内容可能必须重做 |')
$md.Add('')
$md.Add('## 最高难度候选')
$md.Add('')
if ($null -ne $selected) {
    $md.Add(('- 资源标识：{0}' -f $selected.WeaponToken))
    $md.Add("- 等级：**$($selected.Grade)**")
    $md.Add("- 难度分：$($selected.HardnessScore)")
    $md.Add("- 涉及类别：$($selected.Categories)")
    $md.Add("- 已隔离复制资源：$($stageManifest.Count) 个")
    $md.Add("- 文本引用命中：$($textHits.Count) 条")
    $md.Add("- 参数导出引用命中：$($paramExportHits.Count) 条")
    $md.Add('')
    $md.Add('暂存位置：`hard-case-stage\payload-from-ERR`。该目录是依赖分析输入，不是可直接覆盖 NR 的成品包。')
} else {
    $md.Add('未能从松散文件名中识别 `wp_*` 武器标识。通常意味着武器资源仍封装在公共 BND／regulation 容器中，需要先使用工程已有的解包／参数导出工具。')
}
$md.Add('')
$md.Add('## 已解决的高风险问题')
$md.Add('')
$md.Add('1. 以 SHA-256 区分“同名同内容”和“同名不同内容”，避免把 NR 已修改资源误判为可覆盖文件。')
$md.Add('2. 最高难度候选单独暂存，保留输入文件。')
$md.Add('3. 自动收集 `wp_*` 资源、可读文本引用及可见参数导出引用，为后续行级 ID 重映射提供闭包输入。')
$md.Add('4. 明确把参数、模型材质、动作行为、SFX、音频、图标文本分别统计，防止“游戏里能生成武器但黑模／无动作／无声／战技失效”的伪完成。')
$md.Add('')
$md.Add('## 下一道硬门槛')
$md.Add('')
$md.Add('只有在 `param-reference-hits.csv` 能覆盖 EquipParamWeapon → ReinforceParamWeapon / EquipMtrlSetParam / SwordArtsParam / BehaviorParam / AtkParam / SpEffectParam / Bullet 等引用后，才能生成可实机验证包。若这里为空，应先把 ERR 与 NR 的 regulation 参数导出为 CSV／JSON，或接入工程现有 SoulsFormats/Smithbox/Nmodm 管线。')
$md.Add('')
$md.Add('## 输出文件')
$md.Add('')
$md.Add('- `weapon-candidates.csv`：候选武器及难度分。')
$md.Add('- `path-conflicts.csv`：同路径、不同内容，禁止直接覆盖。')
$md.Add('- `source-only.csv`：ERR 独有资源。')
$md.Add('- `detected-tooling.csv`：工程内可复用工具链。')
$md.Add('- `hard-case-stage\payload-manifest.csv`：最高难度候选资源清单与目标冲突状态。')
$md.Add('- `hard-case-stage\text-reference-hits.csv`：文本引用命中。')
$md.Add('- `hard-case-stage\param-reference-hits.csv`：参数导出引用命中。')
$md | Set-Content -LiteralPath (Join-Path $OutputRoot 'ASSESSMENT.md') -Encoding UTF8

$readme = @"
# ERRWeaponPort 工具

运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\Invoke-ERRWeaponAssessment.ps1
```

安全边界：

- 只读扫描 `SourceRoot` 和 `TargetRoot` 的活动文件。
- 输出只写入 `OutputRoot`。
- 不覆盖 NR 的 `regulation.bin`、行为包、公共特效包或验收归档。
- `hard-case-stage` 是分析暂存，不是可直接加载的测试包。
"@
$readme | Set-Content -LiteralPath (Join-Path $toolRoot 'README.md') -Encoding UTF8

Write-Output ("ASSESSMENT_OK|Output={0}|Candidates={1}|Conflicts={2}|Selected={3}|Payload={4}|ParamHits={5}" -f $OutputRoot,$candidates.Count,$conflicts.Count,($(if ($null -eq $selected) {'NONE'} else {$selected.WeaponToken})),$stageManifest.Count,$paramExportHits.Count)
