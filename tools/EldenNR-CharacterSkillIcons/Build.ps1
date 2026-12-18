[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$out = [IO.Path]::GetFullPath($OutputDirectory)
$src = Join-Path $PSScriptRoot 'source'
if (Test-Path -LiteralPath (Join-Path $out 'NightreignCharacterSkillIcons.dll')) { throw 'Existing build is immutable; choose a new output directory.' }
[IO.Directory]::CreateDirectory($out) | Out-Null
$vs = (& (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe') -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
$msvc = Get-ChildItem "$vs\VC\tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$ver = Get-ChildItem "$sdk\Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$previousInclude = $env:INCLUDE
$previousLib = $env:LIB
try {
    $env:INCLUDE = @("$msvc\include", "$sdk\Include\$ver\ucrt", "$sdk\Include\$ver\shared", "$sdk\Include\$ver\um", "$sdk\Include\$ver\winrt", $src) -join ';'
    $env:LIB = @("$msvc\lib\x64", "$sdk\Lib\$ver\ucrt\x64", "$sdk\Lib\$ver\um\x64") -join ';'
    $cl = "$msvc\bin\Hostx64\x64\cl.exe"
    $link = "$msvc\bin\Hostx64\x64\link.exe"
    foreach ($mode in @('runtime', 'selftest')) {
        $object = Join-Path $out "$mode.obj"
        $flags = @('/nologo', '/c', '/std:c++20', '/O2', '/W4', '/WX', '/EHsc', '/MT', '/GS', '/guard:cf', '/utf-8', "/Fo$object")
        if ($mode -eq 'selftest') { $flags += '/DNATIVE_SELFTEST' }
        & $cl @flags (Join-Path $src 'CharacterSkillIcons.cpp')
        if ($LASTEXITCODE) { throw "$mode compilation failed" }
        $linkFlags = @('/nologo', '/MACHINE:X64', '/DYNAMICBASE', '/HIGHENTROPYVA', '/NXCOMPAT', '/GUARD:CF', '/INCREMENTAL:NO', '/OPT:REF', '/OPT:ICF')
        if ($mode -eq 'runtime') { $linkFlags += @('/DLL', "/OUT:$out\NightreignCharacterSkillIcons.dll") }
        else { $linkFlags += @('/SUBSYSTEM:CONSOLE', "/OUT:$out\CharacterSkillIcons-SelfTest.exe") }
        & $link @linkFlags $object kernel32.lib bcrypt.lib
        if ($LASTEXITCODE) { throw "$mode link failed" }
    }
    $stdout = & "$out\CharacterSkillIcons-SelfTest.exe"
    if ($LASTEXITCODE -or ($stdout -join "`n") -notmatch 'CHARACTER_SKILL_ICONS_SELFTEST_PASS') { throw "Selftest failed: $stdout" }
    $sources = [ordered]@{}
    foreach ($file in Get-ChildItem -LiteralPath $src -File) { $sources[$file.Name] = (Get-FileHash -LiteralPath $file.FullName).Hash.ToLowerInvariant() }
    $sharedHeader = Join-Path $src '../../deps/native-headers/ThreadEnrollment.h'
    $sources['../../deps/native-headers/ThreadEnrollment.h'] = (Get-FileHash -LiteralPath $sharedHeader).Hash.ToLowerInvariant()
    $report = [ordered]@{
        status = 'COMPILED_AND_NATIVE_FIXTURES_PASS'
        dllSha256 = (Get-FileHash -LiteralPath "$out\NightreignCharacterSkillIcons.dll").Hash.ToLowerInvariant()
        sourceSha256 = $sources
        stdout = $stdout -join "`n"
        gameplay = 'PENDING'
        scope = 'local HUD image references; two exact CALL sites'
        gameExeModified = $false
    }
    [IO.File]::WriteAllText((Join-Path $out 'build-verification.json'), ($report | ConvertTo-Json -Depth 10), [Text.UTF8Encoding]::new($false))
    $stdout
}
finally { $env:INCLUDE = $previousInclude; $env:LIB = $previousLib }
