[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory,[string]$GameExecutable,[switch]$ExtendedTests)
$RepairOnly=$true
$RepairMarkedClosure=$true
if ($ExtendedTests -and !$GameExecutable) { throw 'Extended tests need -GameExecutable' }
$ErrorActionPreference='Stop'
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $out){throw 'Use a new isolated output directory'}
if($GameExecutable -and (Get-FileHash -LiteralPath $GameExecutable).Hash.ToLowerInvariant() -ne '9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'){throw 'Unsupported exact input'}
[void][IO.Directory]::CreateDirectory($out)
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Existing MSVC not found'}
$vc=Get-ChildItem "$vs/VC/Tools/MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$ver=Get-ChildItem "$sdk/Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$mh=[IO.Path]::GetFullPath("$PSScriptRoot/../common/minhook")
$env:INCLUDE=@("$vc/include","$sdk/Include/$ver/ucrt","$sdk/Include/$ver/shared","$sdk/Include/$ver/um","$mh/include") -join ';'
$env:LIB=@("$vc/lib/x64","$sdk/Lib/$ver/ucrt/x64","$sdk/Lib/$ver/um/x64") -join ';'
$env:PATH="$vc/bin/Hostx64/x64;"+$env:PATH
function Run([string]$Exe,[string[]]$Arguments,[string]$Label){& $Exe @Arguments *> "$out/$Label.log";if($LASTEXITCODE){Get-Content "$out/$Label.log" -Tail 35;throw "$Label failed"}}

$objects=@()
foreach($name in @('buffer.c','hook.c','trampoline.c','hde/hde64.c')){
 $obj="$out/mh-$([IO.Path]::GetFileNameWithoutExtension($name)).obj"
 Run cl.exe @('/nologo','/c','/TC','/MT','/O2',"/Fo$obj","$mh/src/$name") "mh-$([IO.Path]::GetFileNameWithoutExtension($name))";$objects+=$obj
}
$testsName='RepairOnlyTests'
$dllName='NightreignHksMethodEdgeFix.dll'
$compilands=@('Trace','Native',$testsName,'FixtureHost')

foreach($name in $compilands){
 $optimization=if($name -eq $testsName){'/Od'}else{'/O2'}
 $argsCompile=@('/nologo','/c','/std:c++20','/EHsc','/MT',$optimization,'/W4','/utf-8',"/Fo$out/$name.obj","$PSScriptRoot/$name.cpp")
 if($RepairMarkedClosure){$argsCompile+='/DHKS_REPAIR_MARKED_CLOSURE=1'}
 if($RepairOnly){$argsCompile+='/DHKS_REPAIR_ONLY=1'}

 Run cl.exe $argsCompile "$name-compile"
}
Run link.exe (@('/nologo','/DLL','/MACHINE:X64','/DYNAMICBASE','/NXCOMPAT','/INCREMENTAL:NO',"/OUT:$out/$dllName","/IMPLIB:$out/lifetime.lib","$out/Trace.obj","$out/Native.obj",'kernel32.lib','bcrypt.lib')+$objects) 'dll-link'
Run link.exe (@('/nologo','/MACHINE:X64','/SUBSYSTEM:CONSOLE','/INCREMENTAL:NO',"/OUT:$out/LifetimeTests.exe","$out/Trace.obj","$out/$testsName.obj",'kernel32.lib')+$objects) 'tests-link'
if (!$GameExecutable) { Write-Output "Built $out/$dllName (image tests require -GameExecutable)"; return }
Run "$out/LifetimeTests.exe" @($GameExecutable,"$out/constructor.bin","$out/fixture") 'tests'
Run link.exe @('/nologo','/MACHINE:X64','/SUBSYSTEM:CONSOLE','/INCREMENTAL:NO',"/OUT:$out/FixtureHost.exe","$out/FixtureHost.obj",'kernel32.lib') 'host-link'
Run "$out/FixtureHost.exe" @("$out/$dllName","$out/refuse-other",'REFUSED_NOT_GAME') 'refuse-other'
Copy-Item -LiteralPath "$out/FixtureHost.exe" -Destination "$out/nightreign.exe"
Run "$out/nightreign.exe" @("$out/$dllName","$out/refuse-hash",'REFUSED_HASH') 'refuse-hash'
$test=Get-Content "$out/tests.log" -Raw | ConvertFrom-Json
if($test.status -ne 'PASS'){throw 'Fixture failure'}
$result=[ordered]@{status='PASS';repairMarkedClosure=[bool]$RepairMarkedClosure;repairOnly=[bool]$RepairOnly;retainObjectHistory=[bool]$RetainObjectHistory;dllName=$dllName;gameplayAccepted=$false;tests=$test;dllSha256=(Get-FileHash "$out/$dllName").Hash.ToLowerInvariant();sourceHashes=@{}}

Get-ChildItem $PSScriptRoot -File | Where-Object Extension -in '.cpp','.h','.ps1','.py' | ForEach-Object {$result.sourceHashes[$_.Name]=(Get-FileHash $_.FullName).Hash.ToLowerInvariant()}
$result|ConvertTo-Json -Depth 6|Set-Content "$out/build-result.json" -Encoding utf8
Write-Output "HKS_LIFETIME_BUILD_PASS $($result.dllSha256)"

# Exercise the shared lifetime/history logic in a test executable only.
if ($ExtendedTests) {
 Run py @('-3',"$PSScriptRoot/Prepare-Fixture.py",'--exe',$GameExecutable,'--output',"$out/constructor.bin") 'fixture-input'
 foreach ($name in @('Trace','History','Tests','HistoryTests')) {
  $opt=if ($name -like '*Tests') {'/Od'} else {'/O2'}
  Run cl.exe @('/nologo','/c','/std:c++20','/EHsc','/MT',$opt,'/W4','/utf-8','/DHKS_REPAIR_MARKED_CLOSURE=1','/DHKS_RETAIN_OBJECT_HISTORY=1',"/Fo$out/test-$name.obj","$PSScriptRoot/$name.cpp") "extra-$name"
 }
 Run link.exe (@('/nologo',"/OUT:$out/TraceTests.exe","$out/test-Trace.obj","$out/test-History.obj","$out/test-Tests.obj",'kernel32.lib')+$objects) 'trace-link'
 Run "$out/TraceTests.exe" @($GameExecutable,"$out/constructor.bin","$out/trace-fixture") 'trace-tests'
 Run py @('-3',"$PSScriptRoot/Analyze.py",'--events',"$out/trace-fixture/events.bin",'--output',"$out/trace-fixture/readback.json",'--fixture','--history',"$out/trace-fixture/history.bin") 'readback'
 Run link.exe @('/nologo',"/OUT:$out/HistoryTests.exe","$out/test-History.obj","$out/test-HistoryTests.obj",'kernel32.lib') 'history-tests-link'
 Run "$out/HistoryTests.exe" @("$out/history-fixture") 'history-tests'
 Run py @('-3',"$PSScriptRoot/Analyze.py",'--history',"$out/history-fixture/history.bin",'--output',"$out/history-fixture/readback.json",'--history-fixture') 'history-readback'
}
