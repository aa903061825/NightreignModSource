param([Parameter(Mandatory)][string]$HeaderDirectory,[Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
if(Test-Path -LiteralPath $OutputDirectory){throw 'Fresh decoder build required'}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$msvc=Get-ChildItem (Join-Path $vs 'VC/tools/MSVC') -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty FullName
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$version=Get-ChildItem (Join-Path $sdk 'Include') -Directory|Sort-Object Name -Descending|Select-Object -First 1 -ExpandProperty Name
$env:INCLUDE=@("$msvc/include","$sdk/Include/$version/ucrt","$sdk/Include/$version/shared","$sdk/Include/$version/um")-join ';'
$env:LIB=@("$msvc/lib/x64","$sdk/Lib/$version/ucrt/x64","$sdk/Lib/$version/um/x64")-join ';'
New-Item -ItemType Directory -Path $OutputDirectory|Out-Null
$out=(Resolve-Path -LiteralPath $OutputDirectory).Path
$source=Join-Path $PSScriptRoot 'material_crunch_mips.cpp'
& (Join-Path $msvc 'bin/Hostx64/x64/cl.exe') /nologo /std:c++20 /EHsc /MT /O2 /utf-8 /DNOMINMAX "/I$HeaderDirectory" $source "/Fo$out/material_crunch_mips.obj" "/Fe$out/material_crunch_mips.exe"
if($LASTEXITCODE -ne 0){throw 'Existing decoder wrapper build failed'}
Get-FileHash -LiteralPath $source,(Join-Path $HeaderDirectory 'crn_decomp.h'),(Join-Path $HeaderDirectory 'crn_defs.h'),(Join-Path $HeaderDirectory 'crnlib.h'),(Join-Path $out 'material_crunch_mips.exe')|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $out 'build-inputs.json') -Encoding utf8
