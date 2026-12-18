[CmdletBinding()]
param(
    [string]$GameExecutable,
    [string]$StarterStackLibrary,
    [string]$FixtureManifest,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$ParamDefinition
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$sourceRoot=$PSScriptRoot
$buildRoot=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $buildRoot){throw 'Use a new build output directory'}
[void][IO.Directory]::CreateDirectory($buildRoot)
$utf=[Text.UTF8Encoding]::new($false)
if ($FixtureManifest -or $ParamDefinition -or $StarterStackLibrary) {
    if (!$GameExecutable -or !$ParamDefinition -or !$FixtureManifest) { throw 'Replay needs -GameExecutable, -ParamDefinition and -FixtureManifest together.' }
    $stackArgs=@()
    if($StarterStackLibrary){$stackArgs=@('--starter-dll',(Resolve-Path -LiteralPath $StarterStackLibrary).Path)}
    $fixturePath=(Resolve-Path -LiteralPath $FixtureManifest).Path
    $definitionPath=(Resolve-Path -LiteralPath $ParamDefinition).Path
    Copy-Item -LiteralPath $fixturePath -Destination (Join-Path $buildRoot 'fixture-inputs.json')
}
if ($GameExecutable) {
$gamePath=(Resolve-Path -LiteralPath $GameExecutable).Path
$sourceGameHash=(Get-FileHash -LiteralPath $gamePath -Algorithm SHA256).Hash.ToLowerInvariant()
& py -3 -X utf8 (Join-Path $sourceRoot 'Generate-Abi.py') --exe $gamePath --output $buildRoot
if($LASTEXITCODE){throw 'Pinned source ABI extraction failed'}
} else {
    Copy-Item -LiteralPath (Join-Path $sourceRoot 'contracts/RelicWeaponTypeAbi.generated.h') -Destination $buildRoot
}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vsRoot=(& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if(-not$vsRoot){throw 'Installed MSVC x64 tools are unavailable'}
$msvcRoot=Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC/Tools/MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdkRoot=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion=Get-ChildItem -LiteralPath (Join-Path $sdkRoot 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$compiler=Join-Path $msvcRoot 'bin/Hostx64/x64/cl.exe'
$linker=Join-Path $msvcRoot 'bin/Hostx64/x64/link.exe'
$env:INCLUDE=@((Join-Path $msvcRoot 'include'),(Join-Path $sdkRoot "Include/$sdkVersion/ucrt"),(Join-Path $sdkRoot "Include/$sdkVersion/shared"),(Join-Path $sdkRoot "Include/$sdkVersion/um"),$sourceRoot,$buildRoot)-join';'
$env:LIB=@((Join-Path $msvcRoot 'lib/x64'),(Join-Path $sdkRoot "Lib/$sdkVersion/ucrt/x64"),(Join-Path $sdkRoot "Lib/$sdkVersion/um/x64"))-join';'
$object=Join-Path $buildRoot 'RelicWeaponTypeFilter.obj'
& $compiler /nologo /c /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 /GS /guard:cf "/Fo$object" (Join-Path $sourceRoot 'RelicWeaponTypeFilter.cpp')
if($LASTEXITCODE){throw 'Compilation failed'}
$dll=Join-Path $buildRoot 'NightreignRelicWeaponTypeFilter.dll'
& $linker /nologo /DLL /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /INCREMENTAL:NO /OPT:REF /OPT:ICF "/OUT:$dll" $object kernel32.lib
if($LASTEXITCODE){throw 'Link failed'}
if (!$FixtureManifest) { Write-Output "Built $dll (no fixture replay requested)"; return }
$verification=Join-Path $buildRoot 'native-verification.json'
& py -3 -X utf8 (Join-Path $sourceRoot 'Verify-Native.py') --exe $gamePath --dll $dll @stackArgs --fixture-manifest (Join-Path $buildRoot 'fixture-inputs.json') --paramdef $definitionPath --report $verification
if($LASTEXITCODE){throw 'Actual native replay failed; build is not verified'}
$verified=Get-Content -LiteralPath $verification -Raw -Encoding UTF8|ConvertFrom-Json
if($verified.status-ne'PASS'){throw 'Native verification did not pass'}
$finalGameHash=(Get-FileHash -LiteralPath $gamePath -Algorithm SHA256).Hash.ToLowerInvariant()
if($finalGameHash-cne$sourceGameHash){throw 'Source executable changed during build'}
$dllHash=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant()
$sources=[ordered]@{}
foreach($name in @('RelicWeaponTypeFilter.cpp','Generate-Abi.py','Verify-Native.py','fixture_param.py','Build.ps1')){
    $sources[$name]=(Get-FileHash -LiteralPath (Join-Path $sourceRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()
}
$contract=[ordered]@{
    schema='EldenNR.RelicWeaponTypeFilter.Contract.v1';status='ENGINEERING_PASS_GAMEPLAY_PENDING';dllSha256=$dllHash;
    gameExecutableSha256=$sourceGameHash;branchRva='0xEA1E64';patch='Existing JA rel32 destination only';
    additionalRawWeaponTypes=@($verified.additionalTypes);legacyConditionsPreserved='0..87';coexistence=$verified.coexistence;
    existingStarterPatchSitesUntouched=@('0x4CBE92','0x5112DC','0x5112F1');
    nativeDependencies=@('kernel32.dll');gameProcessOpened=$false;sourceGameModified=$false;gameplayTested=$false;
    sources=$sources;nativeVerificationSha256=(Get-FileHash -LiteralPath $verification -Algorithm SHA256).Hash.ToLowerInvariant();
    loadEarly=$true;hotUnloadSupported=$false
}
[IO.File]::WriteAllText((Join-Path $buildRoot 'NightreignRelicWeaponTypeFilter.contract.json'),($contract|ConvertTo-Json -Depth 10),$utf)
$report=[ordered]@{
    schema='EldenNR.RelicWeaponTypeFilter.Build.v1';status='ENGINEERING_PASS_GAMEPLAY_PENDING';dll=$dll;dllSha256=$dllHash;
    sourceGame=$gamePath;sourceGameSha256=$sourceGameHash;starterStackSha256=$verified.starterDllSha256;
    sourceFiles=$sources;compiler=$compiler;linker=$linker;nativeDependencies=@('kernel32.dll');
    nativeVerification=$verification;checks=$verified.checks;fixtureManifestSha256=$verified.fixtureManifestSha256;
    paramDefinitionSha256=(Get-FileHash -LiteralPath $definitionPath -Algorithm SHA256).Hash.ToLowerInvariant();
    sourceGameModified=$false;gameProcessOpened=$false;gameplay='NOT_TESTED'
}
[IO.File]::WriteAllText((Join-Path $buildRoot 'build-report.json'),($report|ConvertTo-Json -Depth 10),$utf)
[pscustomobject]@{status=$report.status;dll=$dll;dllSha256=$dllHash;checks=$verified.checks}|ConvertTo-Json -Depth 4
