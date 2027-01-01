[CmdletBinding()]
param(
    [string]$OutputDirectory,
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$PSNativeCommandUseErrorActionPreference = $false
$toolRoot = $PSScriptRoot
if (!$OutputDirectory) { $OutputDirectory = Join-Path $toolRoot 'build' }
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path $out) { throw 'Use a new output directory' }
$thirdParty = (Resolve-Path (Join-Path $toolRoot '../common')).Path
$fixture = Join-Path $out 'fixtures'
$imgui = Join-Path $thirdParty 'imgui'
$minhook = Join-Path $thirdParty 'minhook'
$sourceRoot = Join-Path $toolRoot 'source'
$ownedSources = @('EmoteMain.cpp','EmoteGesture.cpp','EmoteProjection.cpp','EmoteNetwork.cpp','EmoteOverlay.cpp','EmoteUi.cpp','EmoteGpu.cpp','EmoteLibrary.cpp','EmoteGif.cpp','EmoteSettingsUi.cpp','EmotePicker.cpp','EmoteTsf.cpp','EmoteSortie.cpp','EmoteMods.cpp') |
    ForEach-Object { Join-Path $sourceRoot $_ }
$vendorCpp = @('imgui.cpp','imgui_draw.cpp','imgui_tables.cpp','imgui_widgets.cpp','backends/imgui_impl_dx12.cpp','backends/imgui_impl_win32.cpp') |
    ForEach-Object { Join-Path $imgui $_ }
$vendorC = @('buffer.c','hook.c','trampoline.c','hde/hde32.c','hde/hde64.c') |
    ForEach-Object { Join-Path $minhook ('src/'+$_) }
