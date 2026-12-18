[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory,[string]$GameExecutable)
$ErrorActionPreference='Stop'
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $out){throw 'Use a new isolated output directory'}
[void][IO.Directory]::CreateDirectory($out)
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Existing MSVC x64 toolchain not found'}
$vc=Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$ver=Get-ChildItem "$sdk\Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$env:INCLUDE=@("$vc\include","$sdk\Include\$ver\ucrt","$sdk\Include\$ver\shared","$sdk\Include\$ver\um") -join ';'
$env:LIB=@("$vc\lib\x64","$sdk\Lib\$ver\ucrt\x64","$sdk\Lib\$ver\um\x64") -join ';'
$env:PATH="$vc\bin\Hostx64\x64;"+$env:PATH
$cl="$vc\bin\Hostx64\x64\cl.exe";$link="$vc\bin\Hostx64\x64\link.exe"
function Run([string]$Exe,[string[]]$NativeArgs,[string]$Label){
    & $Exe @NativeArgs *> "$out\$Label.log"
    if($LASTEXITCODE){Get-Content "$out\$Label.log" -Tail 18;throw "$Label failed"}
}
foreach($name in @('Capacity','Budget','LuaHeap','GfxHeap','WwiseHeap','MainHeap','ShaderDedupe','Native','Tests')){
    Run $cl @('/nologo','/c','/std:c++20','/EHsc','/MT','/O2','/W4','/WX','/utf-8',"/Fo$out\$name.obj",$(if($name -eq 'Capacity'){"$PSScriptRoot\..\common\havok-capacity\Capacity.cpp"}else{"$PSScriptRoot\$name.cpp"})) "$name-compile"
}
$dll="$out\NightreignHksGcBudget.dll"
Run $link @('/nologo','/DLL','/MACHINE:X64','/DYNAMICBASE','/NXCOMPAT','/INCREMENTAL:NO',"/OUT:$dll","/IMPLIB:$out\NightreignHksGcBudget.lib","$out\Capacity.obj","$out\Budget.obj","$out\LuaHeap.obj","$out\GfxHeap.obj","$out\WwiseHeap.obj","$out\MainHeap.obj","$out\ShaderDedupe.obj","$out\Native.obj",'kernel32.lib','bcrypt.lib') 'dll-link'
Run $link @('/nologo','/MACHINE:X64','/SUBSYSTEM:CONSOLE','/INCREMENTAL:NO',"/OUT:$out\BudgetTests.exe","$out\Capacity.obj","$out\Budget.obj","$out\LuaHeap.obj","$out\GfxHeap.obj","$out\WwiseHeap.obj","$out\MainHeap.obj","$out\ShaderDedupe.obj","$out\Tests.obj",'kernel32.lib','bcrypt.lib') 'tests-link'
if (!$GameExecutable) { Write-Output "Built $dll (image tests require -GameExecutable)"; return }
Run "$out\BudgetTests.exe" @([IO.Path]::GetFullPath($GameExecutable),$dll) 'real-image-tests'
$log=Get-Content "$out\NightreignHksGcBudget.log" -Raw
if($log -notmatch 'REFUSED_NOT_NIGHTREIGN' -or $log -match '"state":"APPLIED"'){throw 'Non-game refusal failed'}
[void][IO.Directory]::CreateDirectory("$out\loader-fixture")
Copy-Item -LiteralPath "$out\BudgetTests.exe" -Destination "$out\loader-fixture\nightreign.exe"
Run "$out\loader-fixture\nightreign.exe" @([IO.Path]::GetFullPath($GameExecutable),$dll) 'loader-lock-hash-tests'
$log=Get-Content "$out\NightreignHksGcBudget.log" -Raw
if($log -notmatch 'REFUSED_HASH' -or $log -match '"state":"APPLIED"'){throw 'Hash refusal failed'}
$result=[ordered]@{status='PASS_OFFLINE';gameplayAccepted=$false;dll=$dll;dllSha256=(Get-FileHash $dll).Hash.ToLowerInvariant();inputSha256=(Get-FileHash $GameExecutable).Hash.ToLowerInvariant();tests=(Get-Content "$out\real-image-tests.log" -Raw).Trim();oldSteps=@(200,2000);newSteps=@(400,4000);heapCapacityChanged=$false;luaHeapMiB=@(20,64);luaFreeGuard=@('22d0767:19->2b','22d0842:15->27');gfxHeapMiB=@(2560,3072,3584);wwiseHeapMiB=@(181,256);mainHeapMiB=@(1526,2048,3062);shaderDedupe='1cba263 call -> stub -> shared blob or 211a660';hksFilesChanged=$false;sourceHashes=@{}}
Get-ChildItem $PSScriptRoot -File | Where-Object{$_.Extension -in '.cpp','.h','.ps1'} | ForEach-Object{$result.sourceHashes[$_.Name]=(Get-FileHash $_.FullName).Hash.ToLowerInvariant()}
$result.sourceHashes['shared-Capacity.cpp']=(Get-FileHash "$PSScriptRoot\..\common\havok-capacity\Capacity.cpp").Hash.ToLowerInvariant()
$result|ConvertTo-Json -Depth 5|Set-Content "$out\build-result.json" -Encoding utf8
Write-Output "HKS_GC_BUDGET_OFFLINE_PASS $($result.dllSha256)"
