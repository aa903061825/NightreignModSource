param([Parameter(Mandatory=$true)][string]$GamePath,[Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$buildRoot=[IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
python (Join-Path $PSScriptRoot 'GenerateAbi.py') --game $GamePath --output $buildRoot
if($LASTEXITCODE){throw 'ABI generation failed'}
$minhookRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../deps/minhook'))
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsRoot=(& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
$msvcRoot=Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC/tools/MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdkRoot=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion=Get-ChildItem -LiteralPath (Join-Path $sdkRoot 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl=Join-Path $msvcRoot 'bin/Hostx64/x64/cl.exe'
$link=Join-Path $msvcRoot 'bin/Hostx64/x64/link.exe'
$env:INCLUDE=@((Join-Path $msvcRoot 'include'),(Join-Path $sdkRoot "Include/$sdkVersion/ucrt"),(Join-Path $sdkRoot "Include/$sdkVersion/shared"),(Join-Path $sdkRoot "Include/$sdkVersion/um"),$buildRoot,(Join-Path $minhookRoot 'include')) -join ';'
$env:LIB=@((Join-Path $msvcRoot 'lib/x64'),(Join-Path $sdkRoot "Lib/$sdkVersion/ucrt/x64"),(Join-Path $sdkRoot "Lib/$sdkVersion/um/x64")) -join ';'
$objects=@()
foreach($relative in @('buffer.c','hook.c','trampoline.c','hde/hde64.c')){
 $src=Join-Path $minhookRoot "src/$relative";$obj=Join-Path $buildRoot (([IO.Path]::GetFileNameWithoutExtension($src))+'.obj')
 & $cl /nologo /c /TC /MT /O2 /W3 "/Fo$obj" $src
 if($LASTEXITCODE){throw "Compile failed: $src"};$objects+=$obj
}
$obj=Join-Path $buildRoot 'Recall.obj';$src=Join-Path $PSScriptRoot 'Recall.cpp'
& $cl /nologo /c /std:c++20 /EHsc /MT /O2 /W4 /utf-8 "/Fo$obj" $src
if($LASTEXITCODE){throw 'Runtime compile failed'}
$dll=Join-Path $buildRoot 'NightreignRevenantRecall.dll'
& $link /nologo /DLL /MACHINE:X64 /DYNAMICBASE /NXCOMPAT /INCREMENTAL:NO "/OUT:$dll" $obj @objects kernel32.lib
if($LASTEXITCODE){throw 'DLL link failed'}
$test=Join-Path $buildRoot 'RecallTests.exe'
& $cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /utf-8 /DRECALL_SELF_TEST "/Fe$test" "/Fo$(Join-Path $buildRoot 'Tests.obj')" $src /link kernel32.lib
if($LASTEXITCODE){throw 'Test compile failed'}
& $test | Tee-Object -FilePath (Join-Path $buildRoot 'selftest.txt')
if($LASTEXITCODE){throw 'Selftest failed'}
Get-FileHash -LiteralPath $dll -Algorithm SHA256
