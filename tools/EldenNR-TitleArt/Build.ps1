# 编译 NightreignTitleArt.dll：pwsh Build.ps1 [-Out <目录>]（默认 build\）
param([string]$Out = (Join-Path $PSScriptRoot 'build'))
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'source'
$minhook = Join-Path $PSScriptRoot '../deps/minhook'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
New-Item -ItemType Directory -Force $Out | Out-Null
$mh = @('buffer.c', 'hook.c', 'trampoline.c', 'hde\hde64.c') | ForEach-Object { "`"$minhook\src\$_`"" }
$cpp = @('TitleArt.cpp', 'Picture.cpp') | ForEach-Object { "`"$src\$_`"" }
$cmd = "`"$vcvars`" >nul 2>nul && cd /d `"$Out`" && cl /nologo /O2 /MT /EHsc /std:c++17 /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /LD /I`"$minhook\include`" $($cpp -join ' ') $($mh -join ' ') /Fe:NightreignTitleArt.dll /link /NOLOGO user32.lib"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
Get-ChildItem $Out -Filter *.obj | Remove-Item -Confirm:$false
Get-Item (Join-Path $Out 'NightreignTitleArt.dll') | Select-Object FullName, Length, LastWriteTime
