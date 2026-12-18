[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory,[Parameter(Mandatory)][string]$SourcePackageRoot,
      [Parameter(Mandatory)][string]$SelectionReport,[string]$GameExe='')
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$project=Split-Path (Split-Path $PSScriptRoot)
if(-not$GameExe){$GameExe=Join-Path $project 'inputs/nr/nightreign.exe'}
$source=Get-Content -LiteralPath (Join-Path $SourcePackageRoot 'package.json') -Raw -Encoding utf8|ConvertFrom-Json
$core=@($source.nativeLibraries|Where-Object {[IO.Path]::GetFileName([string]$_)-ieq'NightreignRoguelikeCore.dll'})
if($core.Count-ne1){throw 'Source must declare exactly one formal gameplay Core.'}
$corePath=Join-Path $SourcePackageRoot $core[0]
$regulation=Join-Path (Join-Path $SourcePackageRoot $source.overlayDirectory) 'regulation.bin'
New-Item -ItemType Directory -Path $OutputDirectory -Force|Out-Null
$out=(Resolve-Path -LiteralPath $OutputDirectory).Path
python -X utf8 (Join-Path $PSScriptRoot 'GenerateSpec.py') --exe $GameExe --regulation $regulation --core $corePath --selection $SelectionReport --out $out
if($LASTEXITCODE-ne0){throw 'Exact game/source/existing-chain input binding failed.'}
$vendor=Join-Path $project 'tools/deps/minhook'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath|Select-Object -First 1
if(-not$vs){throw 'Local Visual Studio C++ tools not found.'}
$vc=Get-ChildItem (Join-Path $vs 'VC/tools/MSVC') -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$ver=Get-ChildItem (Join-Path $sdk 'Include') -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty Name
$env:INCLUDE=@("$vc/include","$sdk/Include/$ver/ucrt","$sdk/Include/$ver/shared","$sdk/Include/$ver/um",$PSScriptRoot,$out,"$vendor/include")-join ';'
$env:LIB=@("$vc/lib/x64","$sdk/Lib/$ver/ucrt/x64","$sdk/Lib/$ver/um/x64")-join ';'
$cl="$vc/bin/Hostx64/x64/cl.exe";$link="$vc/bin/Hostx64/x64/link.exe"
$common=@('/nologo','/c','/std:c++20','/permissive-','/EHsc','/MT','/O2','/W4','/WX','/GS','/guard:cf','/utf-8','/DUNICODE','/D_UNICODE')
$log=Join-Path $out 'build.log'
& $cl @common "/Fo$out/seed.obj" (Join-Path $PSScriptRoot 'PatternSeedLock.cpp') 2>&1|Tee-Object -FilePath $log
if($LASTEXITCODE-ne0){throw 'Seed-lock compilation failed.'}
$objects=@("$out/seed.obj")
foreach($entry in @(@('buffer','src/buffer.c'),@('hook','src/hook.c'),@('trampoline','src/trampoline.c'),@('hde64','src/hde/hde64.c'))){
    $obj=Join-Path $out ($entry[0]+'.obj')
    & $cl /nologo /c /TC /MT /O2 /W3 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN "/Fo$obj" (Join-Path $vendor $entry[1]) 2>&1|Tee-Object -FilePath $log -Append
    if($LASTEXITCODE-ne0){throw 'Maintained static MinHook dependency compilation failed.'}
    $objects+=$obj
}
$dll=Join-Path $out 'NightreignPatternSeedLock.dll'
& $link /nologo /DLL /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /INCREMENTAL:NO /OPT:REF "/OUT:$dll" "/IMPLIB:$out/seed.lib" @objects kernel32.lib bcrypt.lib 2>&1|Tee-Object -FilePath $log -Append
if($LASTEXITCODE-ne0){throw 'Seed-lock link failed.'}
& $cl @common "/Fo$out/tests.obj" (Join-Path $PSScriptRoot 'SeedLockTests.cpp') 2>&1|Tee-Object -FilePath $log -Append
if($LASTEXITCODE-ne0){throw 'Seed-lock fixture compilation failed.'}
& $link /nologo /MACHINE:X64 /DYNAMICBASE /NXCOMPAT /INCREMENTAL:NO "/OUT:$out/SeedLockTests.exe" "$out/tests.obj" kernel32.lib bcrypt.lib 2>&1|Tee-Object -FilePath $log -Append
if($LASTEXITCODE-ne0){throw 'Seed-lock fixture link failed.'}
& "$out/SeedLockTests.exe" "$out/selector-tests.json"
if($LASTEXITCODE-ne0){throw 'Seed-lock selector/relay fixtures failed.'}
python -X utf8 (Join-Path $PSScriptRoot 'VerifyPackaging.py') --out $out
if($LASTEXITCODE-ne0){throw 'Seed-lock non-game guard/log verification failed.'}
$inputs=@('PatternSeedLock.cpp','SeedLockCore.h','NativeIdentity.h','Build.ps1','GenerateSpec.py','VerifyPackaging.py','SeedLockTests.cpp')|ForEach-Object { $file=Join-Path $PSScriptRoot $_; [ordered]@{path=$file;sha256=(Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()} }
[ordered]@{status='PASS';dll=$dll;sha256=(Get-FileHash -LiteralPath $dll).Hash.ToLowerInvariant();source=$PSScriptRoot;sourceInputs=$inputs;inputBinding=(Join-Path $out 'input-binding.json');tests=(Join-Path $out 'selector-tests.json');nongameGuard=(Join-Path $out 'packaging-verification.json');gameStarted=$false;gameplayValidated=$false;parameterFilesChanged=$false;coreDllChanged=$false}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath (Join-Path $out 'build-result.json') -Encoding utf8
Get-Content -LiteralPath (Join-Path $out 'build-result.json') -Raw
