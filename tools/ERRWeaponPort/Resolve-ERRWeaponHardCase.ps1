[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][string]$TargetRoot,
    [Parameter(Mandatory)][string]$AssessmentRoot,
    [int]$MaxReferenceDepth = 3,
    [int64]$MaxBinaryScanBytes = 100663296
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Ensure-Directory([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { New-Item -ItemType Directory -Force -Path $Path | Out-Null }
}

function Get-Rel([string]$Root,[string]$FullName) {
    $r=[System.IO.Path]::GetFullPath($Root).TrimEnd('\')
    $f=[System.IO.Path]::GetFullPath($FullName)
    return $f.Substring($r.Length).TrimStart('\').Replace('\','/')
}

function Get-Hash([string]$Path,[hashtable]$Cache) {
    if ($Cache.ContainsKey($Path)) { return [string]$Cache[$Path] }
    $h=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    $Cache[$Path]=$h
    return $h
}

function Get-Category([string]$Path) {
    $p=$Path.ToLowerInvariant()
    if ($p -match '\.(partsbnd|partsbnd\.dcx|flver|flver\.dcx|geombnd|geombnd\.dcx)$') { return 'Model' }
    if ($p -match '\.(tpf|tpf\.dcx|texbnd|texbnd\.dcx|matbin|matbin\.dcx|mtd|dds|tga|tif|png)$') { return 'MaterialTexture' }
    if ($p -match '\.(anibnd|anibnd\.dcx|behbnd|behbnd\.dcx|hkx|tae|tae\.dcx)$') { return 'AnimationBehavior' }
    if ($p -match '\.(ffxbnd|ffxbnd\.dcx|sfxbnd|sfxbnd\.dcx|fxr|fxr3|ffxreslist)$') { return 'SfxVfx' }
    if ($p -match '\.(wem|bnk|awb|acb|fsb)$') { return 'Audio' }
    if ($p -match '\.(emevd|emevd\.dcx|esd|esd\.dcx|lua|luabnd|luabnd\.dcx)$') { return 'EventScript' }
    if ($p -match '\.(msgbnd|msgbnd\.dcx|fmg)$') { return 'Text' }
    if ($p -match '\.(csv|tsv|json|xml|yml|yaml|txt|md)$') { return 'TextExport' }
    return 'Other'
}

function Get-PrintableStrings([string]$Path,[int64]$Limit) {
    $info=Get-Item -LiteralPath $Path
    if ($info.Length -gt $Limit) { return @() }
    $bytes=[System.IO.File]::ReadAllBytes($Path)
    $out=New-Object System.Collections.Generic.HashSet[string] ([System.StringComparer]::OrdinalIgnoreCase)
    $sb=New-Object System.Text.StringBuilder
    foreach($b in $bytes) {
        if ($b -ge 32 -and $b -le 126) { [void]$sb.Append([char]$b) }
        else {
            if ($sb.Length -ge 4 -and $sb.Length -le 512) { [void]$out.Add($sb.ToString()) }
            [void]$sb.Clear()
        }
    }
    if ($sb.Length -ge 4 -and $sb.Length -le 512) { [void]$out.Add($sb.ToString()) }
    [void]$sb.Clear()
    for($i=0;$i -lt ($bytes.Length-1);$i+=2) {
        $lo=$bytes[$i]; $hi=$bytes[$i+1]
        if ($hi -eq 0 -and $lo -ge 32 -and $lo -le 126) { [void]$sb.Append([char]$lo) }
        else {
            if ($sb.Length -ge 4 -and $sb.Length -le 512) { [void]$out.Add($sb.ToString()) }
            [void]$sb.Clear()
        }
    }
    if ($sb.Length -ge 4 -and $sb.Length -le 512) { [void]$out.Add($sb.ToString()) }
    return @($out)
}

function Get-ReferenceKeys([string[]]$Strings) {
    $keys=New-Object System.Collections.Generic.HashSet[string] ([System.StringComparer]::OrdinalIgnoreCase)
    $extPattern='(?i)([a-z0-9_./\\\-]{2,220}\.(?:tpf|dds|tga|tif|png|matbin|mtd|flver|partsbnd|hkx|tae|fxr|wem|bnk|anibnd|behbnd))(?:\.dcx)?'
    foreach($s in $Strings) {
        foreach($m in [regex]::Matches($s,$extPattern)) {
            $raw=$m.Groups[1].Value.Replace('/','\')
            $leaf=[System.IO.Path]::GetFileName($raw)
            if ($leaf) {
                [void]$keys.Add($leaf.ToLowerInvariant())
                $stem=[System.IO.Path]::GetFileNameWithoutExtension($leaf)
                if ($stem.Length -ge 4) { [void]$keys.Add($stem.ToLowerInvariant()) }
            }
        }
        foreach($m in [regex]::Matches($s,'(?i)\b([a-z]{1,4}_[a-z0-9_]{3,80})\b')) {
            $k=$m.Groups[1].Value.ToLowerInvariant()
            if ($k -match '^(wp_|m_|mat_|tex_|sfx_|f\d|a\d|c\d)') { [void]$keys.Add($k) }
        }
    }
    return @($keys)
}

if (-not (Test-Path -LiteralPath (Join-Path $AssessmentRoot 'assessment.json'))) { throw 'Run Invoke-ERRWeaponAssessment.ps1 first.' }
$assessment=Get-Content -LiteralPath (Join-Path $AssessmentRoot 'assessment.json') -Raw | ConvertFrom-Json
if ($null -eq $assessment.SelectedHardCase) { throw 'Assessment did not identify a hard-case wp_* token.' }
$token=[string]$assessment.SelectedHardCase.WeaponToken

$resolutionRoot=Join-Path $AssessmentRoot 'hard-case-resolution'
if (Test-Path -LiteralPath $resolutionRoot) { Remove-Item -LiteralPath $resolutionRoot -Recurse -Force }
Ensure-Directory $resolutionRoot
$safeRoot=Join-Path $resolutionRoot 'safe-overlay'
$conflictSourceRoot=Join-Path $resolutionRoot 'conflict-quarantine\ERR-source'
$conflictTargetRoot=Join-Path $resolutionRoot 'conflict-quarantine\NR-target'
$identicalRoot=Join-Path $resolutionRoot 'identical-reused-from-NR'
Ensure-Directory $safeRoot
Ensure-Directory $conflictSourceRoot
Ensure-Directory $conflictTargetRoot
Ensure-Directory $identicalRoot

$sourceFiles=@(Get-ChildItem -LiteralPath $SourceRoot -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
    $_.FullName -notmatch '(?i)\\\.git\\|\\__pycache__\\'
})
$targetFiles=@(Get-ChildItem -LiteralPath $TargetRoot -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
    $_.FullName -notmatch '(?i)\\Archive\\|\\Testing\\|\\\.git\\|\\tools\\ERRWeaponPort\\'
})

$sourceByRel=@{}
$sourceByName=@{}
$sourceByStem=@{}
foreach($f in $sourceFiles) {
    $rel=Get-Rel $SourceRoot $f.FullName
    $sourceByRel[$rel.ToLowerInvariant()]=$f
    $name=$f.Name.ToLowerInvariant()
    if (-not $sourceByName.ContainsKey($name)) { $sourceByName[$name]=New-Object System.Collections.Generic.List[object] }
    $sourceByName[$name].Add($f)
    $stem=[System.IO.Path]::GetFileNameWithoutExtension($name)
    if ($stem.EndsWith('.dcx')) { $stem=[System.IO.Path]::GetFileNameWithoutExtension($stem) }
    if (-not $sourceByStem.ContainsKey($stem)) { $sourceByStem[$stem]=New-Object System.Collections.Generic.List[object] }
    $sourceByStem[$stem].Add($f)
}
$targetByRel=@{}
foreach($f in $targetFiles) { $targetByRel[(Get-Rel $TargetRoot $f.FullName).ToLowerInvariant()]=$f }

$queue=New-Object System.Collections.Generic.Queue[object]
$selected=New-Object System.Collections.Generic.Dictionary[string,object] ([System.StringComparer]::OrdinalIgnoreCase)
$edges=New-Object System.Collections.Generic.List[object]

foreach($f in $sourceFiles | Where-Object { $_.FullName -match [regex]::Escape($token) }) {
    $rel=Get-Rel $SourceRoot $f.FullName
    if (-not $selected.ContainsKey($rel)) {
        $node=[pscustomobject]@{File=$f;RelativePath=$rel;Depth=0;Reason='weapon-token';From=''}
        $selected[$rel]=$node
        $queue.Enqueue($node)
    }
}

while($queue.Count -gt 0) {
    $node=$queue.Dequeue()
    if ($node.Depth -ge $MaxReferenceDepth) { continue }
    $category=Get-Category $node.File.Name
    if ($category -notin @('Model','MaterialTexture','AnimationBehavior','SfxVfx','Other')) { continue }
    $strings=@(Get-PrintableStrings $node.File.FullName $MaxBinaryScanBytes)
    $keys=@(Get-ReferenceKeys $strings)
    foreach($key in $keys) {
        $matches=New-Object System.Collections.Generic.List[object]
        $lower=$key.ToLowerInvariant()
        if ($sourceByName.ContainsKey($lower)) {
            foreach($m in $sourceByName[$lower]) { $matches.Add($m) }
        }
        if ($sourceByStem.ContainsKey($lower)) {
            foreach($m in $sourceByStem[$lower]) { $matches.Add($m) }
        }
        if ($lower -match '^[a-z0-9_]{4,}$') {
            foreach($stemKey in $sourceByStem.Keys | Where-Object { $_ -eq $lower -or $_ -like ($lower + '.*') }) {
                foreach($m in $sourceByStem[$stemKey]) { $matches.Add($m) }
            }
        }
        foreach($m in $matches | Select-Object -Unique) {
            $rel=Get-Rel $SourceRoot $m.FullName
            $edges.Add([pscustomobject]@{From=$node.RelativePath;ReferenceKey=$key;To=$rel;Depth=$node.Depth+1})
            if (-not $selected.ContainsKey($rel)) {
                $child=[pscustomobject]@{File=$m;RelativePath=$rel;Depth=$node.Depth+1;Reason='binary-reference';From=$node.RelativePath}
                $selected[$rel]=$child
                $queue.Enqueue($child)
            }
        }
    }
}

$hashCache=@{}
$manifest=New-Object System.Collections.Generic.List[object]
foreach($node in $selected.Values | Sort-Object RelativePath) {
    $src=$node.File
    $rel=$node.RelativePath
    $relKey=$rel.ToLowerInvariant()
    $srcHash=Get-Hash $src.FullName $hashCache
    $status='missing-in-NR-safe-overlay'
    $targetHash=''
    if ($targetByRel.ContainsKey($relKey)) {
        $target=$targetByRel[$relKey]
        $targetHash=Get-Hash $target.FullName $hashCache
        if ($targetHash -eq $srcHash) {
            $status='identical-reuse-NR'
            $marker=Join-Path $identicalRoot ($rel.Replace('/','\') + '.txt')
            Ensure-Directory ([System.IO.Path]::GetDirectoryName($marker))
            Set-Content -LiteralPath $marker -Value "Identical to ERR source; use existing NR file.`r`nSHA256=$srcHash" -Encoding UTF8
        } else {
            $status='conflict-quarantined'
            $dstS=Join-Path $conflictSourceRoot $rel.Replace('/','\')
            $dstT=Join-Path $conflictTargetRoot $rel.Replace('/','\')
            Ensure-Directory ([System.IO.Path]::GetDirectoryName($dstS))
            Ensure-Directory ([System.IO.Path]::GetDirectoryName($dstT))
            Copy-Item -LiteralPath $src.FullName -Destination $dstS -Force
            Copy-Item -LiteralPath $target.FullName -Destination $dstT -Force
        }
    } else {
        $dst=Join-Path $safeRoot $rel.Replace('/','\')
        Ensure-Directory ([System.IO.Path]::GetDirectoryName($dst))
        Copy-Item -LiteralPath $src.FullName -Destination $dst -Force
    }
    $manifest.Add([pscustomobject]@{
        WeaponToken=$token;RelativePath=$rel;Category=Get-Category $rel;Depth=$node.Depth;Reason=$node.Reason;ReferencedFrom=$node.From;
        SourceLength=[int64]$src.Length;SourceHash=$srcHash;Status=$status;TargetHash=$targetHash
    })
}

$manifest | Export-Csv -LiteralPath (Join-Path $resolutionRoot 'resolved-asset-closure.csv') -NoTypeInformation -Encoding UTF8
$edges | Sort-Object From,To | Export-Csv -LiteralPath (Join-Path $resolutionRoot 'binary-reference-graph.csv') -NoTypeInformation -Encoding UTF8

$counts=[ordered]@{}
foreach($g in $manifest | Group-Object Status) { $counts[$g.Name]=$g.Count }
$categories=[ordered]@{}
foreach($g in $manifest | Group-Object Category) { $categories[$g.Name]=$g.Count }
$hasModel=@($manifest | Where-Object Category -eq 'Model').Count -gt 0
$hasMaterial=@($manifest | Where-Object Category -eq 'MaterialTexture').Count -gt 0
$hasBehavior=@($manifest | Where-Object Category -eq 'AnimationBehavior').Count -gt 0
$hasSfx=@($manifest | Where-Object Category -eq 'SfxVfx').Count -gt 0
$hasAudio=@($manifest | Where-Object Category -eq 'Audio').Count -gt 0
$conflictCount=@($manifest | Where-Object Status -eq 'conflict-quarantined').Count
$safeCount=@($manifest | Where-Object Status -eq 'missing-in-NR-safe-overlay').Count
$identicalCount=@($manifest | Where-Object Status -eq 'identical-reuse-NR').Count

$paramHitsPath=Join-Path $AssessmentRoot 'hard-case-stage\param-reference-hits.csv'
$paramHitCount=0
if (Test-Path -LiteralPath $paramHitsPath) { $paramHitCount=@(Import-Csv -LiteralPath $paramHitsPath).Count }

$gates=New-Object System.Collections.Generic.List[object]
$gates.Add([pscustomobject]@{Gate='model-present';Passed=$hasModel;Detail='至少存在一个模型／部件资源'})
$gates.Add([pscustomobject]@{Gate='material-or-texture-present';Passed=$hasMaterial;Detail='至少存在一个显式材质／贴图资源；若为内嵌 TPF，也需在实机验证确认'})
$gates.Add([pscustomobject]@{Gate='no-unresolved-path-conflicts';Passed=($conflictCount -eq 0);Detail="冲突数量=$conflictCount；冲突必须逐个合并，禁止覆盖"})
$gates.Add([pscustomobject]@{Gate='param-reference-visible';Passed=($paramHitCount -gt 0);Detail="参数导出命中=$paramHitCount；仍需完成行级引用闭包"})
$gates.Add([pscustomobject]@{Gate='behavior-dependency-recorded';Passed=$true;Detail="AnimationBehavior=$hasBehavior; SfxVfx=$hasSfx; Audio=$hasAudio"})
$gates | Export-Csv -LiteralPath (Join-Path $resolutionRoot 'validation-gates.csv') -NoTypeInformation -Encoding UTF8

$result=[ordered]@{
    SchemaVersion=1
    GeneratedAt=(Get-Date).ToString('o')
    WeaponToken=$token
    ReferenceDepth=$MaxReferenceDepth
    ResolvedFiles=$manifest.Count
    BinaryReferenceEdges=$edges.Count
    SafeOverlayFiles=$safeCount
    IdenticalReusedFiles=$identicalCount
    QuarantinedConflicts=$conflictCount
    Categories=$categories
    ParamReferenceHits=$paramHitCount
    Gates=$gates
}
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $resolutionRoot 'resolution.json') -Encoding UTF8

$md=New-Object System.Collections.Generic.List[string]
$md.Add("# 最高难度候选资源闭包：$token")
$md.Add('')
$md.Add("- 闭包文件：$($manifest.Count)")
$md.Add("- 二进制引用边：$($edges.Count)")
$md.Add("- 可安全叠加的新路径：$safeCount")
$md.Add("- NR 已有且内容相同：$identicalCount")
$md.Add("- 同路径不同内容，已隔离：$conflictCount")
$md.Add("- 参数导出引用命中：$paramHitCount")
$md.Add('')
$md.Add('## 本轮实际解决')
$md.Add('')
$md.Add('1. 从模型／材质等二进制中抽取可见外部资源名，递归补齐贴图、材质及相邻资源，减少“模型存在但全黑／透明／丢材质”。')
$md.Add('2. 新路径进入 `safe-overlay`；NR 已有同内容资源直接复用；同名不同内容全部进入双份隔离目录，绝不覆盖。')
$md.Add('3. 生成可追踪的二进制引用图和 SHA-256 清单，后续每次补依赖都能判断是否闭合。')
$md.Add('')
$md.Add('## 仍然不能跳过的门禁')
$md.Add('')
foreach($g in $gates) { $md.Add("- [$([string]$(if($g.Passed){'x'}else{' '}))] $($g.Gate)：$($g.Detail)") }
$md.Add('')
$md.Add('`safe-overlay` 仍不是可发布包。还需检查参数闭包与合并冲突，并验证运行效果。')
$md | Set-Content -LiteralPath (Join-Path $resolutionRoot 'RESOLUTION.md') -Encoding UTF8

$validator=@'
param([string]$ResolutionRoot = $PSScriptRoot)
$ErrorActionPreference='Stop'
$manifest=Import-Csv -LiteralPath (Join-Path $ResolutionRoot 'resolved-asset-closure.csv')
$bad=0
foreach($r in $manifest) {
  if ($r.Status -eq 'missing-in-NR-safe-overlay') {
    $p=Join-Path $ResolutionRoot ('safe-overlay\' + $r.RelativePath.Replace('/','\'))
    if (-not (Test-Path -LiteralPath $p)) { Write-Error "Missing staged file: $p"; $bad++ }
    elseif ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() -ne $r.SourceHash) { Write-Error "Hash mismatch: $p"; $bad++ }
  }
}
$conflicts=@($manifest | Where-Object Status -eq 'conflict-quarantined')
if($conflicts.Count -gt 0){ Write-Warning "$($conflicts.Count) path conflicts remain quarantined; do not apply automatically." }
if($bad -gt 0){ exit 2 }
Write-Output "ASSET_CLOSURE_VALID|Files=$($manifest.Count)|Conflicts=$($conflicts.Count)"
'@
$validator | Set-Content -LiteralPath (Join-Path $resolutionRoot 'Validate-AssetClosure.ps1') -Encoding UTF8

Write-Output ("HARD_CASE_RESOLVED|Token={0}|Files={1}|Edges={2}|Safe={3}|Identical={4}|Conflicts={5}|ParamHits={6}" -f $token,$manifest.Count,$edges.Count,$safeCount,$identicalCount,$conflictCount,$paramHitCount)
