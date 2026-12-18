[CmdletBinding()]
param(
    [ValidateSet('All','Tests','Preview','Dll','Shots')][string]$Target = 'All',
    [string]$OutputDirectory,
    [switch]$LanReviewShots
)
# 伤害统计重做：NightreignDamageMeter.dll（游戏）、DamageMeterPreview.exe（双击预览）、单元测试。
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-StrictMode -Version Latest
$root = $PSScriptRoot
$thirdParty = (Resolve-Path (Join-Path $root '../common')).Path
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'build' }
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path $out) { throw 'Use a new build directory' }
if (!$env:ELDENNR_UI_LANGUAGE) { $env:ELDENNR_UI_LANGUAGE = 'zh' }
$imgui = Join-Path $thirdParty 'imgui'
$minhook = Join-Path $thirdParty 'minhook'
$src = Join-Path $root 'source'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsRoot)) { throw 'Visual Studio x64 C++ build tools were not found.' }
$msvc = Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC\Tools\MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkVersion = Get-ChildItem -LiteralPath (Join-Path $sdk 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl = Join-Path $msvc 'bin\Hostx64\x64\cl.exe'
$link = Join-Path $msvc 'bin\Hostx64\x64\link.exe'
[IO.Directory]::CreateDirectory($out) | Out-Null
$obj = Join-Path $out 'obj'
[IO.Directory]::CreateDirectory($obj) | Out-Null
$log = Join-Path $out 'build.log'
[IO.File]::WriteAllText($log, '', [Text.UTF8Encoding]::new($false))
function Run([string]$Program, [string[]]$Arguments, [string]$Stage) {
    $lines = @(& $Program @Arguments 2>&1)
    $code = $LASTEXITCODE
    $lines | Add-Content -LiteralPath $log -Encoding UTF8
    $lines | Where-Object { "$_" -match 'error|warning' } | ForEach-Object { Write-Host $_ }
    if ($code -ne 0) { throw "$Stage failed ($code). See $log" }
}
$env:INCLUDE = @((Join-Path $msvc 'include'), (Join-Path $sdk "Include\$sdkVersion\ucrt"), (Join-Path $sdk "Include\$sdkVersion\shared"),
    (Join-Path $sdk "Include\$sdkVersion\um"), (Join-Path $sdk "Include\$sdkVersion\winrt"), $src, $thirdParty, (Join-Path $thirdParty 'NativeI18n'), (Join-Path $thirdParty 'CombatTelemetry'), $imgui, (Join-Path $imgui 'backends'),
    (Join-Path $minhook 'include'), (Join-Path $minhook 'src')) -join ';'
$env:LIB = @((Join-Path $msvc 'lib\x64'), (Join-Path $sdk "Lib\$sdkVersion\ucrt\x64"), (Join-Path $sdk "Lib\$sdkVersion\um\x64")) -join ';'
$cppFlags = @('/nologo','/c','/std:c++20','/permissive-','/EHsc','/MT','/GS','/utf-8','/O2','/DNDEBUG','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX')
$compiled = @{}
function Compile([string]$Source, [bool]$Owned) {
    $name = [IO.Path]::GetFileNameWithoutExtension($Source)
    $o = Join-Path $obj ($name + '.obj')
    if ($compiled.ContainsKey($o)) { return $o }
    $warn = if ($Owned) { @('/W4','/WX') } else { @('/W3') }
    $flags = if ([IO.Path]::GetExtension($Source) -eq '.c') { @('/nologo','/c','/TC','/MT','/GS','/utf-8','/O2','/DNDEBUG','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX') } else { $cppFlags }
    Run $cl ($flags + $warn + @("/Fo$o", $Source)) ("Compile " + [IO.Path]::GetFileName($Source))
    $compiled[$o] = $true
    return $o
}
function RunTest([string]$Name, [string[]]$Objects, [string[]]$Libraries) {
    $exe = Join-Path $out ($Name + '.exe')
    Run $link (@('/nologo','/SUBSYSTEM:CONSOLE',"/OUT:$exe") + $Objects + $Libraries) ("Link " + $Name)
    $encoding = [Console]::OutputEncoding
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    try { $lines = @(& $exe); $code = $LASTEXITCODE } finally { [Console]::OutputEncoding = $encoding }
    $lines | Set-Content -LiteralPath (Join-Path $out ($Name + '.txt')) -Encoding UTF8
    $lines | Where-Object { "$_" -match '^(FAIL|RESULT)' } | Write-Output
    if ($code -ne 0) { throw "$Name failed ($code)." }
}
$results = [ordered]@{}
$assetDest = Join-Path $out 'assets'
$texture = Join-Path $assetDest 'ui/dm_ui.png'
[IO.Directory]::CreateDirectory((Split-Path $texture)) | Out-Null
if (Test-Path (Join-Path $root 'assets/ui/dm_ui.png')) {
    Copy-Item -LiteralPath (Join-Path $root 'assets/ui/dm_ui.png') -Destination $texture
} else {
    & py -3 (Join-Path $root 'make_atlas.py') $texture
    if ($LASTEXITCODE) { throw 'Could not create fallback texture' }
}
Copy-Item -LiteralPath (Join-Path $root 'assets/fonts') -Destination $assetDest -Recurse

if ($Target -in 'All','Tests') {
    # 只在离线测试中编译同级 Abyss 的 RateRun 原函数，直接比同一组输入。DLL 不链接 Abyss。
    $reference = [IO.File]::ReadAllText((Join-Path $root '..\Abyss\src\relic_settle.inc'))
    $rate = [regex]::Match($reference,'(?ms)^void RelicUI::RateRun\(\) \{.*?^\}')
    if (!$rate.Success) { throw 'Missing Abyss RateRun test reference' }
    [IO.File]::WriteAllText((Join-Path $obj 'AbyssRateRun.inc'),$rate.Value,[Text.UTF8Encoding]::new($false))
    $originalInclude = $env:INCLUDE
    $env:INCLUDE += ";$obj"
    try { RunTest 'LineupTests' @(Compile (Join-Path $root 'tests\LineupTests.cpp') $true) @() }
    finally { $env:INCLUDE = $originalInclude }
    $results.lineupTests = $true
    RunTest 'KudosTests' @(Compile (Join-Path $root 'tests\KudosTests.cpp') $true) @()
    $results.kudosTests = $true
    RunTest 'CoreTests' @(Compile (Join-Path $root 'tests\CoreTests.cpp') $true) @()
    $results.coreTests = $true
    RunTest 'RuntimeTests' @(Compile (Join-Path $root 'tests\RuntimeTests.cpp') $true) @()
    RunTest 'RosterTests' @(Compile (Join-Path $root 'tests\RosterTests.cpp') $true) @()
    $results.runtimeTests = $true
    $results.rosterTests = $true
    RunTest 'LanLinkTests' @(Compile (Join-Path $root 'tests\LanLinkTests.cpp') $true) @()
    $results.lanLinkTests = $true
    RunTest 'PauseTests' @(Compile (Join-Path $root 'tests\PauseTests.cpp') $true) @('user32.lib')
    $results.pauseTests = $true
    RunTest 'PadConfigTests' @(Compile (Join-Path $root 'tests\PadConfigTests.cpp') $true) @()
    $results.padConfigTests = $true
    RunTest 'NightlordEntryTests' @(Compile (Join-Path $root 'tests\NightlordEntryTests.cpp') $true) @()
    $results.nightlordEntryTests = $true
    RunTest 'NightlordTraceTests' @(Compile (Join-Path $root 'tests\NightlordTraceTests.cpp') $true) @()
    $results.nightlordTraceTests = $true
    RunTest 'BossHpTraceTests' @(Compile (Join-Path $root 'tests\BossHpTraceTests.cpp') $true) @()
    $results.bossHpTraceTests = $true
    RunTest 'BossBodyTraceTests' @(Compile (Join-Path $root 'tests\BossBodyTraceTests.cpp') $true) @()
    $results.bossBodyTraceTests = $true
    RunTest 'RestageTests' @(Compile (Join-Path $root 'tests\RestageTests.cpp') $true) @()
    $results.restageTests = $true
    RunTest 'SkillTests' @(Compile (Join-Path $root 'tests\SkillTests.cpp') $true) @()
    $results.skillTests = $true
    RunTest 'HotkeysTests' @(Compile (Join-Path $root 'tests\HotkeysTests.cpp') $true) @()
    $results.hotkeysTests = $true
}
# DX12 后端用本模块的副本（source\imgui_patched）：字形图集更新录进覆盖层自己的命令列表，不再在 Present 线程上等 GPU
$imguiCore = @(@('imgui.cpp','imgui_draw.cpp','imgui_tables.cpp','imgui_widgets.cpp') | ForEach-Object { Join-Path $imgui $_ }) + @(Join-Path $src 'imgui_patched\imgui_impl_dx12.cpp')
$uiLibs = @('d3d12.lib','dxgi.lib','windowscodecs.lib','ole32.lib','user32.lib','shell32.lib','gdi32.lib')
if ($Target -in 'All','Preview','Shots') {
    $common = @(Compile (Join-Path $src 'DmUi.cpp') $true) + @($imguiCore | ForEach-Object { Compile $_ $false })
    $pre = Compile (Join-Path $root 'preview\DmPreview.cpp') $true
    $exe = Join-Path $out 'DamageMeterPreview.exe'
    Run $link (@('/nologo','/SUBSYSTEM:WINDOWS',"/OUT:$exe",$pre) + $common + $uiLibs) 'Link preview'
    # 双击预览目录：exe + 界面图集 + 字体 + BAT
    $app = Join-Path $out 'preview'
    Copy-Item -LiteralPath $exe -Destination ([IO.Directory]::CreateDirectory($app).FullName) -Force
    foreach ($sub in 'ui','fonts') {
        [IO.Directory]::CreateDirectory((Join-Path $app "assets\$sub")) | Out-Null
        Copy-Item -Path (Join-Path $assetDest "$sub\*") -Destination (Join-Path $app "assets\$sub") -Force
    }
    $bat = "@echo off`r`nstart `"`" `"%~dp0DamageMeterPreview.exe`"`r`n"
    [IO.File]::WriteAllText((Join-Path $app '双击打开伤害统计预览.bat'), $bat, [Text.Encoding]::ASCII)
    $results.previewApp = $app
}
if ($Target -in 'All','Dll','Tests') {
    $nativeObjects = @()
    foreach ($name in @('DmGame.cpp','DmNetwork.cpp','DmStorage.cpp','DmRuntime.cpp','DmOverlay.cpp','DmDll.cpp')) {
        $nativeObjects += Compile (Join-Path $src $name) $true
    }
    $nativeObjects += Compile (Join-Path $src 'DmUi.cpp') $true
    foreach ($file in $imguiCore) { $nativeObjects += Compile $file $false }
    foreach ($name in @('buffer.c','hook.c','trampoline.c','hde\hde64.c')) {
        $nativeObjects += Compile (Join-Path $thirdParty "minhook\src\$name") $false
    }
    $dll = Join-Path $out 'NightreignDamageMeter.dll'
    Run $link (@('/nologo','/DLL','/SUBSYSTEM:WINDOWS','/DYNAMICBASE','/NXCOMPAT','/OPT:REF','/OPT:ICF',"/OUT:$dll",("/IMPLIB:" + (Join-Path $out 'NightreignDamageMeter.lib'))) + $nativeObjects + $uiLibs + @('bcrypt.lib','dinput8.lib','dxguid.lib')) 'Link NightreignDamageMeter.dll' | Out-Null
    $results.dll = @{ path=$dll; bytes=(Get-Item -LiteralPath $dll).Length; sha256=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant() }
}
if ($Target -in 'All','Tests') {
    $settleUi = @(Compile (Join-Path $src 'DmUi.cpp') $true) + @($imguiCore | ForEach-Object { Compile $_ $false })
    RunTest 'SettleTests' (@(Compile (Join-Path $root 'tests\SettleTests.cpp') $true) + $settleUi) $uiLibs
    $results.settleTests = $true
    $hostObject = Compile (Join-Path $root 'tests\DllHost.cpp') $true
    $hostExe = Join-Path $out 'DllHost.exe'
    Run $link (@('/nologo','/SUBSYSTEM:CONSOLE',"/OUT:$hostExe",$hostObject) + $uiLibs) 'Link DllHost'
    $hostEvidence = [IO.Directory]::CreateDirectory((Join-Path $out 'offline')).FullName
    $hostOutput = @(& $hostExe $dll $hostEvidence)
    $hostCode = $LASTEXITCODE
    $hostOutput | Set-Content -LiteralPath (Join-Path $out 'DllHost.txt') -Encoding UTF8
    $hostOutput | Where-Object { "$_" -match '^(FAIL|RESULT|ACTUAL_DLL)' } | Write-Output
    if ($hostCode -ne 0) { throw "Actual DLL selftest failed ($hostCode)." }
    $results.actualDllSelfTest = $true
}
if ($Target -in 'Shots') {
    if ([string]::IsNullOrWhiteSpace($env:DM_REVIEW)) { throw 'Set DM_REVIEW to the screenshot directory.' }
    $shots = [IO.Directory]::CreateDirectory($env:DM_REVIEW).FullName
    $shotArgs = @('--shot', "`"$shots`"", '--assets', "`"$assetDest`"")
    if ($LanReviewShots) { $shotArgs += '--lan-review' }
    $p = Start-Process -FilePath $exe -ArgumentList $shotArgs -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode -ne 0) { throw "Shots failed ($($p.ExitCode))." }
    $results.shots = @(Get-ChildItem -LiteralPath $shots -Filter '*.png' | ForEach-Object Name)
}
$results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'build-result.json') -Encoding UTF8
$results | ConvertTo-Json -Depth 4 | Write-Output
