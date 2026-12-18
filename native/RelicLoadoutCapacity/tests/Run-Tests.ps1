[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameExecutable,
    [Parameter(Mandatory)][string]$FixtureLibrary,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$game=(Resolve-Path -LiteralPath $GameExecutable).Path
$fixture=(Resolve-Path -LiteralPath $FixtureLibrary).Path
$out=[IO.Path]::GetFullPath($OutputDirectory)
[void][IO.Directory]::CreateDirectory($out)
$source=Join-Path $PSScriptRoot 'native_codec_fixture.cpp'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if(-not $vs){throw 'Visual Studio x64 C++ compiler unavailable'}
$vc=Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$version=Get-ChildItem "$sdk\Include" -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$priorInclude=$env:INCLUDE;$priorLib=$env:LIB;$priorPath=$env:PATH
try {
    $env:INCLUDE=@("$vc\include","$sdk\Include\$version\ucrt","$sdk\Include\$version\shared","$sdk\Include\$version\um") -join ';'
    $env:LIB=@("$vc\lib\x64","$sdk\Lib\$version\ucrt\x64","$sdk\Lib\$version\um\x64") -join ';'
    $env:PATH="$vc\bin\Hostx64\x64;"+$env:PATH
    & "$vc\bin\Hostx64\x64\cl.exe" /nologo /std:c++20 /EHsc /MT /O2 /W4 /WX /utf-8 "/Fo$out\native_codec_fixture.obj" "/Fe$out\native_codec_fixture.exe" $source /link bcrypt.lib *> "$out\native-codec-build.log"
    if($LASTEXITCODE){Get-Content "$out\native-codec-build.log";throw 'Native fixture build failed'}
    & "$out\native_codec_fixture.exe" $game "$out\native-codec-fixture.json" $fixture *> "$out\native-codec-run.log"
    $testExit=$LASTEXITCODE
    $evidence=[ordered]@{
        schema='EldenNR.RelicLoadoutCapacity.NativeFixtureInputs.v1'
        fixtureOnly=$true;gameLaunched=$false;saveFilesAccessed=$false
        gameExecutable=$game;gameSha256=(Get-FileHash -LiteralPath $game).Hash.ToLowerInvariant()
        fixtureLibrary=$fixture;fixtureSha256=(Get-FileHash -LiteralPath $fixture).Hash.ToLowerInvariant()
        testSourceSha256=(Get-FileHash -LiteralPath $source).Hash.ToLowerInvariant()
        policySha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../CodecPolicy.h')).Hash.ToLowerInvariant()
        testExecutableSha256=(Get-FileHash -LiteralPath "$out\native_codec_fixture.exe").Hash.ToLowerInvariant()
        exitCode=$testExit;productionProcessIdentityGateExercised=$false
        isolation='Private PE mapping; exact game SHA independently verified. Fixture export binds image instead of production process lookup. Actual Install/MinHook/opcode checks and original outer entry routes exercised.'
    }
    $evidence|ConvertTo-Json -Depth 5|Set-Content -LiteralPath "$out\native-codec-inputs.json" -Encoding utf8
    Get-Content "$out\native-codec-run.log" -Tail 18
    if($testExit){throw "Native fixture failed with exit $testExit"}
    $report=Get-Content -LiteralPath "$out\native-codec-fixture.json" -Raw|ConvertFrom-Json
    if($report.status -ne 'PASS' -or @($report.checks|Where-Object{-not $_.pass}).Count){throw 'Native fixture report contains failure'}
    Write-Output "Native fixture PASS: $($report.checks.Count) aggregate checks. Report: $out\native-codec-fixture.json"
} finally {$env:INCLUDE=$priorInclude;$env:LIB=$priorLib;$env:PATH=$priorPath}
