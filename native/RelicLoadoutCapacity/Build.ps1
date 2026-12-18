[CmdletBinding()]
param([string]$GameExecutable,[Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$sourceRoot=$PSScriptRoot
$hash=$null
if($GameExecutable){
$game=(Resolve-Path -LiteralPath $GameExecutable).Path
$hash=(Get-FileHash -LiteralPath $game -Algorithm SHA256).Hash.ToLowerInvariant()
if($hash -ne '9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'){throw 'Unsupported executable identity'}
}
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $out){throw 'Use a fresh output directory'}
[void][IO.Directory]::CreateDirectory($out)
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=(& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
$msvc=Get-ChildItem -LiteralPath (Join-Path $vs 'VC/Tools/MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sv=Get-ChildItem -LiteralPath (Join-Path $sdk 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl=Join-Path $msvc 'bin/Hostx64/x64/cl.exe'
$link=Join-Path $msvc 'bin/Hostx64/x64/link.exe'
$env:INCLUDE=@((Join-Path $msvc 'include'),(Join-Path $sdk "Include/$sv/ucrt"),(Join-Path $sdk "Include/$sv/shared"),(Join-Path $sdk "Include/$sv/um")) -join ';'
$env:LIB=@((Join-Path $msvc 'lib/x64'),(Join-Path $sdk "Lib/$sv/ucrt/x64"),(Join-Path $sdk "Lib/$sv/um/x64")) -join ';'
$objects=@()
foreach($name in @('buffer','hook','trampoline','hde/hde64')){
    $obj=Join-Path $out (($name -replace '/','_')+'.obj');$objects+=$obj
    & $cl /nologo /c /TC /MT /O2 "/Fo$obj" (Join-Path $sourceRoot "../common/minhook/src/$name.c")
    if($LASTEXITCODE){throw "MinHook compile failed: $name"}
}
foreach($kind in @('runtime','fixture')){
    $obj=Join-Path $out "$kind.obj"
    $extra=@();if($kind -eq 'fixture'){$extra=@('/DRELIC_CODEC_FIXTURE')}
    & $cl /nologo /c /std:c++20 /EHsc /MT /O2 /W4 /utf-8 /GS @extra "/Fo$obj" (Join-Path $sourceRoot 'RelicLoadoutCapacity.cpp')
    if($LASTEXITCODE){throw "$kind compile failed"}
    $name=if($kind -eq 'runtime'){'NightreignRelicLoadoutCapacity.dll'}else{'RelicCodecFixture.dll'}
    & $link /nologo /DLL /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /INCREMENTAL:NO /OPT:REF /OPT:ICF "/OUT:$(Join-Path $out $name)" $obj @objects kernel32.lib bcrypt.lib
    if($LASTEXITCODE){throw "$kind link failed"}
}
$sources=[ordered]@{}
foreach($name in @('Build.ps1','CodecPolicy.h','RelicLoadoutCapacity.cpp')){$sources[$name]=(Get-FileHash -LiteralPath (Join-Path $sourceRoot $name)).Hash.ToLowerInvariant()}
$report=[ordered]@{schema='EldenNR.RelicLoadoutCapacity.Build.v1';status='COMPILED_VERIFICATION_PENDING';gameSha256=$hash;sources=$sources;dll=(Join-Path $out 'NightreignRelicLoadoutCapacity.dll');dllSha256=(Get-FileHash -LiteralPath (Join-Path $out 'NightreignRelicLoadoutCapacity.dll')).Hash.ToLowerInvariant();fixtureDll=(Join-Path $out 'RelicCodecFixture.dll');compiler=$cl;gameplayTested=$false}
$report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $out 'build-report.json') -Encoding utf8
$report | ConvertTo-Json -Depth 8
