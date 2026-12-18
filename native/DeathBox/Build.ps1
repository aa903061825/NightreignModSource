[CmdletBinding()]
param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'build'),
    [string]$GameExecutable,
    [string]$LobbyUrl
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-StrictMode -Version Latest
$root = $PSScriptRoot
$out = [IO.Path]::GetFullPath($OutputDirectory)
$src = Join-Path $root 'source'
$minhook = Join-Path $root '../common/minhook'
[IO.Directory]::CreateDirectory($out) | Out-Null
$obj = Join-Path $out 'obj'
[IO.Directory]::CreateDirectory($obj) | Out-Null
$log = Join-Path $out 'build.log'
[IO.File]::WriteAllText($log, '', [Text.UTF8Encoding]::new($false))

if ($GameExecutable) {
    # 契约头必须来自当前实装的 nightreign.exe：DLL 对不上字节就不挂钩子。
    $generated = & py -3 -I (Join-Path $root 'tools\gen-contract.py') $GameExecutable (Join-Path $out 'DbContract.generated.h')
    if ($LASTEXITCODE -ne 0) { throw "gen-contract.py failed ($LASTEXITCODE)." }
    $generated | Add-Content -LiteralPath $log -Encoding UTF8
    Write-Host $generated
    $pin = Get-Content (Join-Path $src 'DbContract.generated.h') -Raw
    $fresh = Get-Content (Join-Path $out 'DbContract.generated.h') -Raw
    if (($pin.Replace("`r", '')) -cne ($fresh.Replace("`r", ''))) { throw 'Game ABI differs from the shipped header' }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsRoot)) { throw 'Visual Studio x64 C++ build tools were not found.' }
$msvc = Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC\Tools\MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkVersion = Get-ChildItem -LiteralPath (Join-Path $sdk 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl = Join-Path $msvc 'bin\Hostx64\x64\cl.exe'
$link = Join-Path $msvc 'bin\Hostx64\x64\link.exe'
$env:INCLUDE = @((Join-Path $msvc 'include'), (Join-Path $sdk "Include\$sdkVersion\ucrt"), (Join-Path $sdk "Include\$sdkVersion\shared"),
    (Join-Path $sdk "Include\$sdkVersion\um"), (Join-Path $sdk "Include\$sdkVersion\winrt"), $src,
    (Join-Path $minhook 'include'), (Join-Path $minhook 'src')) -join ';'
$env:LIB = @((Join-Path $msvc 'lib\x64'), (Join-Path $sdk "Lib\$sdkVersion\ucrt\x64"), (Join-Path $sdk "Lib\$sdkVersion\um\x64")) -join ';'

function Run([string]$Program, [string[]]$Arguments, [string]$Stage) {
    $lines = @(& $Program @Arguments 2>&1)
    $code = $LASTEXITCODE
    $lines | Add-Content -LiteralPath $log -Encoding UTF8
    $lines | Where-Object { "$_" -match 'error|warning' } | ForEach-Object { Write-Host $_ }
    if ($code -ne 0) { throw "$Stage failed ($code). See $log" }
}
$cppFlags = @('/nologo','/c','/std:c++20','/permissive-','/EHa','/MT','/GS','/utf-8','/O2','/DNDEBUG','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX')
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

$results = [ordered]@{}
$objects = @()
foreach ($name in @('DbStore.cpp','DbNet.cpp','DbGame.cpp','DbDll.cpp')) { $objects += Compile (Join-Path $src $name) $true }
foreach ($name in @('buffer.c','hook.c','trampoline.c','hde\hde64.c')) { $objects += Compile (Join-Path $minhook "src\$name") $false }
$dll = Join-Path $out 'NightreignDeathBox.dll'
Run $link (@('/nologo','/DLL','/SUBSYSTEM:WINDOWS','/DYNAMICBASE','/NXCOMPAT','/OPT:REF','/OPT:ICF',"/OUT:$dll",("/IMPLIB:" + (Join-Path $out 'NightreignDeathBox.lib'))) + $objects + @('user32.lib','kernel32.lib','winhttp.lib','bcrypt.lib')) 'Link NightreignDeathBox.dll' | Out-Null
$results.dll = @{ path = $dll; bytes = (Get-Item -LiteralPath $dll).Length; sha256 = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant() }

& {
    $hostObject = Compile (Join-Path $root 'tests\DllHost.cpp') $true
    $hostExe = Join-Path $out 'DllHost.exe'
    Run $link (@('/nologo','/SUBSYSTEM:CONSOLE',"/OUT:$hostExe",$hostObject) + @('user32.lib','kernel32.lib')) 'Link DllHost'
    $evidence = [IO.Directory]::CreateDirectory((Join-Path $out 'offline')).FullName
    $encoding = [Console]::OutputEncoding
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $hostArguments = @($dll, $evidence) + @(if ($LobbyUrl) { $LobbyUrl })
    try { $hostOutput = @(& $hostExe @hostArguments); $hostCode = $LASTEXITCODE } finally { [Console]::OutputEncoding = $encoding }
    $hostOutput | Set-Content -LiteralPath (Join-Path $out 'DllHost.txt') -Encoding UTF8
    $hostOutput | Where-Object { "$_" -match '^(FAIL|RESULT|ACTUAL_DLL)' } | Write-Output
    if ($hostCode -ne 0) { throw "Actual DLL selftest failed ($hostCode)." }
    $results.actualDllSelfTest = $true
    if ($LobbyUrl) { $results.localServerNetTest = $true }
}
$results | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $out 'build-result.json') -Encoding UTF8
$results | ConvertTo-Json -Depth 4 | Write-Output