$testSources = @('ProtocolTests.cpp','NativeGestureTests.cpp','RosterTests.cpp','InputTests.cpp','TransferTests.cpp','ChatTests.cpp','GifTests.cpp','BindingsTests.cpp','ImportTests.cpp','SteamInputTests.cpp','SortieTests.cpp','WordsTests.cpp','LogTests.cpp') | ForEach-Object { Join-Path $toolRoot ('tests/'+$_) }
$previewSource = Join-Path $toolRoot 'preview/EmotePreview.cpp'
$stickerDirectory = Join-Path $fixture 'assets/stickers'
$inputs = @($ownedSources) + @($vendorCpp) + @($vendorC) + @(Join-Path $sourceRoot 'EmoteApi.h') + @($previewSource)
if (-not $SkipTests) { $inputs += $testSources }
foreach ($file in $inputs) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing source: $file" }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) { throw 'Visual Studio x64 C++ discovery tool is missing.' }
$vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if ([string]::IsNullOrWhiteSpace($vsRoot)) { throw 'Visual Studio x64 C++ build tools were not found.' }
$msvc = Get-ChildItem -LiteralPath (Join-Path $vsRoot 'VC/Tools/MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion = Get-ChildItem -LiteralPath (Join-Path $sdk 'Include') -Directory | Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty Name
$cl = Join-Path $msvc 'bin/Hostx64/x64/cl.exe'
$link = Join-Path $msvc 'bin/Hostx64/x64/link.exe'
$previousInclude = $env:INCLUDE
$previousLanguage = $env:ELDENNR_UI_LANGUAGE
$i18nRoot = Join-Path $thirdParty 'NativeI18n'
$previousLib = $env:LIB
[IO.Directory]::CreateDirectory($out) | Out-Null
$log = Join-Path $out 'build.log'
[IO.File]::WriteAllText($log, '', [Text.UTF8Encoding]::new($false))
$objects = [Collections.Generic.List[string]]::new()
$sourceRecords = [Collections.Generic.List[object]]::new()
function Invoke-Compiler([string]$Program,[string[]]$Arguments,[string]$Stage) {
    $lines = @(& $Program @Arguments 2>&1)
    $code = $LASTEXITCODE
    $lines | Add-Content -LiteralPath $log -Encoding UTF8
    $lines | Write-Output
    if ($code -ne 0) { throw "$Stage failed ($code). See $log" }
}
try {
    $env:INCLUDE = @(
        (Join-Path $msvc 'include'),
        (Join-Path $sdk "Include/$sdkVersion/ucrt"),
        (Join-Path $sdk "Include/$sdkVersion/shared"),
        (Join-Path $sdk "Include/$sdkVersion/um"),
        (Join-Path $sdk "Include/$sdkVersion/winrt"),
        (Join-Path $sdk "Include/$sdkVersion/cppwinrt"),
        $sourceRoot, $i18nRoot, $thirdParty, $imgui, (Join-Path $imgui 'backends'),
        (Join-Path $minhook 'include'), (Join-Path $minhook 'src')
    ) -join ';'
    $env:LIB = @((Join-Path $msvc 'lib/x64'), (Join-Path $sdk "Lib/$sdkVersion/ucrt/x64"), (Join-Path $sdk "Lib/$sdkVersion/um/x64")) -join ';'
    $cppFlags = @('/nologo','/c','/std:c++20','/permissive-','/EHsc','/MT','/GS','/guard:cf','/utf-8','/O2','/Ob2','/DNDEBUG','/DUNICODE','/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX','/DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD')
    $allCpp = @($ownedSources) + @($vendorCpp)
    for ($i=0; $i -lt $allCpp.Count; $i++) {
        $source = $allCpp[$i]
        $obj = Join-Path $out ("cpp-{0:D2}-{1}.obj" -f $i,[IO.Path]::GetFileNameWithoutExtension($source))
        $warnings = if ($i -lt $ownedSources.Count) { @('/W4','/WX') } else { @('/W3','/WX-') }
        Invoke-Compiler $cl ($cppFlags + $warnings + @("/Fo$obj",$source)) ('Compile '+[IO.Path]::GetFileName($source))
        $objects.Add($obj)
    }
    for ($i=0; $i -lt $vendorC.Count; $i++) {
        $source = $vendorC[$i]
        $obj = Join-Path $out ("c-{0:D2}-{1}.obj" -f $i,[IO.Path]::GetFileNameWithoutExtension($source))
        Invoke-Compiler $cl @('/nologo','/c','/TC','/MT','/GS','/guard:cf','/O2','/W3','/WX-','/D_WIN64','/DWIN32_LEAN_AND_MEAN','/DNOMINMAX',"/Fo$obj",$source) ('Compile '+[IO.Path]::GetFileName($source))
        $objects.Add($obj)
    }
    $dll = Join-Path $out 'NightreignEmoteWheel.dll'
    $libraries = @('d3d12.lib','dxgi.lib','d3dcompiler.lib','windowscodecs.lib','ole32.lib','bcrypt.lib','user32.lib','gdi32.lib','dwmapi.lib','shell32.lib','kernel32.lib')
    $linkFlags = @('/nologo','/DLL','/MACHINE:X64','/DYNAMICBASE','/HIGHENTROPYVA','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO','/OPT:REF','/OPT:ICF','/DEBUG:FULL',"/OUT:$dll",("/PDB:"+(Join-Path $out 'NightreignEmoteWheel.pdb')),("/MAP:"+(Join-Path $out 'NightreignEmoteWheel.map')))
    Invoke-Compiler $link ($linkFlags + $objects.ToArray() + $libraries) 'DLL link'
    $testsPassed = $false
    # Tests and the reference screenshots expect the Chinese UI whatever this PC's Windows language is.
    $env:ELDENNR_UI_LANGUAGE = 'zh'
    if (-not $SkipTests) {
        & py -3 (Join-Path $toolRoot 'tests/make_fixtures.py') $fixture
        if ($LASTEXITCODE) { throw 'Could not generate offline fixtures' }
        Copy-Item -LiteralPath (Join-Path $toolRoot 'config') -Destination $fixture -Recurse
        foreach ($testSource in $testSources) {
            $testName = [IO.Path]::GetFileNameWithoutExtension($testSource)
            $testObj = Join-Path $out ($testName+'.obj')
            $testExe = Join-Path $out ($testName+'.exe')
            Invoke-Compiler $cl ($cppFlags + @('/W4','/WX',"/I$fixture","/Fo$testObj",$testSource)) ($testName+' compile')
            $extra = if ($testName -eq 'GifTests') { @($objects | Where-Object { $_ -like '*-EmoteGif.obj' }) + @('windowscodecs.lib','ole32.lib','bcrypt.lib') }
                elseif ($testName -eq 'SortieTests') { @($objects | Where-Object { $_ -match '-(EmoteUi|EmoteGif|EmoteSortie|imgui|imgui_draw|imgui_tables|imgui_widgets)\.obj$' }) + @('windowscodecs.lib','ole32.lib','bcrypt.lib') }
                elseif ($testName -eq 'BindingsTests') { @($objects | Where-Object { $_ -match '-(EmoteUi|EmoteGif|imgui|imgui_draw|imgui_tables|imgui_widgets)\.obj$' }) + @('windowscodecs.lib','ole32.lib','bcrypt.lib') }
                elseif ($testName -eq 'ImportTests') { @($objects | Where-Object { $_ -match '-(EmoteLibrary|EmoteGif)\.obj$' }) + @('windowscodecs.lib','ole32.lib','bcrypt.lib') }
                else { @() }
            Invoke-Compiler $link (@('/nologo','/MACHINE:X64','/DYNAMICBASE','/HIGHENTROPYVA','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO',"/OUT:$testExe",$testObj,'kernel32.lib','user32.lib') + $extra) ($testName+' link')
            $testArguments = if ($testName -eq 'GifTests' -or $testName -eq 'ImportTests')  { @($stickerDirectory) }
                elseif ($testName -eq 'WordsTests') { Join-Path $fixture 'parity.dat' }
                elseif ($testName -eq 'LogTests') { Join-Path $fixture 'logs' }
                else { @() }
            Invoke-Compiler $testExe $testArguments $testName
        }
        $testsPassed = $true
    }
    # Standalone preview (same UI/library/GPU objects as the DLL) and a scripted
    # screenshot run that exercises GIF decode, GPU upload and every UI state.
    $previewObj = Join-Path $out 'EmotePreview.obj'
    $preview = Join-Path $out 'EmotePreview.exe'
    Invoke-Compiler $cl ($cppFlags + @('/W4','/WX',"/Fo$previewObj",$previewSource)) 'Preview compile'
    $shared = @($objects | Where-Object { $_ -match '-(EmoteUi|EmoteGpu|EmoteLibrary|EmoteGif|EmoteSettingsUi|EmotePicker|imgui|imgui_draw|imgui_tables|imgui_widgets|imgui_impl_dx12|imgui_impl_win32)\.obj$' })
    if ($shared.Count -ne 12) { throw 'Preview needs the shared UI and ImGui objects.' }
    Invoke-Compiler $link (@('/nologo','/MACHINE:X64','/DYNAMICBASE','/HIGHENTROPYVA','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO','/SUBSYSTEM:WINDOWS','/ENTRY:wmainCRTStartup',"/OUT:$preview",$previewObj) + $shared + @('d3d12.lib','dxgi.lib','d3dcompiler.lib','windowscodecs.lib','ole32.lib','bcrypt.lib','user32.lib','gdi32.lib','dwmapi.lib','shell32.lib','kernel32.lib')) 'Preview link'
    $previewPassed = $false
    $reuseHeaders = @('PeerNetworkIdentity.h','NrarSnapshotAbi.h','RoomPeerIdentity.h') | ForEach-Object { Join-Path $thirdParty ('CombatTelemetry/'+$_) }
    foreach ($file in @($inputs) + @(Get-ChildItem -LiteralPath $sourceRoot -File -Filter '*.h' | Select-Object -ExpandProperty FullName) + $reuseHeaders + @(Join-Path $i18nRoot 'NativeI18n.h') + @(Join-Path $thirdParty 'key_capture.h')) {
        $sourceRecords.Add([ordered]@{path=$file;sha256=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()})
    }
    $record = [ordered]@{
        schemaVersion=1; tool='EldenNR-EmoteWheel'; output=$dll; length=(Get-Item -LiteralPath $dll).Length
        sha256=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant()
        compiler=$cl; sdkVersion=$sdkVersion; sourceFiles=$sourceRecords.ToArray(); protocolTestsPassed=$testsPassed; nativeGestureTestsPassed=$testsPassed; rosterTestsPassed=$testsPassed; inputTestsPassed=$testsPassed; transferTestsPassed=$testsPassed; chatTestsPassed=$testsPassed; gifTestsPassed=$testsPassed; bindingsTestsPassed=$testsPassed; steamInputTestsPassed=$testsPassed
        preview=$preview; previewSha256=(Get-FileHash -LiteralPath $preview -Algorithm SHA256).Hash.ToLowerInvariant(); previewShotsPassed=$previewPassed
        compiledOwnedUnits=$ownedSources.Count; compiledVendorUnits=($vendorCpp.Count+$vendorC.Count)
        linkedLibraries=$libraries; rosterSource='direct world+0x9A40 player set (no NRAR probe)'; gamepadChannels='Steam Input (SteamInput006 fnr_controls) + XInput patched only without a Steam Input pad'; gameplayValidated=$false; coOpValidated=$false
    }
    [IO.File]::WriteAllText((Join-Path $out 'build-result.json'),($record | ConvertTo-Json -Depth 8)+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
    $previewPassed = $false
    if (-not $SkipTests) {
        $shots = Join-Path $out 'preview-shots'
        # Windows-subsystem exe: wait explicitly for the scripted run.
        $run = Start-Process -FilePath $preview -ArgumentList @('--root',('"'+$fixture+'"'),'--shot',('"'+$shots+'"')) -Wait -PassThru -WindowStyle Hidden
        if ($run.ExitCode -ne 0) { throw ('Preview screenshots failed ('+$run.ExitCode+'). See '+(Join-Path $shots 'preview.log')) }
        if (@(Get-ChildItem -LiteralPath $shots -Filter '*.png' -File).Count -ne 35) { throw 'Preview did not write all 35 screenshots (13 wheel/popup + wheel settings tab + 4 in-game settings panel + add menu + delete question + 4 quick phrase settings + 6 party chat + 4 point-to-mute).' }
        # Same scripted run in the other UI languages (text overflow check): preview-shots-en / -zh-TW / -ja.
        foreach ($language in @('en','zh-TW','ja')) {
            $shotsOther = Join-Path $out ('preview-shots-'+$language)
            $env:ELDENNR_UI_LANGUAGE = $language
            $run = Start-Process -FilePath $preview -ArgumentList @('--root',('"'+$fixture+'"'),'--shot',('"'+$shotsOther+'"')) -Wait -PassThru -WindowStyle Hidden
            $env:ELDENNR_UI_LANGUAGE = 'zh'
            if ($run.ExitCode -ne 0) { throw ($language+' preview screenshots failed ('+$run.ExitCode+'). See '+(Join-Path $shotsOther 'preview.log')) }
            if (@(Get-ChildItem -LiteralPath $shotsOther -Filter '*.png' -File).Count -ne 35) { throw ($language+' preview did not write all 35 screenshots.') }
        }
        $previewPassed = $true
    }
    $record.previewShotsPassed=$previewPassed
    $record | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $out 'build-result.json') -Encoding utf8
    [pscustomobject]$record | Select-Object output,length,sha256,protocolTestsPassed | ConvertTo-Json -Compress
}
finally {
    $env:INCLUDE = $previousInclude
    $env:ELDENNR_UI_LANGUAGE = $previousLanguage
    $env:LIB = $previousLib
}
