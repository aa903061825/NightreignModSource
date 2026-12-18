param([Parameter(Mandatory=$true)][string]$ContractDirectory,[Parameter(Mandatory=$true)][string]$OutputDirectory,[string]$SourceDirectory)
$ErrorActionPreference='Stop'
$toolRoot=$PSScriptRoot
$contractRoot=(Resolve-Path -LiteralPath $ContractDirectory).Path
if(-not $SourceDirectory){$SourceDirectory=Join-Path $toolRoot 'source'}
$sourceRoot=(Resolve-Path -LiteralPath $SourceDirectory).Path
$headerText=Get-Content (Join-Path $contractRoot 'AilmentContract.generated.h') -Raw -Encoding UTF8
$policyFlags=@()
if(-not $headerText.Contains('kStatusGateRva') -and -not $headerText.Contains('#define AILMENT_RETAIN_ORIGINAL_GATES')){$policyFlags=@('/DAILMENT_RETAIN_ORIGINAL_GATES=1')}

$buildRoot=[IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null
$minhookRoot=[IO.Path]::GetFullPath((Join-Path $toolRoot '../deps/minhook'))
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsRoot=(& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
$msvcRoot=Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC/tools/MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdkRoot=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion=Get-ChildItem -LiteralPath (Join-Path $sdkRoot 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl=Join-Path $msvcRoot 'bin/Hostx64/x64/cl.exe'
$link=Join-Path $msvcRoot 'bin/Hostx64/x64/link.exe'
$env:INCLUDE=@((Join-Path $msvcRoot 'include'),(Join-Path $sdkRoot "Include/$sdkVersion/ucrt"),(Join-Path $sdkRoot "Include/$sdkVersion/shared"),(Join-Path $sdkRoot "Include/$sdkVersion/um"),$contractRoot,(Join-Path $minhookRoot 'include')) -join ';'
$env:LIB=@((Join-Path $msvcRoot 'lib/x64'),(Join-Path $sdkRoot "Lib/$sdkVersion/ucrt/x64"),(Join-Path $sdkRoot "Lib/$sdkVersion/um/x64")) -join ';'
$objects=@()
foreach($relative in @('buffer.c','hook.c','trampoline.c','hde/hde64.c')){
 $src=Join-Path $minhookRoot "src/$relative"
 $obj=Join-Path $buildRoot (([IO.Path]::GetFileNameWithoutExtension($src))+'.obj')
 & $cl /nologo /c /TC /MT /O2 /W3 "/Fo$obj" $src
 if($LASTEXITCODE){throw "Compile failed: $src"};$objects+=$obj
}
$runtimeObj=Join-Path $buildRoot 'Lifecycle.obj'
& $cl /nologo /c @policyFlags /std:c++20 /EHsc /MT /O2 /W4 /utf-8 "/Fo$runtimeObj" (Join-Path $sourceRoot 'Lifecycle.cpp')
if($LASTEXITCODE){throw 'Runtime compile failed'}
$dll=Join-Path $buildRoot 'NightreignAilmentLifecycle.dll'
& $link /nologo /DLL /MACHINE:X64 /DYNAMICBASE /NXCOMPAT /INCREMENTAL:NO "/OUT:$dll" $runtimeObj @objects kernel32.lib
if($LASTEXITCODE){throw 'DLL link failed'}
$testExe=Join-Path $buildRoot 'LifecycleTests.exe'
& $cl /nologo @policyFlags /std:c++20 /EHsc /MT /O2 /W4 /utf-8 "/Fe$testExe" "/Fo$(Join-Path $buildRoot 'Tests.obj')" (Join-Path $sourceRoot 'Tests.cpp') /link kernel32.lib
if($LASTEXITCODE){throw 'Test compile failed'}
& $testExe
if($LASTEXITCODE){throw 'Native regression test failed'}
Get-FileHash -LiteralPath $dll -Algorithm SHA256
