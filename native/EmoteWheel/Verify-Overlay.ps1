[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$BuildDirectory,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [string]$TestSource=(Join-Path $PSScriptRoot 'tests/OverlayRuntimeTests.cpp'),
    [switch]$UseExistingResult
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$PSNativeCommandUseErrorActionPreference=$false
$vendor=(Resolve-Path (Join-Path $PSScriptRoot '../common')).Path
$BuildDirectory=(Resolve-Path -LiteralPath $BuildDirectory).Path
$env:ELDENNR_UI_LANGUAGE='zh'
$build=Get-Content -LiteralPath (Join-Path $BuildDirectory 'build-result.json') -Raw | ConvertFrom-Json
function Register-OverlayVerification([string]$ResultPath){
    $result=Get-Content -LiteralPath $ResultPath -Raw|ConvertFrom-Json
    if(-not $result.fixturePassed -or -not $result.inputTestsPassed -or $result.compiler -ine $build.compiler -or $result.sdkVersion -cne $build.sdkVersion){throw 'Overlay evidence or compiler/SDK does not match.'}
    foreach($entry in @($result.sourceFiles)+@($build.sourceFiles)){
        if((Get-FileHash -LiteralPath $entry.path -Algorithm SHA256).Hash -ine $entry.sha256){throw ('Evidence source changed: '+$entry.path)}
    }
    if((Get-FileHash -LiteralPath $build.output -Algorithm SHA256).Hash -ine $build.sha256){throw 'Built DLL identity changed.'}
    $raw=Get-Content -LiteralPath (Join-Path $result.output 'fixture-result.txt') -Raw
    $inputRaw=Get-Content -LiteralPath (Join-Path $result.output 'input-result.txt') -Raw
    if($raw-match '(?m)^FAIL' -or $raw-notmatch 'PASS two direct queues preserve swapchain ownership' -or $raw-notmatch 'PASS Present1 callback' -or $raw-notmatch 'PASS every built-in sticker uploaded' -or $raw-notmatch 'PASS stickers re-decoded and re-uploaded' -or $raw-notmatch 'PASS fixture_v4 ' -or $raw-notmatch 'PASS fixture_v6 ' -or $raw-notmatch 'PASS fixture_v7 ' -or $raw-notmatch 'PASS fixture_v8 ' -or $raw-notmatch 'PASS settings panel hides the gamepad' -or $raw-notmatch 'PASS closed wheel records and submits nothing' -or $raw-notmatch 'PASS open wheel is drawn on every frame' -or $inputRaw-notmatch 'Input checks: 30, failures: 0'){throw 'Raw overlay/input checks are not passing.'}
    $build.inputTestsPassed=$true
    $build|Add-Member overlayVerification ([ordered]@{fixturePassed=$true;inputTestsPassed=$true;inputChecks=30;evidencePath=[IO.Path]::GetFullPath($ResultPath);evidenceSha256=(Get-FileHash -LiteralPath $ResultPath -Algorithm SHA256).Hash.ToLowerInvariant();actualPresentHooks=$true;multipleDirectQueues=$true;present1=$true;stickerGpuUploads=$true;pngReadbacks=7;inGameSettingsPanel=$true;idleSkip=$true;stickerPrewarm=$true;noDroppedFrames=$true;resizeReinitialized=$true;stickerReupload=$true;gameLaunched=$false;coOpValidated=$false}) -Force
    [IO.File]::WriteAllText((Join-Path $BuildDirectory 'build-result.json'),($build|ConvertTo-Json -Depth 12)+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
    Write-Output 'PASS overlay verification bound to the matching built DLL.'
}
if($UseExistingResult){Register-OverlayVerification (Join-Path $OutputDirectory 'overlay-verification.json');return}
$cl=[string]$build.compiler
$msvc=Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $cl)))
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion=[string]$build.sdkVersion
foreach($entry in $build.sourceFiles | Where-Object {$_.path -like '*common*'}){
    if((Get-FileHash -LiteralPath $entry.path -Algorithm SHA256).Hash -ine $entry.sha256){throw 'Vendor input changed; rebuild vendor objects first.'}
}
# Everything the overlay links against except the units the fixture replaces
# (DllMain/log, gesture, network) and the overlay itself (included directly).
$objects=@(Get-ChildItem -LiteralPath $BuildDirectory -Filter '*.obj' -File | Where-Object { $_.Name -match '^c-' -or $_.Name -match '^cpp-\d\d-(EmoteProjection|EmoteUi|EmoteGpu|EmoteLibrary|EmoteGif|EmoteSettingsUi|EmotePicker|EmoteTsf|EmoteSortie|imgui|imgui_draw|imgui_tables|imgui_widgets|imgui_impl_dx12|imgui_impl_win32)\.obj$' } | Select-Object -ExpandProperty FullName)
if($objects.Count -ne 20){throw 'Expected twenty matching shared objects.'}
$previousInclude=$env:INCLUDE
$previousLib=$env:LIB
$out=[IO.Path]::GetFullPath($OutputDirectory)
[IO.Directory]::CreateDirectory($out) | Out-Null
try{
    $env:INCLUDE=@((Join-Path $msvc 'include'),(Join-Path $sdk "Include/$sdkVersion/ucrt"),(Join-Path $sdk "Include/$sdkVersion/shared"),(Join-Path $sdk "Include/$sdkVersion/um"),(Join-Path $sdk "Include/$sdkVersion/winrt"),(Join-Path $PSScriptRoot 'source'),$vendor,(Join-Path $vendor 'NativeI18n'),(Join-Path $vendor 'imgui'),(Join-Path $vendor 'imgui/backends'),(Join-Path $vendor 'minhook/include')) -join ';'
    $env:LIB=@((Join-Path $msvc 'lib/x64'),(Join-Path $sdk "Lib/$sdkVersion/ucrt/x64"),(Join-Path $sdk "Lib/$sdkVersion/um/x64")) -join ';'
    $inputSource=Join-Path $PSScriptRoot 'tests/InputTests.cpp'
    $inputExe=Join-Path $out 'InputTests.exe'
    & $cl /nologo /std:c++20 /permissive- /EHsc /MT /GS /guard:cf /utf-8 /O2 /W4 /WX "/Fo$(Join-Path $out 'InputTests.obj')" "/Fe$inputExe" $inputSource
    if($LASTEXITCODE -ne 0){throw 'Input tests compile failed.'}
    $inputLines=@(& $inputExe 2>&1);$inputCode=$LASTEXITCODE
    $inputLines | Set-Content -LiteralPath (Join-Path $out 'input-result.txt') -Encoding UTF8
    $inputLines | Write-Output
    $obj=Join-Path $out 'OverlayRuntimeTests.obj'
    $exe=Join-Path $out 'OverlayRuntimeTests.exe'
    & $cl /nologo /c /std:c++20 /permissive- /EHsc /MT /GS /guard:cf /utf-8 /O2 /W4 /WX /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD "/Fo$obj" $TestSource
    if($LASTEXITCODE -ne 0){throw 'Overlay fixture compile failed.'}
    $link=Join-Path (Split-Path -Parent $cl) 'link.exe'
    & $link /nologo /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /INCREMENTAL:NO "/OUT:$exe" $obj @objects @($build.linkedLibraries)
    if($LASTEXITCODE -ne 0){throw 'Overlay fixture link failed.'}
    # Native output goes straight to disk. Piping every frame through PowerShell can block the decoder.
    $fixtureLog=Join-Path $out 'fixture-result.txt'
    $fixtureErrors=Join-Path $out 'fixture-stderr.txt'
    $fixtureAssets=Join-Path $BuildDirectory 'fixtures'
    $proc=Start-Process -FilePath $exe -ArgumentList @('"' + $out + '" "' + $fixtureAssets + '"') -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput $fixtureLog -RedirectStandardError $fixtureErrors
    $code=$proc.ExitCode
    Get-Content $fixtureLog
    Get-Content $fixtureErrors
    if($code -ne 0 -or $inputCode -ne 0){throw 'Affected overlay/input sweep failed; see fixture-result.txt and input-result.txt.'}
    $sources=@($TestSource,$inputSource,(Join-Path $PSScriptRoot 'source/EmoteOverlay.cpp'),(Join-Path $PSScriptRoot 'source/EmoteApi.h'),(Join-Path $PSScriptRoot 'source/EmoteUi.cpp'),(Join-Path $PSScriptRoot 'source/EmoteGpu.cpp'),(Join-Path $PSScriptRoot 'source/EmotePages.h'),(Join-Path $PSScriptRoot 'source/EmoteSettingsUi.cpp'),(Join-Path $PSScriptRoot 'source/EmoteSettingsUi.h'))
    $sources+=@(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'source') -Filter 'Emote*Input*.h' -File | Select-Object -ExpandProperty FullName)
    $record=[ordered]@{schemaVersion=1;fixturePassed=$true;inputTestsPassed=$true;compiler=$cl;sdkVersion=$sdkVersion;gameLaunched=$false;coOpValidated=$false;sourceFiles=@($sources | ForEach-Object {[ordered]@{path=[IO.Path]::GetFullPath($_);sha256=(Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLowerInvariant()}});output=$out}
    [IO.File]::WriteAllText((Join-Path $out 'overlay-verification.json'),($record|ConvertTo-Json -Depth 8)+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
    if([IO.Path]::GetFullPath($TestSource)-ieq [IO.Path]::GetFullPath((Join-Path $PSScriptRoot 'tests/OverlayRuntimeTests.cpp'))){Register-OverlayVerification (Join-Path $out 'overlay-verification.json')}
}finally{$env:INCLUDE=$previousInclude;$env:LIB=$previousLib}
