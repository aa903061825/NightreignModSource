[CmdletBinding()]
param(
    [string]$WorkRoot=(Join-Path $PSScriptRoot 'build'),
    [string[]]$Targets=@('EldenNRAbyss'),
    [switch]$EnableTestProbes,
    [switch]$EnableRedRewardTests,
    [switch]$CleanBuild
)
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$ProgressPreference='SilentlyContinue'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$OutputEncoding=[Console]::OutputEncoding
. "$PSScriptRoot/tools/BuildIdentity.ps1"
$WorkRoot=[IO.Path]::GetFullPath($WorkRoot)
$cmake=(Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
    $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=(& $vswhere -latest -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
    if(-not $vs){throw 'Visual Studio 2022 C++ x64 is required.'}
    $cmake=Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if(-not(Test-Path $cmake)){throw 'Install CMake or add cmake.exe to PATH.'}
}
$build=Join-Path $WorkRoot 'native-build'
New-Item -ItemType Directory $build -Force|Out-Null
$probeSetting=if($EnableTestProbes){'ON'}else{'OFF'}
$redSetting=if($EnableRedRewardTests){'ON'}else{'OFF'}
if($EnableRedRewardTests-and-not$EnableTestProbes){throw 'Red reward tests require the explicit task-local test configuration.'}
$identity=Get-AbyssBuildInputs -SourceRoot $PSScriptRoot -AssetRoot "$WorkRoot/runtime-assets"
$recordPath=Join-Path $build 'build-provenance.json'
$last=$null
if(Test-Path $recordPath){try{$last=Get-Content $recordPath -Raw -Encoding UTF8|ConvertFrom-Json}catch{$last=$null}}
# A restored file can be older than its stale .obj. A missing or different content
# identity therefore requires a clean build even if MSBuild timestamps look current.
$clean=[bool]$CleanBuild -or $null-eq$last -or -not $last.PSObject.Properties['inputIdentity'] -or $last.inputIdentity.fingerprint-cne$identity.fingerprint -or $last.testProbes-ne[bool]$EnableTestProbes -or -not $last.PSObject.Properties['redRewardTests'] -or $last.redRewardTests-ne[bool]$EnableRedRewardTests
$configure=Join-Path $build 'configure.log'
$targetLabel=$Targets -join '-'
if($targetLabel.Length-gt120){
    # Windows limits one filename component even when the full path is valid.
    $targetHash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($targetLabel))).Substring(0,12).ToLowerInvariant()
    $targetLabel='targets-'+$Targets.Count+'-'+$targetHash
}
$log=Join-Path $build ('build-'+$targetLabel+'.log')
& $cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 "-DABYSS_ASSETS_DIR=$WorkRoot\runtime-assets" "-DABYSS_TEST_PROBES=$probeSetting" "-DABYSS_RED_REWARD_TESTS=$redSetting" "-DABYSS_BUILD_INPUT_SHA256=$($identity.fingerprint)" '-DCMAKE_CONFIGURATION_TYPES=Release' *> $configure
if($LASTEXITCODE-ne0){Get-Content $configure -Tail 40;throw "CMake configuration failed: $LASTEXITCODE"}
# Never let a failed build leave a current-looking success record.
if(Test-Path $recordPath){Move-Item $recordPath "$build/build-provenance.previous.json" -Force}
$argsBuild=@('--build',$build,'--config','Release','--target')+@($Targets)+@('--parallel','6')
if($clean){$argsBuild+='--clean-first'}
& $cmake @argsBuild *> $log
if($LASTEXITCODE-ne0){Get-Content $log -Tail 60;throw "Native build failed: $LASTEXITCODE"}
$after=Get-AbyssBuildInputs -SourceRoot $PSScriptRoot -AssetRoot "$WorkRoot/runtime-assets"
if($after.fingerprint-cne$identity.fingerprint){throw 'Source/assets changed during compilation; outputs are not valid for delivery.'}
$files=@(foreach($target in $Targets){
    $name=if($target-eq'EldenNRAbyss'){'EldenNR-Abyss.dll'}elseif($target-in@('AbyssProductionHookFixture','AbyssLegacyHookFixture')){$target+'.dll'}else{$target+'.exe'}
    $p=Join-Path "$build/bin" $name
    if(-not(Test-Path $p -PathType Leaf)){throw "Requested target output missing: $name"}
    @{path=$p;bytes=(Get-Item $p).Length;sha256=(Get-FileHash $p).Hash}
})
[ordered]@{status='PASS';targets=$Targets;testProbes=[bool]$EnableTestProbes;redRewardTests=[bool]$EnableRedRewardTests;time=(Get-Date).ToString('o');cmake=$cmake;buildDirectory=$build;cleanBuild=$clean;inputIdentity=$identity;outputs=$files;networkUsed=$false}|ConvertTo-Json -Depth 8|Set-Content $recordPath -Encoding utf8
if($Targets-contains'EldenNRAbyss'){try{$null=Assert-AbyssBuildIdentity -SourceRoot $PSScriptRoot -BuildRoot $WorkRoot}catch{Remove-Item $recordPath -ErrorAction SilentlyContinue;throw}}
'BUILD_OK clean='+$clean+' fingerprint='+$identity.fingerprint+' targets='+($Targets -join ',')
$files|ForEach-Object {$_.path+' '+$_.sha256}
