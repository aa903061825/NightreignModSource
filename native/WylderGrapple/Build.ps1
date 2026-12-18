[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$GameExecutable,
    [string]$MindBridgeLibrary,
    [string]$ObserverCore,
    [string]$ObserverPanel
)
$ErrorActionPreference='Stop'
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $out){throw 'Use a fresh isolated output directory'}
[void][IO.Directory]::CreateDirectory($out)
if ([bool]$GameExecutable -ne [bool]$MindBridgeLibrary) { throw 'Provide both the game image and GameplayFixes for replay.' }
if ([bool]$ObserverCore -ne [bool]$ObserverPanel -or ($ObserverCore -and !$GameExecutable)) { throw 'Observer replay requires both fixtures and the base replay inputs.' }
if ($GameExecutable) {
    $game=(Resolve-Path -LiteralPath $GameExecutable).Path
    $MindBridgeLibrary=(Resolve-Path -LiteralPath $MindBridgeLibrary).Path
    & py -3 (Join-Path $PSScriptRoot 'Verify-Inputs.py') --game $game --header "$out\GameContract.generated.h" --report "$out\native-inputs.json"
    if ($LASTEXITCODE) { throw 'Unsupported executable' }
    if ((Get-Content "$out\GameContract.generated.h" -Raw).Replace([string][char]13,'') -cne (Get-Content "$PSScriptRoot\contracts\GameContract.generated.h" -Raw).Replace([string][char]13,'')) { throw 'ABI mismatch' }
}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Existing MSVC x64 toolchain not found'}
$vc=Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$ver=Get-ChildItem "$sdk\Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$mh=Join-Path $PSScriptRoot '..\common\minhook'
$env:INCLUDE=@("$vc\include","$sdk\Include\$ver\ucrt","$sdk\Include\$ver\shared","$sdk\Include\$ver\um",$out,"$PSScriptRoot\contracts") -join ';'
$env:LIB=@("$vc\lib\x64","$sdk\Lib\$ver\ucrt\x64","$sdk\Lib\$ver\um\x64") -join ';'
$env:PATH="$vc\bin\Hostx64\x64;"+$env:PATH
$cl="$vc\bin\Hostx64\x64\cl.exe";$link="$vc\bin\Hostx64\x64\link.exe"
function Run([string]$Exe,[string[]]$NativeArgs,[string]$Label) {
    & $Exe @NativeArgs *> "$out\$Label.log"
    if($LASTEXITCODE){Get-Content -LiteralPath "$out\$Label.log" -Tail 20;throw "$Label failed"}
}
$mhObjects=@()
foreach($name in @('buffer.c','hook.c','trampoline.c','hde\hde64.c')) {
    $obj="$out\mh-$([IO.Path]::GetFileNameWithoutExtension($name)).obj"
    Run $cl @('/nologo','/c','/TC','/MT','/O2','/W3',"/I$mh\include","/Fo$obj","$mh\src\$name") "mh-$([IO.Path]::GetFileNameWithoutExtension($name))"
    $mhObjects+=$obj
}
foreach($name in @('Native','Tests','Capacity')) {
    $src=if($name -eq 'Capacity'){Join-Path $PSScriptRoot '..\common\havok-capacity\Capacity.cpp'}else{Join-Path $PSScriptRoot "$name.cpp"}
    Run $cl @('/nologo','/c','/std:c++20','/EHsc','/MT','/O2','/W4','/WX','/utf-8',"/Fo$out\$name.obj",$src) "$name-compile"
}
$dll="$out\NightreignWylderGrapple.dll"
Run $link (@('/nologo','/DLL','/MACHINE:X64','/DYNAMICBASE','/NXCOMPAT','/INCREMENTAL:NO',"/OUT:$dll","/IMPLIB:$out\NightreignWylderGrapple.lib","$out\Native.obj","$out\Capacity.obj")+$mhObjects+@('kernel32.lib','bcrypt.lib')) 'dll-link'
Run $link (@('/nologo','/MACHINE:X64','/SUBSYSTEM:CONSOLE','/INCREMENTAL:NO',"/OUT:$out\GrappleTests.exe","$out\Tests.obj","$out\Capacity.obj")+$mhObjects+@('kernel32.lib','bcrypt.lib')) 'tests-link'
if (!$GameExecutable) { Write-Output "Built $dll (no replay requested)"; return }
$replay=@($game,$dll,$MindBridgeLibrary)
if ($ObserverCore) {
    $replay+=@((Resolve-Path -LiteralPath $ObserverCore).Path,(Resolve-Path -LiteralPath $ObserverPanel).Path)
}
Run "$out\GrappleTests.exe" $replay 'targeted-tests'
$log=Get-Content -LiteralPath "$out\NightreignWylderGrapple.log" -Raw
if($log -notmatch 'REFUSED_NOT_NIGHTREIGN' -or $log -match 'INSTALLED_'){throw 'Non-game host must reject installation'}
$result=[ordered]@{status='PASS_OFFLINE';dll=$dll;dllSha256=(Get-FileHash -LiteralPath $dll).Hash.ToLowerInvariant();inputSha256=(Get-FileHash -LiteralPath $game).Hash.ToLowerInvariant();tests=(Get-Content -LiteralPath "$out\targeted-tests.log" -Raw).Trim();gameplayAccepted=$false;sourceHashes=@{}}
$result.observerTested=[bool]$ObserverCore
$result.dependencyHashes=@{'PeerNetworkIdentity.h'=(Get-FileHash "$PSScriptRoot\..\common\CombatTelemetry\PeerNetworkIdentity.h").Hash.ToLowerInvariant()}
Get-ChildItem -LiteralPath $PSScriptRoot -File | Where-Object {$_.Extension -in '.cpp','.h','.ps1','.py'} | ForEach-Object {$result.sourceHashes[$_.Name]=(Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant()}
$result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath "$out\build-result.json" -Encoding utf8
Write-Output "WYLDER_GRAPPLE_OFFLINE_PASS $($result.dllSha256) $($result.tests)"
