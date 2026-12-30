[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory,[switch]$Resume,[string]$GameExecutable,[switch]$DecayOnly)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$OutputEncoding=[Console]::OutputEncoding
$g=$PSScriptRoot
if ($GameExecutable) { $env:ELDENNR_NR_EXE=(Resolve-Path -LiteralPath $GameExecutable).Path }
$out=[IO.Path]::GetFullPath($OutputDirectory)
if((Test-Path $out)-and-not $Resume){throw 'Use a new output directory or explicit -Resume'}
[void][IO.Directory]::CreateDirectory($out);[void][IO.Directory]::CreateDirectory("$out\logs")
if(-not $env:ELDENNR_TEST_WORK){$env:ELDENNR_TEST_WORK=Join-Path $out 'tests'}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Existing Visual Studio C++ toolchain not found'}
$vc=Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$version=Get-ChildItem "$sdk\Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$mh=Join-Path $g '..\common\minhook'
$env:INCLUDE=@("$vc\include","$sdk\Include\$version\ucrt","$sdk\Include\$version\shared","$sdk\Include\$version\um","$mh\include","$g\source") -join ';'
$env:LIB=@("$vc\lib\x64","$sdk\Lib\$version\ucrt\x64","$sdk\Lib\$version\um\x64") -join ';'
$env:PATH="$vc\bin\Hostx64\x64;"+$env:PATH
$cl="$vc\bin\Hostx64\x64\cl.exe";$link="$vc\bin\Hostx64\x64\link.exe";$ml="$vc\bin\Hostx64\x64\ml64.exe"
$tests=[Collections.Generic.List[object]]::new();$commands=[Collections.Generic.List[object]]::new()
$report=[ordered]@{status='RUNNING';started=(Get-Date -Format o);gameplayAccepted=$false;output=$out;msvc=$vc;windowsSdk=$version;tests=$tests;commands=$commands;crt='MT unified; original weapon MD changed only for single-DLL CRT consistency; no mismatch suppression'}
function Save-Report {$report|ConvertTo-Json -Depth 12 | Set-Content "$out\build-result.json" -Encoding utf8}
function Native([string]$Exe,[string[]]$NativeArgs,[string]$Label){
    $log="$out\logs\$Label.log";$commands.Add([ordered]@{label=$Label;exe=$Exe;arguments=$NativeArgs;log=$log})
    & $Exe @NativeArgs *> $log
    if($LASTEXITCODE){Get-Content $log -Tail 25;throw "$Label failed with exit code $LASTEXITCODE"}
}
$common=@('/nologo','/c','/std:c++20','/EHsc','/MT','/O2','/W4','/utf-8')
function Compile-Cpp([string]$Source,[string]$Name,[string[]]$Flags){Native $cl ($Flags+@("/Fo$out\$Name.obj",$Source)) "$Name-compile";return "$out\$Name.obj"}
function Exe([string]$Name,[string[]]$Objects){Native $link (@('/nologo','/MACHINE:X64','/SUBSYSTEM:CONSOLE','/INCREMENTAL:NO',"/OUT:$out\$Name.exe")+$Objects+@('kernel32.lib','bcrypt.lib')) "$Name-link"}
function Run-Test([string]$Name,[string[]]$TestArgs=@()){
    Native "$out\$Name.exe" $TestArgs "$Name-test"
    $text=Get-Content "$out\logs\$Name-test.log" -Raw -Encoding utf8
    $tests.Add([ordered]@{name=$Name;status='PASS';output=$text;executableSha256=(Get-FileHash "$out\$Name.exe").Hash.ToLowerInvariant()});Save-Report
    [Console]::WriteLine("TEST_PASS $Name $($text.Trim())")
}
function Test-Decay {
    $obj=Compile-Cpp "$g\modules\accumdecay\Tests.cpp" 'DecayTests' ($common+@('/WX'))
    Exe 'DecayTests' (@($obj,$asm,$hostObjects['HookOwnership'],$hostObjects['ModuleHost'])+$mhObjects)
    Run-Test 'DecayTests' @($GameExecutable)
}
try {
    $mhObjects=@()
    foreach($name in @('buffer.c','hook.c','trampoline.c','hde\hde64.c')){
        $obj="$out\minhook-$([IO.Path]::GetFileNameWithoutExtension($name)).obj"
        Native $cl @('/nologo','/c','/TC','/MT','/O2','/W3',"/Fo$obj","$mh\src\$name") "minhook-$([IO.Path]::GetFileNameWithoutExtension($name))"
        $mhObjects+=$obj
    }
    $asm="$out\accum-read.obj"
    Native $ml @('/nologo','/c',"/Fo$asm","$g\modules\accumdecay\Read.asm") 'accum-read-assemble'
    $gate="$out\hero-enchant-gate.obj"
    Native $ml @('/nologo','/c',"/Fo$gate","$g\modules\heroenchant\Gate.asm") 'hero-enchant-gate-assemble'
    $objects=@($asm,$gate);$hostObjects=@{}
    foreach($name in @('HookOwnership','ModuleHost','GameplayFixes','RevenantCompatibility')){
        if($DecayOnly -and $name -notin @('HookOwnership','ModuleHost')){continue}
        $obj=Compile-Cpp "$g\source\$name.cpp" $name ($common+@('/guard:cf'))
        $objects+=$obj;$hostObjects[$name]=$obj
    }
    if($DecayOnly){
        Test-Decay
        $report.status='DECAY_TEST_PASS';$report.ended=Get-Date -Format o;Save-Report
        return
    }
    $specs=@(
        @{name='ailment';id=0;source='Lifecycle.cpp';flags=$common},
        @{name='demon';id=1;source='DemonBeastExecutorContext.cpp';flags=$common},
        @{name='mindbridge';id=2;source='ExecutorMindBridge.cpp';flags=($common+@('/GS','/guard:cf','/DUNICODE','/D_UNICODE'))},
        @{name='recall';id=3;source='Recall.cpp';flags=$common},
        @{name='entity';id=4;source='entity_guard.cpp';flags=(($common|Where-Object{$_ -ne '/std:c++20'})+@('/std:c++17','/Ob2','/DNDEBUG','/DWIN32','/D_WINDOWS','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX'))},
        @{name='weapon';id=5;source='WeaponDropRepair.cpp';flags=($common+@('/Ob2','/DNDEBUG','/DWIN32','/D_WINDOWS','/DNOMINMAX','/WX','/permissive-'))},
        @{name='effects';id=6;source='EffectThrottle.cpp';flags=$common},
        @{name='homing';id=7;source='LionVolley.cpp';flags=$common},
        @{name='charactericons';id=8;source='CharacterSkillIcons.cpp';flags=($common+@('/GS','/guard:cf','/WX'))},
        @{name='behavior';id=9;source='CmsgStateSearch.cpp';flags=($common+@('/WX'))},
        @{name='parry';id=10;source='ParrySignal.cpp';flags=($common+@('/WX'))},
        @{name='arrowoffset';id=11;source='ArrowBehaviorOffset.cpp';flags=($common+@('/WX'))},
        @{name='dodge';id=12;source='DodgeSignal.cpp';flags=($common+@('/WX'))},
        @{name='weaponpopup';id=13;source='WeaponPopupFrame.cpp';flags=($common+@('/WX'))},
        @{name='castguard';id=14;source='CastGuard.cpp';flags=($common+@('/WX'))},
        @{name='accumdecay';id=16;source='AccumDecay.cpp';flags=($common+@('/WX'))},
        @{name='ancientstone';id=18;source='AncientStone.cpp';flags=($common+@('/WX'))},
        @{name='instantdodge';id=19;source='InstantDodge.cpp';flags=($common+@('/WX'))},
        @{name='jamaisvu';id=20;source='JamaisVu.cpp';flags=($common+@('/WX'))},
        @{name='scholarlink';id=21;source='ScholarLink.cpp';flags=($common+@('/WX'))},
        @{name='downedthrow';id=22;source='DownedThrow.cpp';flags=($common+@('/WX'))},
        @{name='hudbar';id=23;source='HudBar.cpp';flags=($common+@('/WX'))},
        @{name='heroenchant';id=24;source='HeroEnchant.cpp';flags=($common+@('/WX'))}
    )
    foreach($spec in $specs){
        $flags=@($spec.flags)+@("/DFIX_MODULE_ID=$($spec.id)","/DDllMain=FixEntry_$($spec.name)","/FI$g\source\ModuleShim.h")
        $objects+=Compile-Cpp "$g\modules\$($spec.name)\$($spec.source)" "module-$($spec.name)" $flags
    }
    $dll="$out\NightreignGameplayFixes.dll"
    Native $link (@('/nologo','/DLL','/MACHINE:X64','/DYNAMICBASE','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO',"/OUT:$dll","/IMPLIB:$out\NightreignGameplayFixes.lib","/MAP:$out\NightreignGameplayFixes.map")+$objects+$mhObjects+@('kernel32.lib','bcrypt.lib')) 'merged-dll-link'
    [Console]::WriteLine("MERGED_DLL_BUILT $((Get-FileHash $dll).Hash)")
    if (!$GameExecutable) { Write-Output "DLL built. Supply -GameExecutable for offline tests."; return }
    Test-Decay
    $obj=Compile-Cpp "$g\modules\parry\ParrySignal.cpp" 'ParryTests' ($common+@('/WX','/DPARRY_SELF_TEST'));Exe 'ParryTests' @($obj);Run-Test 'ParryTests'
    $obj=Compile-Cpp "$g\modules\ailment\Tests.cpp" 'AilmentTests' $common;Exe 'AilmentTests' @($obj);Run-Test 'AilmentTests'
    $obj=Compile-Cpp "$g\modules\charactericons\CharacterSkillIcons.cpp" 'CharacterIconsTests' ($common+@('/GS','/guard:cf','/WX','/DNATIVE_SELFTEST'));Exe 'CharacterIconsTests' @($obj);Run-Test 'CharacterIconsTests'
    $obj=Compile-Cpp "$g\modules\behavior\CmsgStateSearch.cpp" 'BehaviorSearchTests' ($common+@('/WX','/DBEHAVIOR_SELF_TEST'));Exe 'BehaviorSearchTests' @($obj);Run-Test 'BehaviorSearchTests'
    $obj=Compile-Cpp "$g\modules\effects\EffectThrottle.cpp" 'EffectsTests' ($common+@('/DEFFECTS_SELF_TEST'));Exe 'EffectsTests' @($obj);Run-Test 'EffectsTests'
    $obj=Compile-Cpp "$g\modules\arrowoffset\ArrowBehaviorOffset.cpp" 'ArrowOffsetTests' ($common+@('/WX','/DARROWOFFSET_SELF_TEST'));Exe 'ArrowOffsetTests' @($obj);Run-Test 'ArrowOffsetTests'
    $obj=Compile-Cpp "$g\modules\dodge\DodgeSignal.cpp" 'DodgeTests' ($common+@('/WX','/DDODGE_SELF_TEST'));Exe 'DodgeTests' @($obj);Run-Test 'DodgeTests'
    $obj=Compile-Cpp "$g\modules\weaponpopup\WeaponPopupFrame.cpp" 'WeaponPopupTests' ($common+@('/WX','/DWEAPONPOPUP_SELF_TEST'));Exe 'WeaponPopupTests' @($obj);Run-Test 'WeaponPopupTests'
    $obj=Compile-Cpp "$g\modules\ancientstone\AncientStone.cpp" 'AncientStoneTests' ($common+@('/WX','/DANCIENTSTONE_SELF_TEST'));Exe 'AncientStoneTests' @($obj);Run-Test 'AncientStoneTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\instantdodge\InstantDodge.cpp" 'InstantDodgeTests' ($common+@('/WX','/DINSTANTDODGE_SELF_TEST'));Exe 'InstantDodgeTests' @($obj);Run-Test 'InstantDodgeTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\jamaisvu\JamaisVu.cpp" 'JamaisVuTests' ($common+@('/WX','/DJAMAISVU_SELF_TEST'));Exe 'JamaisVuTests' (@($obj)+$mhObjects);Run-Test 'JamaisVuTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\downedthrow\DownedThrow.cpp" 'DownedThrowTests' ($common+@('/WX','/DDOWNEDTHROW_SELF_TEST'));Exe 'DownedThrowTests' (@($obj)+$mhObjects);Run-Test 'DownedThrowTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\hudbar\HudBar.cpp" 'HudBarTests' ($common+@('/WX','/DHUDBAR_SELF_TEST'));Exe 'HudBarTests' @($obj);Run-Test 'HudBarTests' @($GameExecutable)
    $run="$out\hero-enchant-tests-asm.obj";Native $ml @('/nologo','/c',"/Fo$run","$g\modules\heroenchant\GateTests.asm") 'hero-enchant-tests-assemble'
    $obj=Compile-Cpp "$g\modules\heroenchant\HeroEnchant.cpp" 'HeroEnchantTests' ($common+@('/WX','/DHEROENCHANT_SELF_TEST'));Exe 'HeroEnchantTests' (@($obj,$gate,$run)+$mhObjects);Run-Test 'HeroEnchantTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\scholarlink\ScholarLink.cpp" 'ScholarLinkTests' ($common+@('/WX','/DSCHOLARLINK_SELF_TEST'));Exe 'ScholarLinkTests' @($obj);Run-Test 'ScholarLinkTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\modules\castguard\CastGuard.cpp" 'CastGuardTests' ($common+@('/WX','/DCASTGUARD_SELF_TEST'));Exe 'CastGuardTests' @($obj);Run-Test 'CastGuardTests'
    $obj=Compile-Cpp "$g\modules\homing\AllyForceTests.cpp" 'AllyForceTests' ($common+@('/WX'));Exe 'AllyForceTests' @($obj);Run-Test 'AllyForceTests'
    $obj=Compile-Cpp "$g\modules\homing\WolfOrbsTests.cpp" 'WolfOrbsTests' ($common+@('/WX'));Exe 'WolfOrbsTests' @($obj);Run-Test 'WolfOrbsTests'
    $obj=Compile-Cpp "$g\tests\WolfOrbsRuntimeTests.cpp" 'WolfOrbsRuntimeTests' $common
    Exe 'WolfOrbsRuntimeTests' (@($obj)+$mhObjects);Run-Test 'WolfOrbsRuntimeTests' @($GameExecutable)
    $obj=Compile-Cpp "$g\tests\AspectGuardTests.cpp" 'AspectGuardTests' ($common+@('/WX'));Exe 'AspectGuardTests' @($obj);Run-Test 'AspectGuardTests'
    $obj=Compile-Cpp "$g\tests\CocktailMulticastTests.cpp" 'CocktailMulticastTests' ($common+@('/WX'))
    Exe 'CocktailMulticastTests' (@($obj)+$mhObjects);Run-Test 'CocktailMulticastTests'
    $obj=Compile-Cpp "$g\modules\mindbridge\ExecutorMindBridge.cpp" 'MindBridgeTests' ($common+@('/GS','/guard:cf','/DUNICODE','/D_UNICODE','/DEXECUTOR_BRIDGE_SELFTEST'));Exe 'MindBridgeTests' @($obj);Run-Test 'MindBridgeTests'
    foreach($name in @('DropTransactionTests','DropRuntimeTests')){
        $obj=Compile-Cpp "$g\modules\weapon\$name.cpp" $name @($specs[5].flags)
        Exe $name (@($obj,$hostObjects['RevenantCompatibility'])+$mhObjects);Run-Test $name
    }
    $obj=Compile-Cpp "$g\tests\NonGameLoadTests.cpp" 'NonGameLoadTests' $common;Exe 'NonGameLoadTests' @($obj)
    if(Test-Path "$out\NightreignGameplayFixes.ini"){throw 'Default-on non-game load test requires no optional INI'}
    # A new build directory is recommended; resumed attempts truncate only these test logs.
    foreach($name in @('NightreignGameplayFixes.log','NightreignEntityReferenceGuard.log','NightreignAilmentLifecycle.log','NightreignRevenantRecall.log','WeaponDropRepair.log','NightreignCharacterSkillIcons.log')){
        if(Test-Path "$out\$name"){[IO.File]::WriteAllText("$out\$name",'',[Text.UTF8Encoding]::new($false))}
    }
    Run-Test 'NonGameLoadTests' @($dll)
    $hostLog=Get-Content "$out\NightreignGameplayFixes.log" -Raw -Encoding utf8
    foreach($name in @('entity','ailment','demon','mindbridge','recall','weapon','effects','homing','charactericons','behavior','parry','arrowoffset','dodge','weaponpopup','castguard','accumdecay','aspectguard','ancientstone','instantdodge','jamaisvu','scholarlink','downedthrow','hudbar','heroenchant')){
        if($hostLog -notmatch "module=$name\|ENTRY_ATTACH_RESULT\|"){throw "Missing module attach result: $name"}
    }
    if($hostLog -match 'EXCEPTION_ISOLATED|THREAD_CREATE_FAILED|PIN_FAILED'){throw 'Unexpected exception or startup failure in non-game load test'}
    if($hostLog.IndexOf('module=entity|ENTRY_ATTACH_BEGIN') -gt $hostLog.IndexOf('module=ailment|ENTRY_ATTACH_BEGIN')){throw 'Entity was not initialized synchronously first'}
    $checks=@(
        @{path="$out\NightreignEntityReferenceGuard.log";text='REFUSED unsupported_image'},
        @{path="$out\NightreignAilmentLifecycle.log";text='ABI_MISMATCH'},
        @{path="$out\NightreignRevenantRecall.log";text='UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\WeaponDropRepair.log";text='DISABLED|native_abi_mismatch'},
        @{path="$out\NightreignGameplayFixes.log";text='ABI_MISMATCH|hook_disabled'},
        @{path="$out\NightreignGameplayFixes.log";text='module=effects|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=homing|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=behavior|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=parry|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=arrowoffset|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=dodge|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=weaponpopup|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=castguard|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=accumdecay|REFUSED|reason=image'},
        @{path="$out\NightreignGameplayFixes.log";text='module=aspectguard|REFUSED|site=fca1f7|reason=image'},
        @{path="$out\NightreignGameplayFixes.log";text='module=ancientstone|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=instantdodge|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=jamaisvu|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=downedthrow|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignGameplayFixes.log";text='module=heroenchant|UNSUPPORTED_OR_OCCUPIED_ABI'},
        @{path="$out\NightreignCharacterSkillIcons.log";text='DISABLED: game SHA256 differs from the supported executable'}
    )
    foreach($check in $checks){if((Get-Content $check.path -Raw -Encoding utf8) -notmatch [regex]::Escape($check.text)){throw "Missing safe rejection: $($check.path)"}}
    $bridgeLogs=Get-ChildItem $out -Filter 'ExecutorMindBridge-*.jsonl' -File
    if(-not($bridgeLogs|Where-Object{(Get-Content $_.FullName -Raw -Encoding utf8) -match 'abi_guard_failed'})){throw 'Missing MindBridge safe ABI rejection'}
    $tests.Add([ordered]@{name='NonGameElevenModuleLogs';status='PASS';allElevenRejections=$true;entityFirst=$true;unhandledExceptions=0})
    Native "$vc\bin\Hostx64\x64\dumpbin.exe" @('/nologo','/imports',$dll) 'merged-imports'
    Native "$vc\bin\Hostx64\x64\dumpbin.exe" @('/nologo','/exports',$dll) 'merged-exports'
    $report.status='PASS';$report.ended=Get-Date -Format o;$report.dll=$dll;$report.dllSha256=(Get-FileHash $dll).Hash.ToLowerInvariant();$report.dllBytes=(Get-Item $dll).Length
    $report.sourceHashes=@{};Get-ChildItem "$g\source","$g\modules","$g\tests" -Recurse -File | Where-Object{$_.Extension -in '.cpp','.h','.hpp','.inc','.asm','.py'} | ForEach-Object{$report.sourceHashes[$_.FullName.Substring($g.Length+1)]=(Get-FileHash $_.FullName).Hash.ToLowerInvariant()}
    Save-Report
    [Console]::WriteLine("GAMEPLAY_FIXES_BUILD_AND_TESTS_PASS tests=$($tests.Count) sha256=$($report.dllSha256)")
}catch{$report.status='FAILED';$report.error=$_.Exception.Message;$report.ended=Get-Date -Format o;Save-Report;throw}
