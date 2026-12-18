[CmdletBinding()]
param([Parameter(Mandatory)][string]$Fixtures,[Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference='Stop'
$g=(Resolve-Path "$PSScriptRoot/..").Path
$bin=(Resolve-Path -LiteralPath $BuildDirectory).Path
$fixtures=(Resolve-Path -LiteralPath $Fixtures).Path
$out=Join-Path $bin 'rf-tests'
[void][IO.Directory]::CreateDirectory($out)
& py -3 "$PSScriptRoot/prepare_rf_fixtures.py" $out $fixtures
if ($LASTEXITCODE) { throw 'Incompatible RF inputs' }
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

$hooks=@('buffer','hook','trampoline','hde64') | ForEach-Object { Join-Path $bin "minhook-$_.obj" }
foreach ($name in 'RevenantCompatibilityTests','DropInstallTests') {
    & $cl /nologo /std:c++20 /EHsc /MT /O2 /W4 /utf-8 "/Fo$out\$name.obj" "/Fe$out\$name.exe" @hooks "$PSScriptRoot\$name.cpp" "$bin\RevenantCompatibility.obj" /link kernel32.lib bcrypt.lib
    if ($LASTEXITCODE) { throw "Compile $name" }
    if ($name -eq 'RevenantCompatibilityTests') {
        & "$out\$name.exe" "$fixtures\public\RevenantFix.dll" "$fixtures\source\RevenantFix.dll" "$fixtures\new-reconnect\RevenantFix.dll" "$out\mutated\RevenantFix.dll" "$out\mutated-new\RevenantFix.dll"
    } else {
        & "$out\$name.exe" "$fixtures\current-new-reconnect\RevenantFix.dll" "$out\mutated-current\RevenantFix.dll"
    }
    if ($LASTEXITCODE) { throw "$name failed" }
}
