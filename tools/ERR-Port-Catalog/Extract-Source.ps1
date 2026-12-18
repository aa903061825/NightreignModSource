[CmdletBinding()]
param([switch]$Force)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$config = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'sources.json') | ConvertFrom-Json
$modRoot = Split-Path -Parent $config.regulation
$seamlessRoot = Join-Path (Split-Path -Parent $modRoot) 'mod-seamless'
foreach ($relative in @('regulation.bin','msg/zhocn/item_dlc02.msgbnd.dcx','msg/engus/item_dlc02.msgbnd.dcx')) {
    if (Test-Path -LiteralPath (Join-Path $seamlessRoot $relative)) { throw "Source overlay routing changed: mod-seamless/$relative. Resolve the effective source before refreshing." }
}
$outputRoot = Join-Path $projectRoot 'Catalogs/ERR'
[IO.Directory]::CreateDirectory($outputRoot) | Out-Null
$sourcePaths = @($config.regulation, $config.zhText, $config.enText, $config.version)
$identity = @($sourcePaths | ForEach-Object {
    $file = Get-Item -LiteralPath $_
    [ordered]@{ path=$file.FullName; bytes=$file.Length; modifiedUtc=$file.LastWriteTimeUtc.ToString('o'); sha256=(Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant() }
})
$identityKey = ($identity | ForEach-Object { $_.sha256 }) -join ':'
$identityKey += ':' + (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'sources.json')).Hash
$identityKey += ':' + (Get-FileHash -LiteralPath $PSCommandPath).Hash
foreach ($spec in $config.tables) {
    $definitionPath = Join-Path $projectRoot ($config.definitionsDirectory + '/' + $spec.definition)
    $identityKey += ':' + (Get-FileHash -LiteralPath $definitionPath).Hash
}
$identityKey += ':' + (Get-FileHash -LiteralPath (Join-Path $projectRoot ($config.libraryDirectory + '/SoulsFormats.dll'))).Hash
$output = Join-Path $outputRoot 'source-content.json'
if ((Test-Path -LiteralPath $output) -and -not $Force) {
    $prior = Get-Content -Raw -LiteralPath $output | ConvertFrom-Json
    if ($prior.identityKey -eq $identityKey) { Write-Output 'ERR source unchanged; using verified extraction.'; exit 0 }
}
# Existing SoulsFormats reader only; no game files or source exports are written.
$libraryRoot = Join-Path $projectRoot $config.libraryDirectory
[Runtime.InteropServices.NativeLibrary]::Load((Join-Path $projectRoot 'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll')) | Out-Null
Get-ChildItem -LiteralPath $libraryRoot -Filter '*.dll' -File | ForEach-Object {
    try { [Reflection.Assembly]::LoadFrom($_.FullName) | Out-Null } catch [BadImageFormatException] { }
}
$regulation = [SoulsFormats.Cryptography.RegulationDecryptor]::DecryptBndWithKey(
    $config.regulation, [SoulsFormats.Cryptography.RegulationDecryptor+RegulationKey]::EldenRing)
$tables = [ordered]@{}
foreach ($spec in $config.tables) {
    $member = @($regulation.Files | Where-Object { [IO.Path]::GetFileName($_.Name.Replace('\','/')) -eq ($spec.name + '.param') })
    if ($member.Count -ne 1) { throw "Expected one member: $($spec.name)" }
    $param = [SoulsFormats.PARAM]::Read([byte[]]$member[0].Bytes)
    $defPath = Join-Path $projectRoot ($config.definitionsDirectory + '/' + $spec.definition)
    $definition = [SoulsFormats.PARAMDEF]::XmlDeserialize($defPath, $true, $false)
    if ($definition.VersionAware) { $param.ApplyRegulationVersionedParamdef($definition, [ulong]::Parse($regulation.Version)) }
    else { $param.ApplyParamdef($definition) }
    $occurrences = @{}
    $tables[$spec.name] = @($param.Rows | ForEach-Object {
        $row = $_; $key = [string]$row.ID
        if (-not $occurrences.ContainsKey($key)) { $occurrences[$key] = 0 }
        $cells = [ordered]@{}
        foreach ($cell in $row.Cells) {
            if (($spec.fields -contains $cell.Def.InternalName) -or ($cell.Def.InternalName -match '^(refId[0-9_].*|refCategory[0-9]+|wepmotionCategory|behaviorId|modelId|sortId|iconIdM|iconIdF)$')) { $cells[$cell.Def.InternalName] = $cell.Value }
        }
        [ordered]@{ id=$row.ID; occurrence=$occurrences[$key]; name=$row.Name; cells=$cells }
        $occurrences[$key]++
    })
    Write-Output "$($spec.name): $($tables[$spec.name].Count) rows"
}
$texts = [ordered]@{}
foreach ($language in @('zh','en')) {
    $path = if ($language -eq 'zh') { $config.zhText } else { $config.enText }
    $binder = [SoulsFormats.BND4]::Read([string]$path)
    $members = [ordered]@{}
    foreach ($file in $binder.Files) {
        $name = [IO.Path]::GetFileNameWithoutExtension($file.Name.Replace('\','/'))
        if ($name -notmatch '(Weapon|Goods|Arts|Accessory|Protector)(Name|Info|Caption|Effect)') { continue }
        $fmg = [SoulsFormats.FMG]::Read([byte[]]$file.Bytes)
        $members[$name] = [ordered]@{ binderMemberId=$file.ID; binderMemberName=$file.Name; entries=@($fmg.Entries | ForEach-Object { [ordered]@{id=$_.ID; text=$_.Text} }) }
    }
    $texts[$language] = $members
    Write-Output "$language text: $($members.Count) FMG members"
}
$sourceVersion = Get-Content -Raw -LiteralPath $config.version | ConvertFrom-Json
$data = [ordered]@{
    schemaVersion=1; extractedAt=[DateTimeOffset]::Now.ToString('o'); identityKey=$identityKey
    sourceVersion=$sourceVersion; regulationVersion=$regulation.Version; sourceFiles=$identity
    scope='Live ERR regulation and bilingual item text; not an inventory of map, enemy, animation, DLL or resource internals.'
    tables=$tables; texts=$texts
}
foreach ($item in $identity) {
    $now = Get-Item -LiteralPath $item.path
    if ($now.Length -ne $item.bytes -or $now.LastWriteTimeUtc.ToString('o') -ne $item.modifiedUtc) {
        throw "Source changed during extraction; previous catalog retained: $($item.path)"
    }
}
$temp = $output + '.tmp'
[IO.File]::WriteAllText($temp, ($data | ConvertTo-Json -Depth 32 -Compress), [Text.UTF8Encoding]::new($false))
[IO.File]::Move($temp, $output, $true)
Write-Output "Source catalog extracted: $output"
