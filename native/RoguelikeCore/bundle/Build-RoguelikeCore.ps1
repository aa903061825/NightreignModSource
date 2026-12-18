param([string]$OutputDirectory=(Join-Path $PSScriptRoot "../build"),[string]$Python,[switch]$PolicyProbeDll,[switch]$EnableFiaBeastRewards,[string]$SourceDirectory)
$ErrorActionPreference='Stop';[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$src=if($SourceDirectory){[IO.Path]::GetFullPath($SourceDirectory)}else{$PSScriptRoot};$out=[IO.Path]::GetFullPath($OutputDirectory)
foreach($required in @('Bootstrap.cpp','ScholarModule.cpp','RewardModule.cpp','..\source\LocalRewardForge.cpp')){if(-not(Test-Path -LiteralPath (Join-Path $src $required) -PathType Leaf)){throw "Incomplete explicit source directory: $required"}}
if(Test-Path "$out\NightreignRoguelikeCore.dll"){throw 'Existing build is immutable'}
[IO.Directory]::CreateDirectory($out)|Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Install VS 2022 with MSVC x64 and a Windows SDK.'}
Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
$env:INCLUDE="$src;$env:INCLUDE"
$cl=(Get-Command cl.exe).Source
$link=Join-Path (Split-Path $cl) 'link.exe'
$pyArgs=@()
if(-not $Python){
    if(Get-Command py.exe -ErrorAction SilentlyContinue){$Python='py.exe';$pyArgs=@('-3')}
    else{$Python=(Get-Command python.exe).Source}
}
$units=@('Bootstrap','ScholarModule','RewardModule')
foreach($mode in @('runtime','selftest')){
 $objects=@();foreach($unit in $units){$object="$out\$unit-$mode.obj";$argsBase=@('/nologo','/c','/std:c++20','/O2','/W4','/WX','/EHsc','/MT','/GS','/guard:cf','/utf-8','/Zi',"/Fd$out\bundle-$mode.pdb", "/Fo$object");if($mode-eq'selftest'){$argsBase+='/DNATIVE_SELFTEST'};if($EnableFiaBeastRewards){$argsBase+='/DELDENNR_FIA_BEAST_REWARDS'}
  $argsBase+=@('/sourceDependencies',"$out\$unit-$mode-dependencies.json")
  & $cl @argsBase "$src\$unit.cpp";if($LASTEXITCODE){throw "$mode $unit compile failed"};$objects+=$object
 }
 $flags=@('/nologo','/MACHINE:X64','/DYNAMICBASE','/HIGHENTROPYVA','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO','/OPT:REF','/OPT:ICF','/DEBUG:FULL',"/MAP:$out\bundle-$mode.map")
 if($mode-eq'runtime'){$flags+=@('/DLL',"/OUT:$out\NightreignRoguelikeCore.dll", "/PDB:$out\NightreignRoguelikeCore.pdb")}else{$flags+=@('/SUBSYSTEM:CONSOLE',"/OUT:$out\RoguelikeCore-SelfTest.exe")}
 & $link @flags @objects kernel32.lib bcrypt.lib;if($LASTEXITCODE){throw "$mode link failed"}
 if($mode-eq'selftest' -and $PolicyProbeDll){
  & $link /nologo /DLL /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /INCREMENTAL:NO /OPT:REF /OPT:ICF "/OUT:$out/RewardEligibility-PolicyProbe.dll" @objects kernel32.lib bcrypt.lib
  if($LASTEXITCODE){throw 'Inert policy probe link failed'}
 }
}
$log=& "$out\RoguelikeCore-SelfTest.exe";$testExit=$LASTEXITCODE;[IO.File]::WriteAllText("$out\selftest.log",($log -join "`n")+"`n",[Text.UTF8Encoding]::new($false));if($testExit -or ($log-join"`n")-notmatch'ROGUELIKE_CORE_SELFTEST_PASS' -or ($log-join"`n")-notmatch'ASYNC_LOG_SELFTEST_PASS'){throw "Selftest failed: $log"}
$dependencyPaths=@($units|ForEach-Object {"$out\$_-runtime-dependencies.json"})
& $Python @pyArgs -X utf8 "$src\Verify-CoreIsolation.py" --core "$out\NightreignRoguelikeCore.dll" --source-root "$src\.." --dependencies @dependencyPaths --output "$out\core-isolation.json"
if($LASTEXITCODE){throw 'Core source/PE isolation gate failed'}
$sources=@{};foreach($f in @(Get-ChildItem $src -Recurse -File -Include *.cpp,*.h,*.inc,*.ps1,*.py,*.json)+@(Get-ChildItem "$src\..\source" -Recurse -File|Where-Object Extension -in @('.cpp','.h','.inc'))){$sources[$f.FullName]=(Get-FileHash $f.FullName).Hash.ToLowerInvariant()}
foreach($folder in @('common','api')){foreach($f in Get-ChildItem "$src\..\$folder" -Recurse -File -Filter *.h){$sources[$f.FullName]=(Get-FileHash $f.FullName).Hash.ToLowerInvariant()}}
$report=[ordered]@{status='COMPILED_SOURCE_BUNDLE_AND_SELFTEST_PASS';dll='NightreignRoguelikeCore.dll';dllSha256=(Get-FileHash "$out\NightreignRoguelikeCore.dll").Hash.ToLowerInvariant();providers=@('ScholarLearning','LocalRewardForge');initializationOrder=@('ScholarLearning','LocalRewardForge');coreIsolationReport="$out\core-isolation.json";secondaryDllLoading=$false;fiaExclusiveBeastRewards=[bool]$EnableFiaBeastRewards;gameplay='PENDING_NEW_BUNDLE';multiplayer='PENDING';sourceSha256=$sources;stdout=$log-join"`n";networkUsed=$false;gameExeModified=$false}
[IO.File]::WriteAllText("$out\bundle-selftest.json",($report|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false));$log
