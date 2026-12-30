param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$src=$PSScriptRoot;$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path "$out\NightreignTerrainFavor.dll"){throw 'Existing native build is immutable'}
[IO.Directory]::CreateDirectory($out)|Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (!$vs) { throw 'MSVC x64 required' }
$msvc=Get-ChildItem "$vs\VC\Tools\MSVC" -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10' ;$ver=Get-ChildItem "$sdk\Include" -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty Name
$env:INCLUDE=@("$msvc\include","$sdk\Include\$ver\ucrt","$sdk\Include\$ver\shared","$sdk\Include\$ver\um",$src)-join ';'
$env:LIB=@("$msvc\lib\x64","$sdk\Lib\$ver\ucrt\x64","$sdk\Lib\$ver\um\x64")-join ';'
$cl="$msvc\bin\Hostx64\x64\cl.exe";$link="$msvc\bin\Hostx64\x64\link.exe"
foreach($mode in @('selftest','runtime')){
 $obj="$out\TerrainFavor-$mode.obj"
 $options=@('/nologo','/c','/std:c++20','/O2','/W4','/WX','/EHsc','/MT','/GS','/guard:cf','/utf-8','/Zi',"/Fd$out\terrain-$mode.pdb","/Fo$obj")
 if($mode-eq'selftest'){$options+='/DTERRAIN_SELFTEST'}
 $unit="$src\TerrainFavor.cpp"; & $cl @options $unit;if($LASTEXITCODE){throw "Compile $mode failed"}
 $flags=@('/nologo','/MACHINE:X64','/DYNAMICBASE','/HIGHENTROPYVA','/NXCOMPAT','/GUARD:CF','/INCREMENTAL:NO','/OPT:REF','/OPT:ICF','/DEBUG:FULL',"/MAP:$out\terrain-$mode.map")
 if($mode-eq'runtime'){$flags+=@('/DLL',"/OUT:$out\NightreignTerrainFavor.dll","/PDB:$out\NightreignTerrainFavor.pdb")}else{$flags+=@('/SUBSYSTEM:CONSOLE',"/OUT:$out\TerrainFavor-SelfTest.exe")}
 & $link @flags $obj kernel32.lib bcrypt.lib;if($LASTEXITCODE){throw "Link $mode failed"}
 if($mode-eq'selftest'){$log=& "$out\TerrainFavor-SelfTest.exe";if($LASTEXITCODE -or ($log-join"`n")-notmatch 'TERRAIN_SELFTEST_PASS' -or ($log-join"`n")-notmatch 'TERRAIN_REFORGE_REGRESSION_PASS' -or ($log-join"`n")-notmatch 'TERRAIN_FATE_PASS'){throw "Selftest failed: $log"};$log}
}
$sources=@{};Get-ChildItem $src -File|ForEach-Object {$sources[$_.Name]=(Get-FileHash $_.FullName).Hash.ToLowerInvariant()}
$report=[ordered]@{status='COMPILED_AND_SELFTEST_PASS';dll='NightreignTerrainFavor.dll';sha256=(Get-FileHash "$out\NightreignTerrainFavor.dll").Hash.ToLowerInvariant();sourceSha256=$sources;selftest=$log-join"`n";gameplay='PENDING';multiplayer='PENDING';corePanelChanged=$false;gameExeChanged=$false;sourceGate='t701006000 group2147483643 state1 annotated command1:170';nativeCallRvas=@('0xFE34C9','0x806F53','0x1F6A6C','0x9820CC','0x801A40','0x804CCB','0x805C09','0x981C15','0x981D2B','0x981FE9','0x9821AB','0x806F47','0x9821C3')}
[IO.File]::WriteAllText("$out\native-build.json",($report|ConvertTo-Json -Depth 10),[Text.UTF8Encoding]::new($false))
